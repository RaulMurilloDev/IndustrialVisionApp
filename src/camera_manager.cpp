#include "industrialvision/camera/camera_manager.hpp"

#include <QImage>
#include <QMetaObject>

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <libcamera/camera.h>
#include <libcamera/camera_manager.h>
#include <libcamera/control_ids.h>
#include <libcamera/controls.h>
#include <libcamera/formats.h>
#include <libcamera/framebuffer_allocator.h>
#include <libcamera/property_ids.h>
#include <libcamera/request.h>
#include <libcamera/stream.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/videodev2.h>
#include <system_error>
#include <utility>
#include <vector>
#include <unistd.h>

namespace industrialvision::camera {

class CameraManager::Impl {
public:
    struct MappedPlane {
        void* address = MAP_FAILED;
        std::size_t length = 0;
    };

    struct BufferMemory {
        libcamera::FrameBuffer* buffer = nullptr;
        std::vector<MappedPlane> planes;
    };

    explicit Impl(CameraManager* owner)
        : owner_(owner) {}

    ~Impl() {
        stop();
    }

    bool start(const CameraSettings& settings, QString* error_message) {
        if (running_) {
            return true;
        }
        ++generation_;
        frame_delivery_pending_ = false;
        if (settings.camera_id.rfind("v4l2:", 0) == 0) {
            return startV4l2(settings, error_message);
        }
        if (!settings.use_libcamera) {
            return fail("libcamera is disabled in camera settings", error_message);
        }
        if (settings.capture_resolution.width <= 0 ||
            settings.capture_resolution.height <= 0 ||
            settings.fps <= 0) {
            return fail("Camera resolution and frame rate must be positive", error_message);
        }

        manager_ = std::make_unique<libcamera::CameraManager>();
        if (manager_->start() != 0) {
            manager_.reset();
            return fail("libcamera could not start the camera manager", error_message);
        }

        auto cameras = manager_->cameras();
        if (cameras.empty()) {
            cameras.clear();
            return failAndCleanup("No libcamera devices were detected", error_message);
        }

        camera_ = findCamera(cameras, settings.camera_id);
        if (!camera_) {
            cameras.clear();
            return failAndCleanup(
                QString("Camera '%1' was not found").arg(QString::fromStdString(settings.camera_id)),
                error_message);
        }
        cameras.clear();
        if (camera_->acquire() != 0) {
            camera_.reset();
            return failAndCleanup("The selected camera could not be acquired", error_message);
        }
        acquired_ = true;

        const auto roles = {libcamera::StreamRole::Viewfinder};
        configuration_ = camera_->generateConfiguration(roles);
        if (!configuration_ || configuration_->empty()) {
            return failAndCleanup("libcamera could not create a viewfinder configuration", error_message);
        }

        libcamera::StreamConfiguration& stream_config = configuration_->at(0);
        stream_config.size.width = static_cast<unsigned int>(settings.capture_resolution.width);
        stream_config.size.height = static_cast<unsigned int>(settings.capture_resolution.height);
        stream_config.pixelFormat = libcamera::formats::RGB888;
        stream_config.bufferCount = settings.buffer_count;

        const auto validation = configuration_->validate();
        if (validation == libcamera::CameraConfiguration::Invalid ||
            stream_config.pixelFormat != libcamera::formats::RGB888) {
            return failAndCleanup("The camera cannot provide the requested RGB888 preview format", error_message);
        }

        if (camera_->configure(configuration_.get()) != 0) {
            return failAndCleanup("libcamera rejected the viewfinder configuration", error_message);
        }
        if (stream_config.size.width != static_cast<unsigned>(settings.capture_resolution.width) ||
            stream_config.size.height != static_cast<unsigned>(settings.capture_resolution.height)) {
            return failAndCleanup(QString("Requested %1×%2, camera negotiated %3×%4. Select a supported resolution.")
                                      .arg(settings.capture_resolution.width).arg(settings.capture_resolution.height)
                                      .arg(stream_config.size.width).arg(stream_config.size.height), error_message);
        }
        stream_ = stream_config.stream();
        if (!stream_) {
            return failAndCleanup("libcamera returned an empty camera stream", error_message);
        }

        allocator_ = std::make_unique<libcamera::FrameBufferAllocator>(camera_);
        if (allocator_->allocate(stream_) < 0) {
            return failAndCleanup("libcamera could not allocate frame buffers", error_message);
        }

        const auto& buffers = allocator_->buffers(stream_);
        if (buffers.empty()) {
            return failAndCleanup("libcamera allocated no frame buffers", error_message);
        }
        buffer_memory_.reserve(buffers.size());
        requests_.reserve(buffers.size());
        for (std::size_t index = 0; index < buffers.size(); ++index) {
            auto memory = mapBuffer(buffers[index].get(), error_message);
            if (!memory.has_value()) {
                failAndCleanup(error_message ? *error_message : QStringLiteral("Unable to map libcamera frame buffer"),
                               nullptr);
                return false;
            }
            buffer_memory_.push_back(std::move(*memory));

            std::unique_ptr<libcamera::Request> request = camera_->createRequest(index);
            if (!request || request->addBuffer(stream_, buffers[index].get()) != 0) {
                return failAndCleanup("libcamera could not create a capture request", error_message);
            }
            requests_.push_back(std::move(request));
        }

        camera_->requestCompleted.connect(this, &Impl::requestComplete);
        libcamera::ControlList controls(camera_->controls());
        const bool manual_exposure = settings.exposure > 0;
        const bool manual_gain = settings.gain > 0;
        controls.set(libcamera::controls::AeEnable, !manual_exposure && !manual_gain);
        const auto frame_duration_info =
            camera_->controls().find(libcamera::controls::FrameDurationLimits.id());
        if (frame_duration_info == camera_->controls().end()) {
            camera_->requestCompleted.disconnect(this);
            return failAndCleanup("The selected camera does not support frame-rate control", error_message);
        }
        const int64_t frame_duration_us = 1000000 / settings.fps;
        const auto duration_bound = [](const libcamera::ControlValue& value, bool upper) -> std::optional<int64_t> {
            if (value.type() != libcamera::ControlTypeInteger64) {
                return std::nullopt;
            }
            if (!value.isArray()) {
                return value.get<int64_t>();
            }
            const auto durations = value.get<std::span<const int64_t>>();
            if (durations.empty()) {
                return std::nullopt;
            }
            return upper ? durations.back() : durations.front();
        };
        const auto minimum_duration = duration_bound(frame_duration_info->second.min(), false);
        const auto maximum_duration = duration_bound(frame_duration_info->second.max(), true);
        if (!minimum_duration || !maximum_duration ||
            frame_duration_us < *minimum_duration || frame_duration_us > *maximum_duration) {
            camera_->requestCompleted.disconnect(this);
            return failAndCleanup(QString("The configured stream does not support %1 FPS").arg(settings.fps),
                                  error_message);
        }
        controls.set(libcamera::controls::FrameDurationLimits, {frame_duration_us, frame_duration_us});
        if (manual_exposure) {
            const auto info = camera_->controls().find(libcamera::controls::ExposureTime.id());
            if (info == camera_->controls().end()) {
                camera_->requestCompleted.disconnect(this);
                return failAndCleanup("The selected camera does not support manual exposure", error_message);
            }
            const int minimum = info->second.min().get<int32_t>();
            const int maximum = info->second.max().get<int32_t>();
            controls.set(libcamera::controls::ExposureTime, std::clamp(settings.exposure, minimum, maximum));
        }
        if (manual_gain) {
            const auto info = camera_->controls().find(libcamera::controls::AnalogueGain.id());
            if (info == camera_->controls().end()) {
                camera_->requestCompleted.disconnect(this);
                return failAndCleanup("The selected camera does not support manual analogue gain", error_message);
            }
            const float minimum = info->second.min().get<float>();
            const float maximum = info->second.max().get<float>();
            controls.set(libcamera::controls::AnalogueGain,
                         std::clamp(static_cast<float>(settings.gain), minimum, maximum));
        }
        if (camera_->start(&controls) != 0) {
            camera_->requestCompleted.disconnect(this);
            return failAndCleanup("libcamera could not start camera streaming", error_message);
        }

        streaming_ = true;
        camera_id_ = QString::fromStdString(camera_->id());
        width_ = static_cast<int>(stream_config.size.width);
        height_ = static_cast<int>(stream_config.size.height);
        stride_ = static_cast<int>(stream_config.stride);
        running_ = true;

        for (const auto& request : requests_) {
            if (camera_->queueRequest(request.get()) != 0) {
                running_ = false;
                camera_->requestCompleted.disconnect(this);
                camera_->stop();
                streaming_ = false;
                return failAndCleanup("libcamera failed to queue an initial capture request", error_message);
            }
        }
        return true;
    }

    void stop() {
        running_ = false;
        ++generation_;
        if (v4l2_thread_.joinable()) {
            v4l2_thread_.join();
        }
        if (v4l2_capture_.isOpened()) {
            v4l2_capture_.release();
        }
        frame_delivery_pending_ = false;
        if (!manager_) {
            return;
        }

        if (camera_ && streaming_) {
            camera_->requestCompleted.disconnect(this);
            camera_->stop();
            streaming_ = false;
        }
        frame_delivery_pending_ = false;
        cleanupResources();
        if (camera_ && acquired_) {
            camera_->release();
            acquired_ = false;
        }
        camera_.reset();
        if (manager_) {
            manager_->stop();
            manager_.reset();
        }
        camera_id_.clear();
    }

    bool isRunning() const {
        return running_;
    }

    QString cameraId() const {
        return camera_id_;
    }

    // libcamera aborts the process if a second CameraManager exists, so reuse the live one while streaming.
    void enumerateLibcamera(std::vector<CameraDevice>& devices, QString& error,
                            const std::vector<int64_t>& usb_nodes) const {
        const auto appendCameras = [&](const libcamera::CameraManager& manager) {
            for (const auto& camera : manager.cameras()) {
#ifdef LIBCAMERA_HAS_LIBCAMERA_VENDOR_PROPERTIES_SYSTEM_DEVICES
                const auto nodes = camera->properties().get(libcamera::properties::SystemDevices);
                if (nodes && std::any_of(nodes->begin(), nodes->end(), [&](int64_t node) {
                        return std::find(usb_nodes.begin(), usb_nodes.end(), node) != usb_nodes.end();
                    })) {
                    continue;
                }
#endif
                const auto model = camera->properties().get(libcamera::properties::Model);
                const auto& id = camera->id();
                devices.push_back({id, model && !model->empty() ? std::string(*model) + " (" + id + ")" : id});
            }
        };
        if (manager_) {
            appendCameras(*manager_);
            return;
        }
        libcamera::CameraManager temporary;
        if (temporary.start() != 0) {
            error = "libcamera could not start the camera manager";
            return;
        }
        appendCameras(temporary);
        temporary.stop();
    }

    CaptureCounts counts() const { return {acquired_frames_, dropped_frames_}; }

private:
    bool startV4l2(const CameraSettings& settings, QString* error_message) {
        if (settings.capture_resolution.width <= 0 ||
            settings.capture_resolution.height <= 0 ||
            settings.fps <= 0) {
            return fail("Camera resolution and frame rate must be positive", error_message);
        }
        const std::string device_path = settings.camera_id.substr(5);
        if (device_path.empty() || !v4l2_capture_.open(device_path, cv::CAP_V4L2)) {
            v4l2_capture_.release();
            return fail(QString("Unable to open USB video device '%1'")
                            .arg(QString::fromStdString(device_path)),
                        error_message);
        }
        v4l2_capture_.set(cv::CAP_PROP_FRAME_WIDTH, settings.capture_resolution.width);
        v4l2_capture_.set(cv::CAP_PROP_FRAME_HEIGHT, settings.capture_resolution.height);
        const bool fps_set = v4l2_capture_.set(cv::CAP_PROP_FPS, settings.fps);
        const double width = v4l2_capture_.get(cv::CAP_PROP_FRAME_WIDTH);
        const double height = v4l2_capture_.get(cv::CAP_PROP_FRAME_HEIGHT);
        const double fps = v4l2_capture_.get(cv::CAP_PROP_FPS);
        if (width != settings.capture_resolution.width || height != settings.capture_resolution.height) {
            qWarning("USB camera requested %dx%d and negotiated %.0fx%.0f",
                     settings.capture_resolution.width, settings.capture_resolution.height, width, height);
        }
        if (!fps_set || !(std::abs(fps - settings.fps) < 0.5)) {
            qWarning("USB camera FPS request %d was not confirmed (driver reported %.2f)", settings.fps, fps);
        }
        camera_id_ = QString::fromStdString(settings.camera_id);
        frame_delivery_pending_ = false;
        running_ = true;
        try {
            v4l2_thread_ = std::thread([this] { captureV4l2Frames(); });
        } catch (const std::system_error& error) {
            running_ = false;
            v4l2_capture_.release();
            return fail(QString("Unable to start USB video capture: %1")
                            .arg(QString::fromLocal8Bit(error.what())),
                        error_message);
        }
        return true;
    }

    void captureV4l2Frames() {
        quint64 sequence = 0;
        cv::Mat frame;
        cv::Mat rgb;
        while (running_) {
            if (!v4l2_capture_.read(frame) || frame.empty()) {
                reportCaptureError("USB video device stopped delivering frames");
                return;
            }
            if (frame.channels() != 1 && frame.channels() != 3 && frame.channels() != 4) {
                reportCaptureError("USB video device returned an unsupported pixel format");
                return;
            }
            ++acquired_frames_;
            ++sequence;
            if (frame_delivery_pending_.exchange(true)) {
                ++dropped_frames_;
                continue;
            }

            if (frame.channels() == 1) {
                cv::cvtColor(frame, rgb, cv::COLOR_GRAY2RGB);
            } else if (frame.channels() == 4) {
                cv::cvtColor(frame, rgb, cv::COLOR_BGRA2RGB);
            } else {
                cv::cvtColor(frame, rgb, cv::COLOR_BGR2RGB);
            }
            const QImage view(rgb.data, rgb.cols, rgb.rows, static_cast<int>(rgb.step),
                              QImage::Format_RGB888);
            QImage owned_image = view.copy();
            const qint64 timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            const bool queued = QMetaObject::invokeMethod(
                owner_,
                [this, image = std::move(owned_image), sequence, timestamp_ns,
                 generation = generation_.load()]() {
                    if (!running_ || generation != generation_) {
                        return;
                    }
                    frame_delivery_pending_ = false;
                    Q_EMIT owner_->frameReady(image, sequence, timestamp_ns);
                },
                Qt::QueuedConnection);
            if (!queued) {
                frame_delivery_pending_ = false;
                running_ = false;
                return;
            }
        }
    }

    static std::shared_ptr<libcamera::Camera> findCamera(
        const std::vector<std::shared_ptr<libcamera::Camera>>& cameras,
        const std::string& requested_id) {
        if (requested_id.empty() || requested_id == "default") {
            return cameras.front();
        }
        for (const auto& candidate : cameras) {
            const std::string& id = candidate->id();
            if (id == requested_id || id.find(requested_id) != std::string::npos) {
                return candidate;
            }
        }
        return {};
    }

    std::optional<BufferMemory> mapBuffer(libcamera::FrameBuffer* buffer, QString* error_message) {
        BufferMemory memory;
        memory.buffer = buffer;
        for (const auto& plane : buffer->planes()) {
            void* address = mmap(nullptr, plane.length, PROT_READ, MAP_SHARED, plane.fd.get(), 0);
            if (address == MAP_FAILED) {
                for (const auto& mapped : memory.planes) {
                    munmap(mapped.address, mapped.length);
                }
                fail(QString("Unable to map camera buffer: %1").arg(QString::fromLocal8Bit(std::strerror(errno))),
                     error_message);
                return std::nullopt;
            }
            memory.planes.push_back({address, plane.length});
        }
        return memory;
    }

    void requestComplete(libcamera::Request* request) {
        if (!request || request->status() == libcamera::Request::RequestCancelled) {
            return;
        }

        if (running_ && request->status() == libcamera::Request::RequestComplete) {
            const auto buffer_it = request->buffers().find(stream_);
            if (buffer_it != request->buffers().end()) {
                const auto memory_it = std::find_if(
                    buffer_memory_.begin(), buffer_memory_.end(),
                    [buffer = buffer_it->second](const BufferMemory& memory) { return memory.buffer == buffer; });
                if (memory_it != buffer_memory_.end() && !memory_it->planes.empty()) {
                    const auto& metadata = buffer_it->second->metadata();
                    const auto planes = metadata.planes();
                    const std::size_t required_bytes =
                        static_cast<std::size_t>(height_ - 1) * static_cast<std::size_t>(stride_) +
                        static_cast<std::size_t>(width_) * 3;
                    if (metadata.status == libcamera::FrameMetadata::FrameStartup) {
                        // Pipeline startup frames are expected and are not inspection images.
                    } else if (metadata.status == libcamera::FrameMetadata::FrameSuccess &&
                        !planes.empty() &&
                        planes.front().bytesused >= required_bytes &&
                        memory_it->planes.front().length >= required_bytes) {
                        ++acquired_frames_;
                        if (!frame_delivery_pending_.exchange(true)) {
                            const QImage view(
                                static_cast<const uchar*>(memory_it->planes.front().address),
                                width_, height_, stride_, QImage::Format_BGR888);
                            QImage owned_image = view.convertToFormat(QImage::Format_RGB888);
                            const quint64 sequence = metadata.sequence;
                            const qint64 timestamp_ns = static_cast<qint64>(metadata.timestamp);
                            const bool queued = QMetaObject::invokeMethod(
                                owner_,
                                [this, image = std::move(owned_image), sequence, timestamp_ns,
                                 generation = generation_.load()]() {
                                    if (!running_ || generation != generation_) {
                                        return;
                                    }
                                    frame_delivery_pending_ = false;
                                    Q_EMIT owner_->frameReady(image, sequence, timestamp_ns);
                                },
                                Qt::QueuedConnection);
                            if (!queued) {
                                frame_delivery_pending_ = false;
                                reportCaptureError(QStringLiteral("Unable to queue camera frame for UI delivery"));
                            }
                        } else {
                            ++dropped_frames_;
                        }
                    } else {
                        reportCaptureError(
                            QString("libcamera delivered an incomplete RGB frame (used %1, need %2, mapped %3, stride %4)")
                                .arg(planes.empty() ? 0 : planes.front().bytesused)
                                .arg(required_bytes)
                                .arg(memory_it->planes.front().length)
                                .arg(stride_));
                    }
                } else {
                    reportCaptureError(QStringLiteral("libcamera returned an unknown frame buffer"));
                }
            }
        } else if (running_) {
            reportCaptureError(QStringLiteral("libcamera request completed with an error"));
        }

        if (!running_) {
            return;
        }
        request->reuse(libcamera::Request::ReuseBuffers);
        if (camera_->queueRequest(request) != 0) {
            reportCaptureError(QStringLiteral("libcamera failed to re-queue a capture request"));
        }
    }

    void reportCaptureError(const QString& message) {
        const quint64 generation = generation_;
        if (!running_.exchange(false)) {
            return;
        }
        QMetaObject::invokeMethod(owner_, [this, message, generation] {
            if (generation == generation_) {
                Q_EMIT owner_->captureError(message);
            }
        }, Qt::QueuedConnection);
    }

    bool fail(const QString& message, QString* error_message) const {
        if (error_message) {
            *error_message = message;
        }
        return false;
    }

    bool failAndCleanup(const QString& message, QString* error_message) {
        cleanupResources();
        if (camera_ && acquired_) {
            camera_->release();
            acquired_ = false;
        }
        camera_.reset();
        if (manager_) {
            manager_->stop();
            manager_.reset();
        }
        return fail(message, error_message);
    }

    void cleanupResources() {
        if (allocator_ && stream_) {
            allocator_->free(stream_);
        }
        allocator_.reset();
        requests_.clear();
        for (const auto& memory : buffer_memory_) {
            for (const auto& plane : memory.planes) {
                if (plane.address != MAP_FAILED) {
                    munmap(plane.address, plane.length);
                }
            }
        }
        buffer_memory_.clear();
        stream_ = nullptr;
        configuration_.reset();
    }

    CameraManager* owner_ = nullptr;
    std::unique_ptr<libcamera::CameraManager> manager_;
    std::shared_ptr<libcamera::Camera> camera_;
    std::unique_ptr<libcamera::CameraConfiguration> configuration_;
    std::unique_ptr<libcamera::FrameBufferAllocator> allocator_;
    std::vector<std::unique_ptr<libcamera::Request>> requests_;
    std::vector<BufferMemory> buffer_memory_;
    cv::VideoCapture v4l2_capture_;
    std::thread v4l2_thread_;
    libcamera::Stream* stream_ = nullptr;
    QString camera_id_;
    int width_ = 0;
    int height_ = 0;
    int stride_ = 0;
    bool acquired_ = false;
    bool streaming_ = false;
    std::atomic<quint64> generation_{0};
    std::atomic<quint64> acquired_frames_{0};
    std::atomic<quint64> dropped_frames_{0};
    std::atomic<bool> running_{false};
    std::atomic<bool> frame_delivery_pending_{false};
};

CameraManager::CameraManager(QObject* parent)
    : QObject(parent), impl_(std::make_unique<Impl>(this)), selected_camera_(settings_.camera_id) {}

CameraManager::~CameraManager() = default;

std::vector<CameraDevice> CameraManager::enumerate(QString* error_message) const {
    std::vector<CameraDevice> video_devices;
    std::vector<int64_t> usb_nodes;
    QString device_access_error;
    bool video_nodes_visible = false;

    std::error_code directory_error;
    std::filesystem::directory_iterator entry("/dev", directory_error);
    const std::filesystem::directory_iterator end;
    for (; entry != end; entry.increment(directory_error)) {
        if (directory_error) {
            break;
        }
        const std::filesystem::path device_path = entry->path();
        const std::string name = device_path.filename().string();
        if (name.rfind("media", 0) == 0) {
            video_nodes_visible = true;
        }
        if (name.rfind("video", 0) != 0 || name.size() == 5 ||
            !std::all_of(name.begin() + 5, name.end(), [](unsigned char character) {
                return std::isdigit(character) != 0;
            })) {
            continue;
        }
        video_nodes_visible = true;
        const int descriptor = ::open(device_path.c_str(), O_RDONLY | O_NONBLOCK);
        if (descriptor < 0) {
            if ((errno == EACCES || errno == EPERM) && device_access_error.isEmpty()) {
                device_access_error = QString("Linux denied access to video device '%1'")
                                          .arg(QString::fromStdString(device_path.string()));
            }
            continue;
        }
        v4l2_capability capabilities{};
        const bool queried = ::ioctl(descriptor, VIDIOC_QUERYCAP, &capabilities) == 0;
        struct stat node_info{};
        const bool have_node_number = ::fstat(descriptor, &node_info) == 0;
        ::close(descriptor);
        if (!queried) {
            continue;
        }
        const std::uint32_t device_capabilities =
            capabilities.capabilities & V4L2_CAP_DEVICE_CAPS
                ? capabilities.device_caps
                : capabilities.capabilities;
        const auto* driver = reinterpret_cast<const char*>(capabilities.driver);
        const std::string_view driver_name(driver, strnlen(driver, sizeof(capabilities.driver)));
        // Raspberry Pi CSI receivers and ISPs expose internal capture nodes that libcamera manages.
        if (driver_name == "rp1-cfe" || driver_name == "pispbe" ||
            driver_name == "unicam" || driver_name == "bcm2835-isp") {
            continue;
        }
        if ((device_capabilities & (V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_VIDEO_CAPTURE_MPLANE)) != 0 &&
            (device_capabilities & V4L2_CAP_STREAMING) != 0) {
            const auto* card = reinterpret_cast<const char*>(capabilities.card);
            const std::string card_name(card, strnlen(card, sizeof(capabilities.card)));
            const std::string id = "v4l2:" + device_path.string();
            const std::string display_name = card_name.empty()
                                                 ? device_path.string()
                                                 : card_name + " (" + device_path.string() + ")";
            video_devices.push_back({id, display_name + " [V4L2]"});
            if (driver_name == "uvcvideo" && have_node_number) {
                usb_nodes.push_back(static_cast<int64_t>(node_info.st_rdev));
            }
        }
    }

    std::vector<CameraDevice> camera_ids;
    QString libcamera_error;
    impl_->enumerateLibcamera(camera_ids, libcamera_error, usb_nodes);
    camera_ids.insert(camera_ids.end(), video_devices.begin(), video_devices.end());

    if (camera_ids.empty() && error_message) {
        if (!device_access_error.isEmpty()) {
            *error_message = device_access_error;
        } else if (directory_error) {
            *error_message = QString("Unable to enumerate video devices: %1")
                                 .arg(QString::fromStdString(directory_error.message()));
        } else if (!video_nodes_visible) {
            *error_message = QStringLiteral("This session cannot see any Linux camera devices. "
                                            "If the camera works in a Raspberry Pi terminal, launch the app there.");
        } else if (!libcamera_error.isEmpty()) {
            *error_message = libcamera_error;
        } else {
            *error_message = QStringLiteral("No compatible camera devices were detected");
        }
    } else if (error_message) {
        error_message->clear();
    }
    return camera_ids;
}

std::vector<Resolution> CameraManager::usbResolutions(const std::string& camera_id) const {
    std::vector<Resolution> resolutions;
    if (camera_id.rfind("v4l2:", 0) != 0) {
        return resolutions;
    }
    const auto close_device = [](int* fd) { if (*fd >= 0) ::close(*fd); };
    int fd = ::open(camera_id.c_str() + 5, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    const std::unique_ptr<int, decltype(close_device)> device(&fd, close_device);
    if (fd < 0) {
        return resolutions;
    }
    v4l2_fmtdesc format{};
    format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    for (; ::ioctl(fd, VIDIOC_ENUM_FMT, &format) == 0; ++format.index) {
        v4l2_frmsizeenum size{};
        size.pixel_format = format.pixelformat;
        for (; ::ioctl(fd, VIDIOC_ENUM_FRAMESIZES, &size) == 0; ++size.index) {
            if (size.type != V4L2_FRMSIZE_TYPE_DISCRETE) {
                continue;
            }
            const Resolution mode{static_cast<int>(size.discrete.width),
                                  static_cast<int>(size.discrete.height)};
            if (std::none_of(resolutions.begin(), resolutions.end(), [&](const Resolution& existing) {
                    return existing.width == mode.width && existing.height == mode.height;
                })) {
                resolutions.push_back(mode);
            }
        }
    }
    return resolutions;
}

bool CameraManager::selectCamera(const std::string& camera_id) {
    if (impl_->isRunning() || camera_id.empty()) {
        return false;
    }
    selected_camera_ = camera_id;
    settings_.camera_id = camera_id;
    settings_.use_libcamera = camera_id.rfind("v4l2:", 0) != 0;
    return true;
}

const std::string& CameraManager::selectedCamera() const {
    return selected_camera_;
}

bool CameraManager::configure(const CameraSettings& settings) {
    if (impl_->isRunning()) {
        return false;
    }
    settings_ = settings;
    if (!settings.camera_id.empty()) {
        selected_camera_ = settings.camera_id;
    }
    return true;
}

const CameraSettings& CameraManager::settings() const {
    return settings_;
}

bool CameraManager::start(QString* error_message) {
    return start(settings_, error_message);
}

bool CameraManager::start(const CameraSettings& settings, QString* error_message) {
    if (!configure(settings)) {
        if (error_message) {
            *error_message = "Camera settings cannot be changed while capture is running";
        }
        return false;
    }
    if (selected_camera_.empty()) {
        if (error_message) {
            *error_message = "No camera has been selected";
        }
        return false;
    }
    const bool started = impl_->start(settings_, error_message);
    if (started) {
        selected_camera_ = impl_->cameraId().toStdString();
        settings_.camera_id = selected_camera_;
    }
    return started;
}

void CameraManager::stop() {
    impl_->stop();
    selected_camera_.clear();
    settings_.camera_id.clear();
}

CaptureCounts CameraManager::counts() const {
    return impl_->counts();
}

bool CameraManager::isRunning() const {
    return impl_->isRunning();
}

}  // namespace industrialvision::camera

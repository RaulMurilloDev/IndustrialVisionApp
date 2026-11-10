#include "industrialvision/camera/camera_manager.hpp"

#include <QImage>
#include <QMetaObject>

#include <libcamera/camera.h>
#include <libcamera/camera_manager.h>
#include <libcamera/control_ids.h>
#include <libcamera/controls.h>
#include <libcamera/formats.h>
#include <libcamera/framebuffer_allocator.h>
#include <libcamera/request.h>
#include <libcamera/stream.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <sys/mman.h>
#include <utility>
#include <vector>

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

        const auto cameras = manager_->cameras();
        if (cameras.empty()) {
            return failAndCleanup("No libcamera devices were detected", error_message);
        }

        camera_ = findCamera(cameras, settings.camera_id);
        if (!camera_) {
            return failAndCleanup(
                QString("Camera '%1' was not found").arg(QString::fromStdString(settings.camera_id)),
                error_message);
        }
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
        stream_config.bufferCount = 4;

        const auto validation = configuration_->validate();
        if (validation == libcamera::CameraConfiguration::Invalid ||
            stream_config.pixelFormat != libcamera::formats::RGB888) {
            return failAndCleanup("The camera cannot provide the requested RGB888 preview format", error_message);
        }

        if (camera_->configure(configuration_.get()) != 0) {
            return failAndCleanup("libcamera rejected the viewfinder configuration", error_message);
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
        if (!manager_) {
            return;
        }

        running_ = false;
        if (camera_ && streaming_) {
            camera_->requestCompleted.disconnect(this);
            camera_->stop();
            streaming_ = false;
        }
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

private:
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
                        if (!frame_delivery_pending_.exchange(true)) {
                            const QImage view(
                                static_cast<const uchar*>(memory_it->planes.front().address),
                                width_, height_, stride_, QImage::Format_RGB888);
                            QImage owned_image = view.copy();
                            const quint64 sequence = metadata.sequence;
                            const qint64 timestamp_ns = static_cast<qint64>(metadata.timestamp);
                            const bool queued = QMetaObject::invokeMethod(
                                owner_,
                                [this, image = std::move(owned_image), sequence, timestamp_ns]() {
                                    frame_delivery_pending_ = false;
                                    Q_EMIT owner_->frameReady(image, sequence, timestamp_ns);
                                },
                                Qt::QueuedConnection);
                            if (!queued) {
                                frame_delivery_pending_ = false;
                                Q_EMIT owner_->captureError(QStringLiteral("Unable to queue camera frame for UI delivery"));
                            }
                        }
                    } else {
                        Q_EMIT owner_->captureError(
                            QString("libcamera delivered an incomplete RGB frame (used %1, need %2, mapped %3, stride %4)")
                                .arg(planes.empty() ? 0 : planes.front().bytesused)
                                .arg(required_bytes)
                                .arg(memory_it->planes.front().length)
                                .arg(stride_));
                    }
                } else {
                    Q_EMIT owner_->captureError(QStringLiteral("libcamera returned an unknown frame buffer"));
                }
            }
        } else if (running_) {
            Q_EMIT owner_->captureError(QStringLiteral("libcamera request completed with an error"));
        }

        if (!running_) {
            return;
        }
        request->reuse(libcamera::Request::ReuseBuffers);
        if (camera_->queueRequest(request) != 0) {
            running_ = false;
            Q_EMIT owner_->captureError(QStringLiteral("libcamera failed to re-queue a capture request"));
        }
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
    libcamera::Stream* stream_ = nullptr;
    QString camera_id_;
    int width_ = 0;
    int height_ = 0;
    int stride_ = 0;
    bool acquired_ = false;
    bool streaming_ = false;
    std::atomic<bool> running_{false};
    std::atomic<bool> frame_delivery_pending_{false};
};

CameraManager::CameraManager(QObject* parent)
    : QObject(parent), impl_(std::make_unique<Impl>(this)), selected_camera_(settings_.camera_id) {}

CameraManager::~CameraManager() = default;

std::vector<std::string> CameraManager::enumerate(QString* error_message) const {
    libcamera::CameraManager manager;
    if (manager.start() != 0) {
        if (error_message) {
            *error_message = "libcamera could not start the camera manager";
        }
        return {};
    }

    std::vector<std::string> camera_ids;
    for (const auto& camera : manager.cameras()) {
        camera_ids.push_back(camera->id());
    }
    manager.stop();
    return camera_ids;
}

bool CameraManager::selectCamera(const std::string& camera_id) {
    if (impl_->isRunning() || camera_id.empty()) {
        return false;
    }
    selected_camera_ = camera_id;
    settings_.camera_id = camera_id;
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
}

bool CameraManager::isRunning() const {
    return impl_->isRunning();
}

}  // namespace industrialvision::camera

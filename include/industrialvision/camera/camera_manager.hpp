#pragma once

#include <QImage>
#include <QObject>
#include <QString>

#include <memory>
#include <string>
#include <vector>

#include "industrialvision/camera/camera_settings.hpp"

namespace industrialvision::camera {

struct CameraDevice {
    std::string id;
    std::string display_name;
};

struct CaptureCounts {
    quint64 acquired = 0;
    quint64 dropped = 0;
};

class CameraManager final : public QObject {
    Q_OBJECT

public:
    explicit CameraManager(QObject* parent = nullptr);
    ~CameraManager() override;

    std::vector<CameraDevice> enumerate(QString* error_message = nullptr) const;
    std::vector<Resolution> usbResolutions(const std::string& camera_id) const;
    bool selectCamera(const std::string& camera_id);
    const std::string& selectedCamera() const;
    bool configure(const CameraSettings& settings);
    const CameraSettings& settings() const;

    bool start(QString* error_message = nullptr);
    bool start(const CameraSettings& settings, QString* error_message = nullptr);
    void stop();
    bool isRunning() const;
    CaptureCounts counts() const;

Q_SIGNALS:
    void frameReady(const QImage& image, quint64 sequence, qint64 timestamp_ns);
    void captureError(const QString& message);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
    CameraSettings settings_;
    std::string selected_camera_;
};

}  // namespace industrialvision::camera

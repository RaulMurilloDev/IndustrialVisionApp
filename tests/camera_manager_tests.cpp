#include <QColor>
#include <QImage>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <string>

#include "industrialvision/camera/camera_manager.hpp"
#include "industrialvision/camera/opencv_frame_converter.hpp"

class CameraManagerTests : public QObject {
    Q_OBJECT

private slots:
    void disabledBackendReturnsAnError() {
        industrialvision::camera::CameraManager capture;
        industrialvision::camera::CameraSettings settings;
        settings.use_libcamera = false;
        QString error;

        QVERIFY(!capture.start(settings, &error));
        QVERIFY(error.contains("disabled"));
        QVERIFY(!capture.isRunning());
    }

    void selectsV4l2DevicesWithoutLibcamera() {
        industrialvision::camera::CameraManager capture;
        const std::string device_id = "v4l2:/dev/industrialvision-test-device";
        QVERIFY(capture.selectCamera(device_id));
        QCOMPARE(capture.selectedCamera(), device_id);
        QVERIFY(!capture.settings().use_libcamera);

        QString error;
        QVERIFY(!capture.start(&error));
        QVERIFY(error.contains("USB video device"));
        QVERIFY(!capture.isRunning());
    }

    void missingLibcameraSelectionFailsWithoutCrashing() {
        industrialvision::camera::CameraManager capture;
        industrialvision::camera::CameraSettings settings;
        settings.camera_id = "industrialvision-test-missing-camera";
        QString error;

        QVERIFY(!capture.start(settings, &error));
        QVERIFY(error.contains("was not found") || error.contains("No libcamera devices"));
        QVERIFY(!capture.isRunning());
    }

    void rgb888FrameConvertsToBgrWithCorrectChannelOrder() {
        QImage rgb(2, 1, QImage::Format_RGB888);
        rgb.setPixelColor(0, 0, QColor(255, 0, 0));
        rgb.setPixelColor(1, 0, QColor(0, 255, 0));

        const cv::Mat bgr = industrialvision::camera::OpenCvFrameConverter::toBgr(rgb);
        QCOMPARE(bgr.type(), CV_8UC3);
        QCOMPARE(bgr.cols, 2);
        QCOMPARE(bgr.rows, 1);
        QCOMPARE(bgr.at<cv::Vec3b>(0, 0)[0], static_cast<uchar>(0));
        QCOMPARE(bgr.at<cv::Vec3b>(0, 0)[1], static_cast<uchar>(0));
        QCOMPARE(bgr.at<cv::Vec3b>(0, 0)[2], static_cast<uchar>(255));
        QCOMPARE(bgr.at<cv::Vec3b>(0, 1)[0], static_cast<uchar>(0));
        QCOMPARE(bgr.at<cv::Vec3b>(0, 1)[1], static_cast<uchar>(255));
        QCOMPARE(bgr.at<cv::Vec3b>(0, 1)[2], static_cast<uchar>(0));
    }

    // libcamera aborts the process when a second CameraManager exists, so enumeration while streaming must reuse it.
    void enumeratingWhileTheCameraStreamsDoesNotAbort() {
        industrialvision::camera::CameraManager capture;
        QString error;
        const auto devices = capture.enumerate(&error);
        if (devices.empty() || std::none_of(devices.begin(), devices.end(), [](const auto& device) {
                return device.id.find("imx477") != std::string::npos;
            })) {
            QSKIP("No libcamera sensor available to stream.");
        }
        industrialvision::camera::CameraSettings settings;
        settings.camera_id = "imx477";
        settings.capture_resolution = {640, 480};
        if (!capture.start(settings, &error)) {
            QSKIP(qPrintable(QString("Camera capture unavailable: %1").arg(error)));
        }
        for (int i = 0; i < 5; ++i) {
            QString refresh_error;
            const auto again = capture.enumerate(&refresh_error);
            QVERIFY(!again.empty());
            QVERIFY(capture.isRunning());
        }
        capture.stop();
        QVERIFY(!capture.isRunning());
    }

    void enumeratesDetectedCamera() {
        industrialvision::camera::CameraManager capture;
        QString error;
        const auto camera_ids = capture.enumerate(&error);
        if (camera_ids.empty() && !error.isEmpty()) {
            QSKIP(qPrintable(QString("libcamera enumeration unavailable: %1").arg(error)));
        }
        QVERIFY(!camera_ids.empty());
        QVERIFY(std::any_of(camera_ids.begin(), camera_ids.end(), [](const auto& device) {
            return !device.id.empty() && !device.display_name.empty();
        }));
    }

    void capturesRgbFrameWhenCameraIsAvailable() {
        industrialvision::camera::CameraManager capture;
        industrialvision::camera::CameraSettings settings;
        settings.camera_id = "imx477";
        settings.capture_resolution = {640, 480};
        QString error;
        if (!capture.start(settings, &error)) {
            QSKIP(qPrintable(QString("Camera capture unavailable: %1").arg(error)));
        }
        QVERIFY(!capture.configure(settings));
        QVERIFY(!capture.selectCamera("different-camera"));

        QSignalSpy frames(&capture, &industrialvision::camera::CameraManager::frameReady);
        QVERIFY(frames.isValid());
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() > 0, 5000);

        const QList<QVariant> frame_arguments = frames.takeFirst();
        const QImage frame = qvariant_cast<QImage>(frame_arguments.at(0));
        QVERIFY(!frame.isNull());
        QCOMPARE(frame.size(), QSize(640, 480));
        QCOMPARE(frame.format(), QImage::Format_RGB888);
        const cv::Mat bgr = industrialvision::camera::OpenCvFrameConverter::toBgr(frame);
        QCOMPARE(bgr.cols, 640);
        QCOMPARE(bgr.rows, 480);
        QCOMPARE(bgr.type(), CV_8UC3);

        capture.stop();
        QVERIFY(!capture.isRunning());
    }
};

QTEST_MAIN(CameraManagerTests)

#include "camera_manager_tests.moc"

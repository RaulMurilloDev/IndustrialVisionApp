#pragma once

#include <string>

namespace industrialvision::camera {

enum class FrameFormat {
    Bgr,
    Rgb,
    Yuv420,
    BayerRGGB,
    Unknown
};

struct Resolution {
    int width = 1920;
    int height = 1080;
};

struct CameraSettings {
    std::string camera_id = "imx477";
    Resolution capture_resolution{1920, 1080};
    Resolution processing_resolution{1280, 720};
    FrameFormat frame_format = FrameFormat::BayerRGGB;
    int exposure = 0;  // 0 selects auto exposure; positive values are microseconds.
    int gain = 0;
    int fps = 30;
    bool use_libcamera = true;
    int buffer_count = 4;
    int rotation_degrees = 0;
};

inline const char* frameFormatName(FrameFormat format) {
    switch (format) {
        case FrameFormat::Bgr:
            return "BGR";
        case FrameFormat::Rgb:
            return "RGB";
        case FrameFormat::Yuv420:
            return "YUV420";
        case FrameFormat::BayerRGGB:
            return "BayerRGGB";
        default:
            return "Unknown";
    }
}

}  // namespace industrialvision::camera

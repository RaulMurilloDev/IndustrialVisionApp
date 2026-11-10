#pragma once

#include <QImage>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <stdexcept>

namespace industrialvision::camera {

class OpenCvFrameConverter {
public:
    static cv::Mat toBgr(const QImage& image) {
        if (image.isNull() || image.format() != QImage::Format_RGB888) {
            throw std::invalid_argument("Camera frame must be a non-empty RGB888 image");
        }

        const cv::Mat rgb(
            image.height(),
            image.width(),
            CV_8UC3,
            const_cast<uchar*>(image.constBits()),
            static_cast<std::size_t>(image.bytesPerLine()));
        cv::Mat bgr;
        cv::cvtColor(rgb, bgr, cv::COLOR_RGB2BGR);
        return bgr;
    }
};

}  // namespace industrialvision::camera

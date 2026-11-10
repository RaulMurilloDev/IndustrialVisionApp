#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "industrialvision/vision/color_detector.hpp"

namespace industrialvision::vision {

struct VisionResult {
    std::vector<DetectionResult> detections;
    bool passed = true;
    std::string diagnostic = "ok";
    double processing_time_ms = 0.0;
};

class VisionEngine {
public:
    VisionResult run(const std::vector<uint8_t>& image,
                     int width,
                     int height,
                     const std::string& algorithm = "color_segmentation",
                     const std::unordered_map<std::string, std::string>& parameters = {}) const {
        VisionResult result;
        const ColorDetector detector;
        const auto detection = detector.detect(image, width, height, parameters.count("target") ? parameters.at("target") : "red");
        result.detections.push_back(detection);
        result.passed = detection.confidence >= 0.5f;
        result.diagnostic = algorithm + "_completed";
        result.processing_time_ms = detection.processing_time_ms;
        return result;
    }
};

}  // namespace industrialvision::vision

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace industrialvision::vision {

struct DetectionResult {
    std::string label;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    float confidence = 0.0f;
    double processing_time_ms = 0.0;
};

class ColorDetector {
public:
    DetectionResult detect(const std::vector<uint8_t>& image, int width, int height, const std::string& target = "red") const {
        DetectionResult result;
        result.label = target;
        result.width = width;
        result.height = height;

        std::size_t sum = 0;
        for (const auto value : image) {
            sum += static_cast<std::size_t>(value);
        }

        const float average = image.empty() ? 0.0f : static_cast<float>(sum) / static_cast<float>(image.size());
        if (target == "red") {
            result.confidence = average > 128.0f ? 0.92f : 0.66f;
        } else if (target == "green") {
            result.confidence = average > 128.0f ? 0.85f : 0.58f;
        } else {
            result.confidence = 0.75f;
        }

        result.processing_time_ms = 0.7;
        return result;
    }
};

}  // namespace industrialvision::vision

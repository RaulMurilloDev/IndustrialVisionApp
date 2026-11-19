#include "industrialvision/teaching/template_recognizer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <sstream>

#include <opencv2/imgproc.hpp>

namespace industrialvision::teaching {

namespace {

constexpr float kMaskedScore = -1.0f;

bool toGray(const cv::Mat& input, cv::Mat& gray, std::string& error) {
    if (input.empty()) {
        error = "image is empty";
        return false;
    }
    if (input.depth() != CV_8U) {
        error = "only 8-bit images are supported";
        return false;
    }
    switch (input.channels()) {
    case 1:
        gray = input;
        return true;
    case 3:
        cv::cvtColor(input, gray, cv::COLOR_BGR2GRAY);
        return true;
    case 4:
        cv::cvtColor(input, gray, cv::COLOR_BGRA2GRAY);
        return true;
    default:
        error = "unsupported channel count " + std::to_string(input.channels());
        return false;
    }
}

double grayStdDev(const cv::Mat& gray) {
    cv::Scalar mean;
    cv::Scalar stddev;
    cv::meanStdDev(gray, mean, stddev);
    return stddev[0];
}

// Marks windows whose contrast is too low for a meaningful correlation score.
void maskFlatWindows(const cv::Mat& scene_gray, cv::Size window, double min_stddev, cv::Mat& scores) {
    cv::Mat scene_f;
    scene_gray.convertTo(scene_f, CV_32F);
    cv::Mat squared = scene_f.mul(scene_f);
    cv::Mat mean;
    cv::Mat mean_of_squares;
    const cv::Point top_left_anchor(0, 0);
    cv::boxFilter(scene_f, mean, CV_32F, window, top_left_anchor, true, cv::BORDER_REPLICATE);
    cv::boxFilter(squared, mean_of_squares, CV_32F, window, top_left_anchor, true, cv::BORDER_REPLICATE);
    const cv::Rect valid(0, 0, scores.cols, scores.rows);
    cv::Mat variance = mean_of_squares(valid) - mean(valid).mul(mean(valid));
    const cv::Mat flat = variance < (min_stddev * min_stddev);
    scores.setTo(kMaskedScore, flat);
}

RecognitionResult failure(std::string message, double elapsed_ms = 0.0) {
    RecognitionResult result;
    result.status = RecognitionStatus::Error;
    result.message = std::move(message);
    result.elapsed_ms = elapsed_ms;
    return result;
}

std::string formatScore(double value) {
    std::ostringstream stream;
    stream.precision(3);
    stream << std::fixed << value;
    return stream.str();
}

}  // namespace

const char* statusLabel(RecognitionStatus status) {
    switch (status) {
    case RecognitionStatus::Match:
        return "MATCH";
    case RecognitionStatus::NoMatch:
        return "NO MATCH";
    case RecognitionStatus::Uncertain:
        return "UNCERTAIN";
    case RecognitionStatus::Error:
        return "ERROR";
    }
    return "ERROR";
}

std::string checkTemplate(const cv::Mat& reference_crop, const RecognitionConfig& config) {
    cv::Mat gray;
    std::string error;
    if (!toGray(reference_crop, gray, error)) {
        return "Reference image invalid: " + error;
    }
    if (config.method != kTemplateMatchingMethod) {
        return "Unsupported recognition method: " + config.method;
    }
    if (gray.cols < 2 || gray.rows < 2) {
        return "Reference image is too small.";
    }
    if (grayStdDev(gray) < config.min_template_stddev) {
        return "Reference has too little contrast (low-variance region) for template matching.";
    }
    return {};
}

RecognitionResult recognizeTemplate(const cv::Mat& reference_crop, const cv::Mat& scene,
                                    const RecognitionConfig& config) {
    const auto started = std::chrono::steady_clock::now();
    const auto elapsed = [&started] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    };
    try {
        if (!(config.match_threshold > 0.0 && config.match_threshold <= 1.0) ||
            !(config.ambiguity_margin >= 0.0)) {
            return failure("Invalid recognition configuration.");
        }

        if (const std::string template_error = checkTemplate(reference_crop, config);
            !template_error.empty()) {
            return failure(template_error);
        }
        cv::Mat template_gray;
        cv::Mat scene_gray;
        std::string error;
        if (!toGray(reference_crop, template_gray, error) || !toGray(scene, scene_gray, error)) {
            return failure("Invalid input: " + error);
        }
        if (scene_gray.cols < template_gray.cols || scene_gray.rows < template_gray.rows) {
            return failure("Search image (" + std::to_string(scene_gray.cols) + "x" +
                           std::to_string(scene_gray.rows) + ") is smaller than the reference (" +
                           std::to_string(template_gray.cols) + "x" + std::to_string(template_gray.rows) + ").");
        }

        cv::Mat scores;
        cv::matchTemplate(scene_gray, template_gray, scores, cv::TM_CCOEFF_NORMED);
        cv::patchNaNs(scores, kMaskedScore);
        scores = cv::max(cv::min(scores, 1.0), static_cast<double>(kMaskedScore));
        maskFlatWindows(scene_gray, template_gray.size(), config.min_window_stddev, scores);

        double best_score = 0.0;
        cv::Point best_location;
        cv::minMaxLoc(scores, nullptr, &best_score, nullptr, &best_location);

        RecognitionResult result;
        result.score = best_score;
        if (best_score <= static_cast<double>(kMaskedScore)) {
            result.status = RecognitionStatus::NoMatch;
            result.message = "The search image has no textured region comparable to the reference.";
            result.elapsed_ms = elapsed();
            return result;
        }
        result.has_candidate = true;
        result.candidate = cv::Rect(best_location, template_gray.size());

        // Positions overlapping the best candidate by more than half in both axes belong
        // to the same object; only peaks outside that zone count as competitors.
        cv::Mat remaining = scores.clone();
        const int half_width = std::max(1, template_gray.cols / 2);
        const int half_height = std::max(1, template_gray.rows / 2);
        const cv::Rect same_object(best_location.x - half_width + 1, best_location.y - half_height + 1,
                                   2 * half_width - 1, 2 * half_height - 1);
        remaining(same_object & cv::Rect(0, 0, remaining.cols, remaining.rows)).setTo(kMaskedScore);
        double second_score = 0.0;
        cv::Point second_location;
        cv::minMaxLoc(remaining, nullptr, &second_score, nullptr, &second_location);
        if (second_score > static_cast<double>(kMaskedScore)) {
            result.has_competitor = true;
            result.competitor = cv::Rect(second_location, template_gray.size());
            result.competitor_score = second_score;
        }

        if (best_score < config.match_threshold) {
            result.status = RecognitionStatus::NoMatch;
            result.message = "Best score " + formatScore(best_score) + " is below the provisional threshold " +
                             formatScore(config.match_threshold) + ".";
        } else if (result.has_competitor &&
                   (second_score >= config.match_threshold ||
                    best_score - second_score < config.ambiguity_margin)) {
            result.status = RecognitionStatus::Uncertain;
            result.message = "A distinct competing candidate scored " + formatScore(second_score) +
                             " against the best " + formatScore(best_score) + ".";
        } else {
            result.status = RecognitionStatus::Match;
            result.message = "Best score " + formatScore(best_score) + " meets the provisional threshold " +
                             formatScore(config.match_threshold) + ".";
        }
        result.elapsed_ms = elapsed();
        return result;
    } catch (const cv::Exception& exception) {
        return failure(std::string("OpenCV error: ") + exception.what(), elapsed());
    } catch (const std::exception& exception) {
        return failure(std::string("Recognition failed: ") + exception.what(), elapsed());
    }
}

RecognitionResult recognizeTemplateGray(const cv::Mat& reference_gray, const cv::Mat& scene_gray,
                                        const RecognitionConfig& config) {
    const auto started = std::chrono::steady_clock::now();
    RecognitionResult result;
    if (reference_gray.empty() || scene_gray.empty() ||
        reference_gray.cols > scene_gray.cols || reference_gray.rows > scene_gray.rows) {
        result.status = RecognitionStatus::Error;
        result.message = "Invalid preprocessed template or scene.";
        return result;
    }
    try {
        cv::Mat scores;
        cv::matchTemplate(scene_gray, reference_gray, scores, cv::TM_CCOEFF_NORMED);
        cv::patchNaNs(scores, kMaskedScore);
        scores = cv::max(cv::min(scores, 1.0), static_cast<double>(kMaskedScore));
        double best_score = 0.0;
        cv::Point best_location;
        cv::minMaxLoc(scores, nullptr, &best_score, nullptr, &best_location);
        result.score = best_score;
        if (best_score <= kMaskedScore) {
            result.status = RecognitionStatus::NoMatch;
            result.message = "The preprocessed search image has no comparable region.";
            return result;
        }
        result.has_candidate = true;
        result.candidate = cv::Rect(best_location, reference_gray.size());
        cv::Mat remaining = scores.clone();
        const int half_width = std::max(1, reference_gray.cols / 2);
        const int half_height = std::max(1, reference_gray.rows / 2);
        const cv::Rect same_object(best_location.x - half_width + 1,
                                   best_location.y - half_height + 1,
                                   2 * half_width - 1, 2 * half_height - 1);
        remaining(same_object & cv::Rect(0, 0, remaining.cols, remaining.rows)).setTo(kMaskedScore);
        double second_score = 0.0;
        cv::Point second_location;
        cv::minMaxLoc(remaining, nullptr, &second_score, nullptr, &second_location);
        if (second_score > kMaskedScore) {
            result.has_competitor = true;
            result.competitor = cv::Rect(second_location, reference_gray.size());
            result.competitor_score = second_score;
        }
        if (best_score < config.match_threshold) {
            result.status = RecognitionStatus::NoMatch;
        } else if (result.has_competitor &&
                   (second_score >= config.match_threshold ||
                    best_score - second_score < config.ambiguity_margin)) {
            result.status = RecognitionStatus::Uncertain;
        } else {
            result.status = RecognitionStatus::Match;
        }
    } catch (const cv::Exception& exception) {
        result.status = RecognitionStatus::Error;
        result.message = std::string("OpenCV error: ") + exception.what();
    }
    result.elapsed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return result;
}

}  // namespace industrialvision::teaching

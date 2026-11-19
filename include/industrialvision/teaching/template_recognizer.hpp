#pragma once

#include <string>

#include <opencv2/core.hpp>

namespace industrialvision::teaching {

inline constexpr const char* kTemplateMatchingMethod = "template_matching_ccoeff_normed";

// Single-template matching with cv::TM_CCOEFF_NORMED. The scene must show the
// object at a similar scale, orientation and lighting as the teaching image:
// the method is neither rotation- nor scale-invariant.
struct RecognitionConfig {
    std::string method = kTemplateMatchingMethod;
    // PROVISIONAL: raw correlation coefficient, not a probability. Not validated
    // against production data.
    double match_threshold = 0.70;
    // A distinct competing peak within this margin of the best score makes the result UNCERTAIN.
    double ambiguity_margin = 0.05;
    // Templates with a gray-level standard deviation below this are rejected.
    double min_template_stddev = 4.0;
    // Scene windows flatter than this are not scored (correlation is meaningless there).
    double min_window_stddev = 2.0;
    bool threshold_provisional = true;
};

enum class RecognitionStatus { Match, NoMatch, Uncertain, Error };

const char* statusLabel(RecognitionStatus status);

struct RecognitionResult {
    RecognitionStatus status = RecognitionStatus::Error;
    bool has_candidate = false;
    cv::Rect candidate;       // in scene pixels; valid when has_candidate
    double score = 0.0;       // raw TM_CCOEFF_NORMED peak value
    bool has_competitor = false;
    cv::Rect competitor;      // best spatially distinct competing peak
    double competitor_score = 0.0;
    double elapsed_ms = 0.0;
    std::string message;
    double winning_angle = 0.0;
    double winning_scale = 1.0;
};

// Returns an error message when the template cannot be used for matching.
std::string checkTemplate(const cv::Mat& reference_crop, const RecognitionConfig& config);

RecognitionResult recognizeTemplate(const cv::Mat& reference_crop, const cv::Mat& scene,
                                    const RecognitionConfig& config);
// Pre-converted overload used by the reference cache and coarse-to-fine matcher.
RecognitionResult recognizeTemplateGray(const cv::Mat& reference_gray, const cv::Mat& scene_gray,
                                        const RecognitionConfig& config);

}  // namespace industrialvision::teaching

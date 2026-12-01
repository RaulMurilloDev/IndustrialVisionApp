#pragma once

#include <string>
#include <vector>

#include <QString>

#include <opencv2/core.hpp>

#include "industrialvision/teaching/object_reference.hpp"
#include "industrialvision/teaching/template_recognizer.hpp"

namespace industrialvision::teaching {

// Peaks whose rectangles overlap at least this much (intersection over union) belong to the same
// physical object, even when they come from references with different template sizes.
constexpr double kSameObjectOverlap = 0.4;

struct RotatedTemplateVariant {
    cv::Mat image;
    cv::Mat original_to_variant; // 2x3 map from original crop coordinates to expanded canvas
    cv::Rect footprint;          // non-padding footprint, equal to the expanded canvas here
    double angle_degrees = 0.0;
};

// Rotates and expands a template so no object pixels are clipped. The returned affine
// matrix maps coordinates in the original crop to coordinates in the expanded canvas.
RotatedTemplateVariant createRotatedTemplateVariant(const cv::Mat& original_crop,
                                                    double angle_degrees,
                                                    double scale = 1.0);

struct ObjectPose {
    bool valid = false;
    double center_x = 0.0;
    double center_y = 0.0;
    double rotation_degrees = 0.0;
    double scale = 1.0;
    cv::Mat transform; // 2x3 affine: taught reference origin to detected image coordinates
    std::string diagnostic;
    std::vector<cv::Point2f> corners; // actual expanded-variant footprint corners in scene pixels
    double hypothesis_angle = 0.0;
    int candidate_count = 0;
};

struct RecognitionInstrumentation {
    double image_preprocessing_ms = 0.0;
    double reference_preprocessing_ms = 0.0;
    double object_localization_ms = 0.0;
    double state_roi_extraction_ms = 0.0;
    double state_comparison_ms = 0.0;
    double result_evaluation_ms = 0.0;
    double total_ms = 0.0;
    int reference_count = 0;
    int references_evaluated = 0;
    cv::Size search_image_size;
    std::vector<double> per_reference_ms;
};

struct ReferenceScore {
    QString reference_id;
    QString label;
    bool evaluated = false;  // false when this reference could not be run (see note)
    double score = 0.0;      // raw TM_CCOEFF_NORMED peak of this reference alone
    cv::Rect rect;
    std::string note;
};

struct ObjectRecognitionResult {
    RecognitionStatus status = RecognitionStatus::Error;
    bool has_candidate = false;
    cv::Rect candidate;  // location of the consolidated object (the best reference's rectangle)
    double score = 0.0;  // raw score of the best reference at that location
    QString reference_id;
    QString reference_label;  // reference responsible for the match
    int supporting_references = 0;  // distinct references at/above threshold at the same location
    int evaluated_references = 0;
    bool has_competitor = false;
    cv::Rect competitor;  // best spatially distinct competing candidate
    double competitor_score = 0.0;
    QString competitor_reference_label;
    std::vector<ReferenceScore> per_reference;  // diagnostics, one entry per reference
    double elapsed_ms = 0.0;
    std::string message;
    ObjectPose pose;
    RecognitionInstrumentation instrumentation;
};

class RecognitionCache {
public:
    RecognitionCache() = default;
    void clear();
    // Prepares grayscale and coarse/rotated variants once. Invalidates automatically when
    // the reference ids, labels, ROI or crops differ from the previously cached object.
    bool prepare(const std::vector<ReferenceExample>& references);
    const cv::Mat& gray(const QString& reference_id) const;
    const cv::Mat& coarse(const QString& reference_id) const;
    cv::Size cacheSize() const { return cache_size_; }
    int variantCount() const { return variant_count_; }
    double preprocessingMs() const { return preprocessing_ms_; }

private:
    struct Entry {
        QString id;
        cv::Mat gray;
        cv::Mat coarse;
    };
    std::vector<Entry> entries_;
    std::vector<QString> signature_;
    cv::Size cache_size_;
    int variant_count_ = 0;
    double preprocessing_ms_ = 0.0;
};

// Runs the single-template matcher once per reference and consolidates the peaks:
//  - peaks that overlap the same physical object are merged into one candidate;
//  - MATCH: the best candidate reaches the threshold and no distinct competitor does;
//  - UNCERTAIN: a spatially distinct candidate (any reference) also reaches the threshold or lies
//    within the ambiguity margin of the best score;
//  - NO MATCH: nothing reaches the threshold; ERROR: no reference could be evaluated.
// Raw scores of different references are never averaged: the candidate keeps the score of the
// reference that produced it.
ObjectRecognitionResult recognizeObject(const std::vector<ReferenceExample>& references, const cv::Mat& scene,
                                        const RecognitionConfig& config);
ObjectRecognitionResult recognizeObject(const std::vector<ReferenceExample>& references,
                                         const cv::Mat& scene,
                                         const RecognitionConfig& config,
                                         RecognitionCache& cache);

double rectOverlap(const cv::Rect& a, const cv::Rect& b);

enum class FixtureDecision { Pass, Fail, Unknown, Error };

struct FixtureResult {
    FixtureDecision decision = FixtureDecision::Error;
    RecognitionStatus object_status = RecognitionStatus::Error;
    cv::Rect expected_roi;
    cv::Rect search_bounds;
    cv::Rect detected_roi;
    cv::Mat reference_to_scene;  // 2x3 affine from the winning reference crop
    cv::Rect search_crop;
    cv::Size reference_crop_size;
    cv::Point2d expected_center;  // centre of the fixed ROI: the explicit position anchor
    cv::Point2d detected_center;  // centre of the detected object footprint
    cv::Point offset{0, 0};       // detected_center - expected_center, in camera pixels
    double score = 0.0;
    QString winning_reference;
    QString winning_reference_id;
    QString required_state;
    QString detected_state;
    std::string message;
    double elapsed_ms = 0.0;
};

// Bounded local recognition: native reference variants are searched only in the
// configured search crop, while the fixed expected ROI and tolerance remain separate.
FixtureResult recognizeFixture(const ObjectDefinition& definition,
                               const cv::Mat& scene);

}  // namespace industrialvision::teaching

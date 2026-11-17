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

double rectOverlap(const cv::Rect& a, const cv::Rect& b);

}  // namespace industrialvision::teaching

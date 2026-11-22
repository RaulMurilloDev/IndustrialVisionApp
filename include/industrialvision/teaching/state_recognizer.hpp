#pragma once

#include <string>
#include <vector>

#include <QString>

#include <opencv2/core.hpp>

#include "industrialvision/teaching/object_recognizer.hpp"
#include "industrialvision/teaching/object_reference.hpp"

namespace industrialvision::teaching {

enum class StateStatus { Recognized, Unknown, Error };

const char* stateStatusLabel(StateStatus status);

struct StateScore {
    QString state_id;
    QString state_name;
    double score = -1.0;  // best raw TM_CCOEFF_NORMED over this state's examples
    QString best_example_label;
    int examples_evaluated = 0;
};

struct StateResult {
    StateStatus status = StateStatus::Unknown;
    QString state_id;    // set when Recognized
    QString state_name;  // set when Recognized
    std::vector<StateScore> scores;  // best first
    bool object_located = false;
    bool has_roi = false;
    cv::Rect roi_in_scene;      // State ROI mapped into the new image
    cv::Rect search_window;     // roi_in_scene grown by the search margin
    double separation = 0.0;    // best minus runner-up
    double elapsed_ms = 0.0;
    std::string message;
};

// True when the object has a State ROI and examples for at least two states.
bool stateRecognitionConfigured(const ObjectDefinition& definition);

// Deterministic baseline:
//  1. The object must have been located with status MATCH; otherwise the state is UNKNOWN and
//     nothing is compared.
//  2. The stored relative State ROI is translated to the located object's top-left corner
//     (translation only: no rotation or scale compensation).
//  3. Every example crop of every state is matched (TM_CCOEFF_NORMED, grayscale, no resizing) inside the
//     State ROI grown by the configured search margin; an example's score is its best correlation there.
//  4. A state's score is the MAXIMUM over its examples; scores are never averaged or converted to probabilities.
//  5. The best state is accepted only when its score reaches min_similarity and exceeds the runner-up by at
//     least min_separation; otherwise the result is UNKNOWN. Both criteria are provisional.
StateResult evaluateState(const ObjectDefinition& definition, const ObjectRecognitionResult& object,
                          const cv::Mat& scene_bgr);

// Fixture fallback: score taught states directly in a fixed inspection search window
// when object localization is below threshold. This uses the same examples, matching
// thresholds, separation criteria, and StateStatus outcomes as evaluateState().
StateResult evaluateStateInWindow(const ObjectDefinition& definition,
                                  const cv::Mat& scene_bgr,
                                  const cv::Rect& search_window);

}  // namespace industrialvision::teaching

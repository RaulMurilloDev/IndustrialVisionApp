#include "industrialvision/teaching/state_recognizer.hpp"

#include <algorithm>
#include <chrono>
#include <sstream>

#include "industrialvision/teaching/roi_geometry.hpp"

namespace industrialvision::teaching {

namespace {

std::string formatScore(double value) {
    std::ostringstream stream;
    stream.precision(3);
    stream << std::fixed << value;
    return stream.str();
}

}  // namespace

const char* stateStatusLabel(StateStatus status) {
    switch (status) {
    case StateStatus::Recognized:
        return "RECOGNIZED";
    case StateStatus::Unknown:
        return "UNKNOWN";
    case StateStatus::Error:
        return "ERROR";
    }
    return "ERROR";
}

bool stateRecognitionConfigured(const ObjectDefinition& definition) {
    return definition.has_state_roi && populatedStateCount(definition) >= 2;
}

StateResult evaluateState(const ObjectDefinition& definition, const ObjectRecognitionResult& object,
                          const cv::Mat& scene_bgr) {
    const auto started = std::chrono::steady_clock::now();
    StateResult result;
    const auto finish = [&](StateResult& value) {
        value.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        return value;
    };

    if (object.status != RecognitionStatus::Match || !object.has_candidate) {
        result.status = StateStatus::Unknown;
        result.message = std::string("The object was not located reliably (") + statusLabel(object.status) +
                         "); the state was not evaluated.";
        return finish(result);
    }
    result.object_located = true;
    if (!stateRecognitionConfigured(definition)) {
        result.status = StateStatus::Error;
        result.message = "State recognition is not configured: define a State ROI and teach examples for at least "
                         "two states.";
        return finish(result);
    }
    if (scene_bgr.empty() || scene_bgr.depth() != CV_8U) {
        result.status = StateStatus::Error;
        result.message = "Invalid image for state evaluation.";
        return finish(result);
    }

    const QSize scene_size(scene_bgr.cols, scene_bgr.rows);
    const QRect roi = mapToScene(toQRect(definition.state_roi), QPoint(object.candidate.x, object.candidate.y));
    result.has_roi = true;
    result.roi_in_scene = toCvRect(roi);
    if (!QRect(QPoint(0, 0), scene_size).contains(roi)) {
        result.status = StateStatus::Unknown;
        result.message = "The State ROI falls outside the image at the located object position; it cannot be aligned.";
        return finish(result);
    }
    const QRect window = searchWindow(roi, definition.state.search_margin_px, scene_size);
    result.search_window = toCvRect(window);
    const cv::Mat window_pixels = scene_bgr(result.search_window);

    // Scene windows flatter than this are not scored by the matcher (correlation is undefined there).
    RecognitionConfig matching = definition.recognition;
    matching.match_threshold = 1.0;
    std::string first_error;
    for (const ObjectState& state : definition.states) {
        if (state.examples.empty()) {
            continue;
        }
        StateScore score;
        score.state_id = state.id;
        score.state_name = state.name;
        for (const StateExample& example : state.examples) {
            const RecognitionResult single = recognizeTemplate(example.crop, window_pixels, matching);
            if (single.status == RecognitionStatus::Error) {
                if (first_error.empty()) {
                    first_error = example.label.toStdString() + ": " + single.message;
                }
                continue;
            }
            ++score.examples_evaluated;
            if (single.score > score.score) {
                score.score = single.score;
                score.best_example_label = example.label;
            }
        }
        if (score.examples_evaluated > 0) {
            result.scores.push_back(std::move(score));
        }
    }
    if (result.scores.empty()) {
        result.status = StateStatus::Error;
        result.message = first_error.empty() ? "No state example could be evaluated." : first_error;
        return finish(result);
    }
    std::stable_sort(result.scores.begin(), result.scores.end(),
                     [](const StateScore& a, const StateScore& b) { return a.score > b.score; });
    if (result.scores.size() < 2) {
        result.status = StateStatus::Unknown;
        result.message = "Only one state could be scored, so the states cannot be distinguished.";
        return finish(result);
    }

    const StateScore& best = result.scores[0];
    const StateScore& runner_up = result.scores[1];
    result.separation = best.score - runner_up.score;
    const StateConfig& criteria = definition.state;
    if (best.score < criteria.min_similarity) {
        result.status = StateStatus::Unknown;
        result.message = "Best similarity " + formatScore(best.score) + " (" + best.state_name.toStdString() +
                         ") is below the provisional minimum " + formatScore(criteria.min_similarity) + ".";
    } else if (result.separation < criteria.min_separation) {
        result.status = StateStatus::Unknown;
        result.message = best.state_name.toStdString() + " (" + formatScore(best.score) + ") and " +
                         runner_up.state_name.toStdString() + " (" + formatScore(runner_up.score) +
                         ") are too similar to decide; separation " + formatScore(result.separation) +
                         " is below the provisional minimum " + formatScore(criteria.min_separation) + ".";
    } else {
        result.status = StateStatus::Recognized;
        result.state_id = best.state_id;
        result.state_name = best.state_name;
        result.message = best.state_name.toStdString() + " scored " + formatScore(best.score) + " against " +
                         runner_up.state_name.toStdString() + " " + formatScore(runner_up.score) +
                         " (separation " + formatScore(result.separation) + ").";
    }
    return finish(result);
}

}  // namespace industrialvision::teaching

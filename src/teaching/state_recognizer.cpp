#include "industrialvision/teaching/state_recognizer.hpp"

#include <algorithm>
#include <chrono>
#include <sstream>

#include <opencv2/imgproc.hpp>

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

StateResult evaluateStateInWindow(const ObjectDefinition& definition,
                                  const cv::Mat& scene_bgr,
                                  const cv::Rect& search_window) {
    const auto started = std::chrono::steady_clock::now();
    StateResult result;
    result.object_located = false;
    result.has_roi = search_window.area() > 0;
    result.roi_in_scene = search_window;
    result.search_window = search_window;

    const auto finish = [&](StateResult& value) {
        value.elapsed_ms =
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started).count();
        return value;
    };
    if (!stateRecognitionConfigured(definition)) {
        result.status = StateStatus::Error;
        result.message = "State recognition is not configured: define a State ROI and teach examples for at least two states.";
        return finish(result);
    }
    if (scene_bgr.empty() || scene_bgr.depth() != CV_8U ||
        search_window.area() <= 0 ||
        (search_window & cv::Rect(0, 0, scene_bgr.cols, scene_bgr.rows)).area() != search_window.area()) {
        result.status = StateStatus::Error;
        result.message = "Invalid fixed inspection state-search window.";
        return finish(result);
    }

    cv::Mat window_pixels = scene_bgr(search_window);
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
        result.message = first_error.empty()
                             ? "No taught-state example could be evaluated."
                             : first_error;
        return finish(result);
    }
    std::stable_sort(result.scores.begin(), result.scores.end(),
                     [](const StateScore& a, const StateScore& b) {
                         return a.score > b.score;
                     });
    if (result.scores.size() < 2) {
        result.status = StateStatus::Unknown;
        result.message = "Only one taught state could be scored reliably.";
        return finish(result);
    }

    const StateScore& best = result.scores[0];
    const StateScore& runner_up = result.scores[1];
    result.separation = best.score - runner_up.score;
    if (best.score < definition.state.min_similarity) {
        result.status = StateStatus::Unknown;
        result.message = "Best taught-state similarity " + formatScore(best.score) +
                         " (" + best.state_name.toStdString() +
                         ") is below the validated minimum " +
                         formatScore(definition.state.min_similarity) + ".";
    } else if (result.separation < definition.state.min_separation) {
        result.status = StateStatus::Unknown;
        result.message = best.state_name.toStdString() + " (" + formatScore(best.score) +
                         ") and " + runner_up.state_name.toStdString() + " (" +
                         formatScore(runner_up.score) +
                         ") are too similar to decide.";
    } else {
        result.status = StateStatus::Recognized;
        result.state_id = best.state_id;
        result.state_name = best.state_name;
        result.message = best.state_name.toStdString() + " scored " +
                         formatScore(best.score) + " against " +
                         runner_up.state_name.toStdString() + " " +
                         formatScore(runner_up.score) +
                         " (separation " + formatScore(result.separation) + ").";
    }
    return finish(result);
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
    QRect canonical = toQRect(definition.state_roi);
    cv::Rect roi;
    const double pose_center_dx =
        object.pose.center_x - (object.candidate.x + object.candidate.width * 0.5);
    const double pose_center_dy =
        object.pose.center_y - (object.candidate.y + object.candidate.height * 0.5);
    const double pose_consistency =
        std::hypot(pose_center_dx, pose_center_dy);
    const bool pose_consistent =
        pose_consistency <= std::max(object.candidate.width, object.candidate.height) * 0.25;
    if (object.pose.valid && !object.pose.transform.empty() && pose_consistent) {
        const std::vector<cv::Point2f> local_corners{
            {static_cast<float>(canonical.left()), static_cast<float>(canonical.top())},
            {static_cast<float>(canonical.right()), static_cast<float>(canonical.top())},
            {static_cast<float>(canonical.right()), static_cast<float>(canonical.bottom())},
            {static_cast<float>(canonical.left()), static_cast<float>(canonical.bottom())}};
        std::vector<cv::Point2f> scene_corners;
        cv::transform(local_corners, scene_corners, object.pose.transform);
        int min_x = scene_corners[0].x;
        int max_x = scene_corners[0].x;
        int min_y = scene_corners[0].y;
        int max_y = scene_corners[0].y;
        for (const cv::Point2f& corner : scene_corners) {
            min_x = std::min(min_x, static_cast<int>(std::floor(corner.x)));
            max_x = std::max(max_x, static_cast<int>(std::ceil(corner.x)));
            min_y = std::min(min_y, static_cast<int>(std::floor(corner.y)));
            max_y = std::max(max_y, static_cast<int>(std::ceil(corner.y)));
        }
        roi = cv::Rect(min_x, min_y, max_x - min_x, max_y - min_y);
    } else {
        double scale_x = 1.0;
        double scale_y = 1.0;
        for (const ReferenceExample& reference : definition.references) {
            if (reference.id == object.reference_id) {
                scale_x = static_cast<double>(object.candidate.width) /
                          std::max(1, reference.roi.width);
                scale_y = static_cast<double>(object.candidate.height) /
                          std::max(1, reference.roi.height);
                break;
            }
        }
        canonical = QRect(
            static_cast<int>(std::lround(canonical.x() * scale_x)),
            static_cast<int>(std::lround(canonical.y() * scale_y)),
            std::max(kMinimumStateRoiSize, static_cast<int>(std::lround(canonical.width() * scale_x))),
            std::max(kMinimumStateRoiSize, static_cast<int>(std::lround(canonical.height() * scale_y))));
        roi = toCvRect(canonical.translated(object.candidate.x, object.candidate.y));
    }
    result.has_roi = true;
    result.roi_in_scene = roi;
    const QRect roi_qt = toQRect(roi);
    if (!QRect(QPoint(0, 0), scene_size).contains(roi_qt)) {
        result.status = StateStatus::Unknown;
        result.message = "The State ROI falls outside the image at the located object position; it cannot be aligned.";
        return finish(result);
    }
    int extra_margin = 0;
    for (const ObjectState& state : definition.states) {
        for (const StateExample& example : state.examples) {
            const cv::Rect relative = example.state_roi - example.object_roi.tl();
            extra_margin = std::max({extra_margin,
                                     std::abs(relative.x - definition.state_roi.x),
                                     std::abs(relative.y - definition.state_roi.y),
                                     relative.width - definition.state_roi.width,
                                     relative.height - definition.state_roi.height});
        }
    }
    const QRect window = searchWindow(roi_qt, definition.state.search_margin_px + extra_margin, scene_size);
    result.search_window = toCvRect(window);
    cv::Mat window_pixels;
    cv::Rect aligned_window;
    const bool align_pose = object.pose.valid && !object.pose.transform.empty() && pose_consistent;
    if (align_pose) {
        const int margin = definition.state.search_margin_px + extra_margin;
        aligned_window = definition.state_roi + cv::Size(2 * margin, 2 * margin) - cv::Point(margin, margin);
        cv::Mat mapping = object.pose.transform.clone();
        mapping.at<double>(0, 2) += mapping.at<double>(0, 0) * aligned_window.x +
                                     mapping.at<double>(0, 1) * aligned_window.y;
        mapping.at<double>(1, 2) += mapping.at<double>(1, 0) * aligned_window.x +
                                     mapping.at<double>(1, 1) * aligned_window.y;
        const std::vector<cv::Point2f> corners{
            {0.0f, 0.0f}, {static_cast<float>(aligned_window.width), 0.0f},
            {static_cast<float>(aligned_window.width), static_cast<float>(aligned_window.height)},
            {0.0f, static_cast<float>(aligned_window.height)}};
        std::vector<cv::Point2f> mapped;
        cv::transform(corners, mapped, mapping);
        result.search_window = cv::boundingRect(mapped) & cv::Rect(0, 0, scene_bgr.cols, scene_bgr.rows);
        cv::warpAffine(scene_bgr, window_pixels, mapping, aligned_window.size(),
                       cv::INTER_LINEAR | cv::WARP_INVERSE_MAP, cv::BORDER_CONSTANT);
    } else {
        window_pixels = scene_bgr(result.search_window);
    }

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
            if (align_pose && single.has_candidate) {
                const cv::Rect candidate = single.candidate + aligned_window.tl();
                const std::vector<cv::Point2f> corners{
                    {static_cast<float>(candidate.x), static_cast<float>(candidate.y)},
                    {static_cast<float>(candidate.x + candidate.width - 1), static_cast<float>(candidate.y)},
                    {static_cast<float>(candidate.x + candidate.width - 1), static_cast<float>(candidate.y + candidate.height - 1)},
                    {static_cast<float>(candidate.x), static_cast<float>(candidate.y + candidate.height - 1)}};
                std::vector<cv::Point2f> mapped;
                cv::transform(corners, mapped, object.pose.transform);
                if (std::any_of(mapped.begin(), mapped.end(), [&](const cv::Point2f& point) {
                        return point.x < 0 || point.y < 0 || point.x >= scene_bgr.cols || point.y >= scene_bgr.rows;
                    })) {
                    continue;
                }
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

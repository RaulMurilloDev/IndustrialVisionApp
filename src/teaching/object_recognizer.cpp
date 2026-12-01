#include "industrialvision/teaching/object_recognizer.hpp"

#include <algorithm>
#include <chrono>
#include <set>
#include <sstream>
#include <vector>

#include <opencv2/imgproc.hpp>

#include "industrialvision/teaching/roi_geometry.hpp"
#include "industrialvision/teaching/state_recognizer.hpp"

namespace industrialvision::teaching {

namespace {

struct Peak {
    std::size_t reference = 0;
    cv::Rect rect;
    double score = 0.0;
    double angle = 0.0;
    double scale = 1.0;
    cv::Mat transform;
};

struct Cluster {
    Peak leader;
    std::set<std::size_t> references_at_threshold;
};

std::string formatScore(double value) {
    std::ostringstream stream;
    stream.precision(3);
    stream << std::fixed << value;
    return stream.str();
}

cv::Mat toGray(const cv::Mat& input) {
    if (input.empty()) {
        return {};
    }
    if (input.channels() == 1) {
        return input;
    }
    if (input.channels() == 3) {
        cv::Mat gray;
        cv::cvtColor(input, gray, cv::COLOR_BGR2GRAY);
        return gray;
    }
    if (input.channels() == 4) {
        cv::Mat gray;
        cv::cvtColor(input, gray, cv::COLOR_BGRA2GRAY);
        return gray;
    }
    return {};
}

struct RotatedVariant {
    cv::Mat image;
    cv::Mat original_to_variant;
    cv::Rect footprint;
    double angle = 0.0;
};

struct CandidateHypothesis {
    cv::Rect rect;
    double score = 0.0;
    double angle = 0.0;
    double scale = 1.0;
};

RotatedVariant makeRotatedVariant(const cv::Mat& image, double degrees, double scale = 1.0) {
    RotatedVariant variant;
    variant.angle = degrees;
    if (image.empty()) {
        return variant;
    }
    const cv::Point2f original_center((image.cols - 1) * 0.5f,
                                      (image.rows - 1) * 0.5f);
    const double radians = degrees * CV_PI / 180.0;
    const double cosine = std::cos(radians) * scale;
    const double sine = std::sin(radians) * scale;
    const float uncentered_width =
        std::abs(image.cols * cosine) + std::abs(image.rows * sine);
    const float uncentered_height =
        std::abs(image.cols * sine) + std::abs(image.rows * cosine);
    const int canvas_width = std::max(1, static_cast<int>(std::ceil(uncentered_width)));
    const int canvas_height = std::max(1, static_cast<int>(std::ceil(uncentered_height)));
    const cv::Point2f canvas_center((canvas_width - 1) * 0.5f,
                                    (canvas_height - 1) * 0.5f);

    cv::Mat original_to_canvas = (cv::Mat_<double>(2, 3) <<
                                  cosine, -sine,
                                  canvas_center.x - cosine * original_center.x +
                                      sine * original_center.y,
                                  sine, cosine,
                                  canvas_center.y - sine * original_center.x -
                                      cosine * original_center.y);
    cv::warpAffine(image, variant.image, original_to_canvas,
                   cv::Size(canvas_width, canvas_height),
                   cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(0, 0, 0));
    variant.original_to_variant = original_to_canvas;
    variant.footprint = cv::Rect(0, 0, canvas_width, canvas_height);
    return variant;
}

cv::Mat scaleVariant(const cv::Mat& image, double scale) {
    cv::Mat output;
    cv::resize(image, output, cv::Size(),
               scale, scale, scale < 1.0 ? cv::INTER_AREA : cv::INTER_LINEAR);
    return output;
}

cv::Rect mapVariantRectToOriginal(const cv::Rect& matched_variant,
                                  const cv::Mat& original_to_variant,
                                  const cv::Size& original_size) {
    cv::Mat scene_transform = original_to_variant.clone();
    scene_transform.at<double>(0, 2) += matched_variant.x;
    scene_transform.at<double>(1, 2) += matched_variant.y;
    std::vector<cv::Point2f> corners{
        {0.0f, 0.0f},
        {static_cast<float>(original_size.width - 1), 0.0f},
        {static_cast<float>(original_size.width - 1),
         static_cast<float>(original_size.height - 1)},
        {0.0f, static_cast<float>(original_size.height - 1)}};
    std::vector<cv::Point2f> scene_corners;
    cv::transform(corners, scene_corners, scene_transform);
    int min_x = static_cast<int>(std::floor(scene_corners[0].x));
    int min_y = static_cast<int>(std::floor(scene_corners[0].y));
    int max_x = static_cast<int>(std::ceil(scene_corners[0].x));
    int max_y = static_cast<int>(std::ceil(scene_corners[0].y));
    for (const cv::Point2f& point : scene_corners) {
        min_x = std::min(min_x, static_cast<int>(std::floor(point.x)));
        min_y = std::min(min_y, static_cast<int>(std::floor(point.y)));
        max_x = std::max(max_x, static_cast<int>(std::ceil(point.x)));
        max_y = std::max(max_y, static_cast<int>(std::ceil(point.y)));
    }
    return cv::Rect(min_x, min_y, max_x - min_x, max_y - min_y);
}

std::vector<CandidateHypothesis> topTemplateCandidates(const cv::Mat& template_gray,
                                                       const cv::Mat& scene_gray,
                                                       int limit = 8) {
    std::vector<CandidateHypothesis> candidates;
    if (template_gray.empty() || scene_gray.empty() ||
        template_gray.cols > scene_gray.cols || template_gray.rows > scene_gray.rows) {
        return candidates;
    }
    cv::Mat scores;
    cv::matchTemplate(scene_gray, template_gray, scores, cv::TM_CCOEFF_NORMED);
    cv::patchNaNs(scores, -1.0f);
    const int suppress_x = std::max(4, template_gray.cols / 3);
    const int suppress_y = std::max(4, template_gray.rows / 3);
    for (int i = 0; i < limit; ++i) {
        double score = 0.0;
        cv::Point location;
        cv::minMaxLoc(scores, nullptr, &score, nullptr, &location);
        if (score <= -1.0) {
            break;
        }
        cv::Rect rect(location.x, location.y, template_gray.cols, template_gray.rows);
        candidates.push_back({rect, score, 0.0, 1.0});
        cv::Rect suppress(location.x - suppress_x, location.y - suppress_y,
                          suppress_x * 2 + template_gray.cols,
                          suppress_y * 2 + template_gray.rows);
        suppress &= cv::Rect(0, 0, scores.cols, scores.rows);
        if (!suppress.empty()) {
            cv::Mat region = scores(suppress);
            region.setTo(-1.0f);
        }
    }
    return candidates;
}

RecognitionResult recognizePlausibleVariants(const cv::Mat& crop, const cv::Mat& scene,
                                             const RecognitionConfig& config) {
    if (crop.cols > scene.cols || crop.rows > scene.rows) {
        return recognizeTemplate(crop, scene, config);
    }
    RecognitionResult best = recognizeTemplate(crop, scene, config);
    double best_rotation = 0.0;
    double best_scale = 1.0;
    const std::vector<double> angles{-15.0, -10.0, -5.0, -3.0, -1.0, 1.0, 3.0, 5.0, 10.0, 15.0};
    const std::vector<double> scales{0.90, 0.95, 1.05, 1.10};
    for (double angle : angles) {
        RotatedVariant variant = makeRotatedVariant(crop, angle);
        RecognitionResult result = recognizeTemplate(variant.image, scene, config);
        if (result.status != RecognitionStatus::Error &&
            result.has_candidate && result.score > best.score) {
            result.candidate = mapVariantRectToOriginal(
                result.candidate, variant.original_to_variant, crop.size());
            if (result.has_competitor) {
                result.competitor = mapVariantRectToOriginal(
                    result.competitor, variant.original_to_variant, crop.size());
            }
            best = result;
            best_rotation = angle;
            best_scale = 1.0;
        }
    }
    for (double scale : scales) {
        cv::Mat variant = scaleVariant(crop, scale);
        RecognitionResult result = recognizeTemplate(variant, scene, config);
        if (result.status != RecognitionStatus::Error &&
            result.has_candidate && result.score > best.score) {
            best = result;
            best_rotation = 0.0;
            best_scale = scale;
        }
    }
    best.winning_angle = best_rotation;
    best.winning_scale = best_scale;
    if (best.has_candidate) {
        best.message += " Variant search rotation=" +
                        QString::number(best_rotation, 'f', 1).toStdString() +
                        "deg scale=" + QString::number(best_scale, 'f', 2).toStdString();
    }
    return best;
}

}  // namespace

RotatedTemplateVariant createRotatedTemplateVariant(const cv::Mat& original_crop,
                                                    double angle_degrees,
                                                    double scale) {
    const RotatedVariant variant = makeRotatedVariant(original_crop, angle_degrees, scale);
    return {variant.image, variant.original_to_variant,
            variant.footprint, variant.angle};
}

void RecognitionCache::clear() {
    entries_.clear();
    signature_.clear();
    cache_size_ = {};
    variant_count_ = 0;
    preprocessing_ms_ = 0.0;
}

bool RecognitionCache::prepare(const std::vector<ReferenceExample>& references) {
    const auto started = std::chrono::steady_clock::now();
    std::vector<QString> next_signature;
    next_signature.reserve(references.size());
    for (const ReferenceExample& reference : references) {
        next_signature.push_back(QStringLiteral("%1:%2:%3:%4")
                                     .arg(reference.id)
                                     .arg(reference.source_hash)
                                     .arg(reference.roi.width)
                                     .arg(reference.roi.height));
    }
    if (next_signature == signature_ && !entries_.empty()) {
        preprocessing_ms_ = 0.0;
        return true;
    }

    std::vector<Entry> next;
    next.reserve(references.size());
    for (const ReferenceExample& reference : references) {
        cv::Mat gray = toGray(reference.crop);
        if (gray.empty()) {
            continue;
        }
        cv::Mat coarse;
        cv::resize(gray, coarse, cv::Size(),
                   0.25, 0.25, cv::INTER_AREA);
        next.push_back({reference.id, gray, coarse});
    }
    entries_ = std::move(next);
    signature_ = std::move(next_signature);
    variant_count_ = static_cast<int>(entries_.size()) * 11;
    cache_size_ = cv::Size();
    preprocessing_ms_ =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return !entries_.empty();
}

const cv::Mat& RecognitionCache::gray(const QString& reference_id) const {
    static cv::Mat empty;
    for (const Entry& entry : entries_) {
        if (entry.id == reference_id) {
            return entry.gray;
        }
    }
    return empty;
}

const cv::Mat& RecognitionCache::coarse(const QString& reference_id) const {
    static cv::Mat empty;
    for (const Entry& entry : entries_) {
        if (entry.id == reference_id) {
            return entry.coarse;
        }
    }
    return empty;
}

double rectOverlap(const cv::Rect& a, const cv::Rect& b) {
    const double intersection = static_cast<double>((a & b).area());
    const double combined = static_cast<double>(a.area()) + static_cast<double>(b.area()) - intersection;
    return combined > 0.0 ? intersection / combined : 0.0;
}

FixtureResult recognizeFixture(const ObjectDefinition& definition,
                               const cv::Mat& scene) {
    const auto started = std::chrono::steady_clock::now();
    FixtureResult result;
    result.expected_roi = definition.fixture.expected_roi;
    result.required_state = definition.fixture.required_state_name;
    const int margin_x = definition.fixture.search_margin_x >= 0 ? definition.fixture.search_margin_x
                                                                  : definition.fixture.tolerance_x;
    const int margin_y = definition.fixture.search_margin_y >= 0 ? definition.fixture.search_margin_y
                                                                  : definition.fixture.tolerance_y;
    const cv::Rect scene_bounds(0, 0, scene.cols, scene.rows);
    const auto grow = [&](const cv::Rect& rect) {
        return cv::Rect(rect.x - margin_x, rect.y - margin_y, rect.width + 2 * margin_x,
                        rect.height + 2 * margin_y);
    };
    // The expected position is the ROI centre, so an ROI larger or smaller than the reference still works.
    result.expected_center = cv::Point2d(result.expected_roi.x + result.expected_roi.width * 0.5,
                                         result.expected_roi.y + result.expected_roi.height * 0.5);
    result.search_bounds = grow(result.expected_roi) & scene_bounds;

    const auto finish = [&result, started](FixtureDecision decision, RecognitionStatus status,
                                           std::string message) {
        result.decision = decision;
        result.object_status = status;
        result.message = std::move(message);
        result.elapsed_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        return result;
    };
    if (!definition.fixture.enabled) {
        return finish(FixtureDecision::Error, RecognitionStatus::Error, "Fixture search is not configured.");
    }
    if (scene.empty() || scene.depth() != CV_8U ||
        (scene.channels() != 1 && scene.channels() != 3 && scene.channels() != 4)) {
        return finish(FixtureDecision::Error, RecognitionStatus::Error, "PROCESSING ERROR: invalid inspection image.");
    }
    if (definition.fixture.tolerance_x < 0 || definition.fixture.tolerance_y < 0 ||
        result.expected_roi.width <= 0 || result.expected_roi.height <= 0) {
        return finish(FixtureDecision::Error, RecognitionStatus::Error,
                      "INVALID ROI: the expected ROI or tolerance is invalid.");
    }
    if (definition.references.empty()) {
        return finish(FixtureDecision::Error, RecognitionStatus::Error,
                      "INVALID REFERENCE: the taught object has no reference image.");
    }

    double best_score = -2.0;
    ObjectRecognitionResult best_object;
    cv::Rect best_crop;
    cv::Rect best_rect;
    const ReferenceExample* best_reference = nullptr;
    std::string first_error;
    int evaluated = 0;
    for (const ReferenceExample& reference : definition.references) {
        // Search region = ROI + margin, plus the native footprint centred on the anchor + margin, so the
        // full template fits at every permitted position regardless of the ROI size.
        const cv::Rect footprint(
            static_cast<int>(std::lround(result.expected_center.x - reference.crop.cols * 0.5)),
            static_cast<int>(std::lround(result.expected_center.y - reference.crop.rows * 0.5)),
            reference.crop.cols, reference.crop.rows);
        const cv::Rect crop = (grow(result.expected_roi) | grow(footprint)) & scene_bounds;
        if (crop.width < reference.crop.cols || crop.height < reference.crop.rows) {
            if (first_error.empty()) {
                first_error = "INVALID ROI: reference " + reference.label.toStdString() + " (" +
                              std::to_string(reference.crop.cols) + "x" + std::to_string(reference.crop.rows) +
                              ") cannot fit the search area " + std::to_string(crop.width) + "x" +
                              std::to_string(crop.height) + " inside the image.";
            }
            continue;
        }
        const ObjectRecognitionResult local = recognizeObject({reference}, scene(crop).clone(), definition.recognition);
        if (local.status == RecognitionStatus::Error) {
            if (first_error.empty()) {
                first_error = "PROCESSING ERROR: " + local.message;
            }
            continue;
        }
        ++evaluated;
        if (local.score > best_score) {
            best_score = local.score;
            best_object = local;
            best_crop = crop;
            best_reference = &reference;
            best_rect = local.has_candidate ? cv::Rect(crop.x + local.candidate.x, crop.y + local.candidate.y,
                                                       local.candidate.width, local.candidate.height)
                                            : cv::Rect();
        }
    }
    if (evaluated == 0) {
        return finish(FixtureDecision::Error, RecognitionStatus::Error,
                      first_error.empty() ? "No reference could be evaluated." : first_error);
    }
    result.score = best_score;
    result.search_crop = best_crop;
    result.search_bounds = best_crop;
    result.winning_reference = best_reference->label;
    result.winning_reference_id = best_reference->id;
    result.reference_crop_size = best_reference->crop.size();

    const std::string crop_text = std::to_string(best_crop.width) + "x" + std::to_string(best_crop.height) +
                                  " at (" + std::to_string(best_crop.x) + "," + std::to_string(best_crop.y) + ")";
    const double threshold = definition.recognition.match_threshold;
    if (best_object.status == RecognitionStatus::Uncertain) {
        return finish(FixtureDecision::Unknown, RecognitionStatus::Uncertain,
                      "AMBIGUOUS MATCH: a competing candidate scored " + formatScore(best_object.competitor_score) +
                      " against the best " + formatScore(best_score) + ".");
    }
    if (best_rect.area() == 0) {
        return finish(FixtureDecision::Unknown, RecognitionStatus::NoMatch,
                      "NO CANDIDATE: nothing comparable to the reference was found in the search area " + crop_text + ".");
    }
    if (best_score < threshold) {
        result.detected_roi = cv::Rect();
        if (!definition.fixture.state_conditions.empty() || !definition.fixture.required_state_id.isEmpty()) {
            const StateResult absence_state =
                evaluateStateInWindow(definition, scene, best_crop);
            result.detected_state = absence_state.state_name;
            if (absence_state.status == StateStatus::Error) {
                return finish(FixtureDecision::Error, RecognitionStatus::NoMatch,
                              "PROCESSING ERROR: taught-state evaluation could not run: " +
                              absence_state.message);
            }
            if (absence_state.status != StateStatus::Recognized) {
                return finish(FixtureDecision::Unknown, RecognitionStatus::NoMatch,
                              "LOW SIMILARITY: object score " + formatScore(best_score) +
                              " is below " + formatScore(threshold) +
                              "; absence state is not established: " +
                              absence_state.message);
            }

            if (!definition.fixture.state_conditions.empty()) {
                for (const auto& condition : definition.fixture.state_conditions) {
                    if (condition.state_id == absence_state.state_id) {
                        if (condition.condition.compare("ACCEPT", Qt::CaseInsensitive) == 0) {
                            return finish(FixtureDecision::Pass, RecognitionStatus::NoMatch,
                                          "ABSENCE/STATE ACCEPT: reliably recognized '" +
                                          absence_state.state_name.toStdString() + "'.");
                        }
                        if (condition.condition.compare("REJECT", Qt::CaseInsensitive) == 0) {
                            return finish(FixtureDecision::Fail, RecognitionStatus::NoMatch,
                                          "ABSENCE/STATE REJECT: reliably recognized '" +
                                          absence_state.state_name.toStdString() + "'.");
                        }
                        return finish(FixtureDecision::Unknown, RecognitionStatus::NoMatch,
                                      "ABSENCE/STATE IGNORED: '" +
                                      absence_state.state_name.toStdString() +
                                      "' is explicitly ignored.");
                    }
                }
                return finish(FixtureDecision::Unknown, RecognitionStatus::NoMatch,
                              "ABSENCE/STATE UNCERTAIN: recognized state has no configured condition.");
            }

            const ObjectState* required =
                findState(definition, definition.fixture.required_state_id);
            if (required && absence_state.state_name.compare(required->name, Qt::CaseSensitive) == 0) {
                return finish(FixtureDecision::Pass, RecognitionStatus::NoMatch,
                              "ABSENCE/STATE ACCEPT: legacy required state '" +
                              required->name.toStdString() + "' recognized.");
            }
            if (required) {
                return finish(FixtureDecision::Fail, RecognitionStatus::NoMatch,
                              "WRONG ABSENCE/STATE: recognized '" +
                              absence_state.state_name.toStdString() + "' but '" +
                              required->name.toStdString() + "' is required.");
            }
        }
        return finish(FixtureDecision::Unknown, RecognitionStatus::NoMatch,
                      "LOW SIMILARITY: best score " + formatScore(best_score) + " is below the required " +
                      formatScore(threshold) + " (search area " + crop_text +
                      "). Not treated as a detected object.");
    }

    result.detected_roi = best_rect;
    result.reference_to_scene = best_object.pose.transform.clone();
    if (!result.reference_to_scene.empty()) {
        result.reference_to_scene.at<double>(0, 2) += best_crop.x;
        result.reference_to_scene.at<double>(1, 2) += best_crop.y;
    }
    result.detected_center = cv::Point2d(best_rect.x + best_rect.width * 0.5, best_rect.y + best_rect.height * 0.5);
    result.offset = cv::Point(static_cast<int>(std::lround(result.detected_center.x - result.expected_center.x)),
                              static_cast<int>(std::lround(result.detected_center.y - result.expected_center.y)));
    if (std::abs(result.offset.x) > definition.fixture.tolerance_x ||
        std::abs(result.offset.y) > definition.fixture.tolerance_y) {
        return finish(FixtureDecision::Fail, RecognitionStatus::Match,
                      "POSITION OUT OF TOLERANCE: OFF POSITION by (" + std::to_string(result.offset.x) + ", " +
                      std::to_string(result.offset.y) + ") px; allowed +/-" +
                      std::to_string(definition.fixture.tolerance_x) + " / +/-" +
                      std::to_string(definition.fixture.tolerance_y) + " px.");
    }
    result.object_status = RecognitionStatus::Match;

    if (definition.fixture.required_state_id.isEmpty() &&
        definition.fixture.state_conditions.empty()) {
        return finish(FixtureDecision::Pass, RecognitionStatus::Match,
                      "Required object recognized (score " + formatScore(best_score) +
                      ") within the allowed position.");
    }
    if (!definition.fixture.required_state_id.isEmpty()) {
        const ObjectState* required = findState(definition, definition.fixture.required_state_id);
        if (!required) {
            return finish(FixtureDecision::Error, RecognitionStatus::Match,
                          "INVALID REFERENCE: the required state no longer exists on the taught object.");
        }
    }
    for (const auto& condition : definition.fixture.state_conditions) {
        if (findState(definition, condition.state_id) == nullptr) {
            return finish(FixtureDecision::Error, RecognitionStatus::Match,
                          "INVALID REFERENCE: a configured state no longer exists on the taught object.");
        }
    }
    if (!definition.fixture.state_conditions.empty()) {
        bool any_decision = false;
        for (const auto& condition : definition.fixture.state_conditions) {
            if (condition.condition.compare("ACCEPT", Qt::CaseInsensitive) == 0 ||
                condition.condition.compare("REJECT", Qt::CaseInsensitive) == 0) {
                any_decision = true;
                break;
            }
        }
        if (!any_decision) {
            return finish(FixtureDecision::Pass, RecognitionStatus::Match,
                          "Required object recognized; all taught states are ignored (presence-only rule).");
        }
    } else if (definition.fixture.required_state_id.isEmpty()) {
        return finish(FixtureDecision::Error, RecognitionStatus::Match,
                      "INVALID STATE CONFIGURATION.");
    }
    // Same state path as Object Teaching: translate the local pose into camera coordinates first.
    ObjectRecognitionResult object = best_object;
    object.candidate = best_rect;
    object.pose.center_x += best_crop.x;
    object.pose.center_y += best_crop.y;
    object.pose.transform = result.reference_to_scene;
    for (cv::Point2f& corner : object.pose.corners) {
        corner += cv::Point2f(static_cast<float>(best_crop.x), static_cast<float>(best_crop.y));
    }
    const StateResult state = evaluateState(definition, object, scene);
    result.detected_state = state.state_name;
    if (state.status == StateStatus::Error) {
        return finish(FixtureDecision::Error, RecognitionStatus::Match,
                      "PROCESSING ERROR: state recognition could not run: " + state.message);
    }
    if (state.status == StateStatus::Unknown) {
        return finish(FixtureDecision::Unknown, RecognitionStatus::Match,
                      "STATE UNCERTAIN: " + state.message);
    }
    if (!definition.fixture.required_state_id.isEmpty()) {
        const ObjectState* required = findState(definition, definition.fixture.required_state_id);
        if (required && state.state_name.compare(required->name, Qt::CaseSensitive) == 0) {
            return finish(FixtureDecision::Pass, RecognitionStatus::Match,
                          "Required object in position and required state '" +
                          required->name.toStdString() + "' recognized.");
        }
        return finish(FixtureDecision::Fail, RecognitionStatus::Match,
                      "WRONG STATE: recognized '" + state.state_name.toStdString() + "' but '" +
                      (required ? required->name : QString()).toStdString() + "' is required.");
    }
    if (!definition.fixture.state_conditions.empty()) {
        for (const auto& condition : definition.fixture.state_conditions) {
            if (condition.state_id == state.state_id) {
                if (condition.condition.compare("ACCEPT", Qt::CaseInsensitive) == 0) {
                    return finish(FixtureDecision::Pass, RecognitionStatus::Match,
                                  "Required object in position and state '" +
                                  state.state_name.toStdString() + "' is ACCEPT.");
                }
                if (condition.condition.compare("REJECT", Qt::CaseInsensitive) == 0) {
                    return finish(FixtureDecision::Fail, RecognitionStatus::Match,
                                  "STATE REJECT: recognized '" + state.state_name.toStdString() + "'.");
                }
                return finish(FixtureDecision::Unknown, RecognitionStatus::Match,
                              "STATE IGNORED: recognized '" + state.state_name.toStdString() +
                              "' has no explicit accept/reject result.");
            }
        }
        return finish(FixtureDecision::Unknown, RecognitionStatus::Match,
                      "STATE UNCERTAIN: recognized state has no configured condition.");
    }
    const ObjectState* required = findState(definition, definition.fixture.required_state_id);
    if (required && state.state_name.compare(required->name, Qt::CaseSensitive) == 0) {
        return finish(FixtureDecision::Pass, RecognitionStatus::Match,
                      "Required object in position and required state '" + required->name.toStdString() +
                      "' recognized.");
    }
    return finish(FixtureDecision::Fail, RecognitionStatus::Match,
                  "WRONG STATE: recognized '" + state.state_name.toStdString() + "' but '" +
                  (required ? required->name : QString()).toStdString() + "' is required.");
}

ObjectRecognitionResult recognizeObject(const std::vector<ReferenceExample>& references,
                                         const cv::Mat& scene,
                                         const RecognitionConfig& config) {
    const auto started = std::chrono::steady_clock::now();
    ObjectRecognitionResult result;
    result.instrumentation.reference_count = static_cast<int>(references.size());
    result.instrumentation.search_image_size = cv::Size(scene.cols, scene.rows);

    if (references.empty()) {
        result.status = RecognitionStatus::Error;
        result.message = "The object has no reference examples.";
        return result;
    }

    std::vector<Peak> peaks;
    std::string first_error;
    double best_raw = -1.0;
    for (std::size_t index = 0; index < references.size(); ++index) {
        const ReferenceExample& reference = references[index];
        ReferenceScore entry;
        entry.reference_id = reference.id;
        entry.label = reference.label;
        const RecognitionResult single =
            recognizePlausibleVariants(reference.crop, scene, config);
        if (single.status == RecognitionStatus::Error) {
            entry.note = single.message;
            if (first_error.empty()) {
                first_error = reference.label.toStdString() + ": " + single.message;
            }
            result.per_reference.push_back(std::move(entry));
            continue;
        }
        entry.evaluated = true;
        entry.score = single.score;
        entry.rect = single.candidate;
        best_raw = std::max(best_raw, single.score);
        ++result.instrumentation.references_evaluated;
        ++result.evaluated_references;
        if (single.has_candidate) {
            peaks.push_back({index, single.candidate, single.score,
                             single.winning_angle, single.winning_scale, cv::Mat()});
        }
        if (single.has_competitor) {
            peaks.push_back({index, single.competitor, single.competitor_score,
                             single.winning_angle, single.winning_scale, cv::Mat()});
        }
        result.per_reference.push_back(std::move(entry));
    }

    if (result.evaluated_references == 0) {
        result.status = RecognitionStatus::Error;
        result.message = first_error.empty() ? "No reference example could be evaluated." : first_error;
        return result;
    }
    if (peaks.empty()) {
        result.status = RecognitionStatus::NoMatch;
        result.score = best_raw;
        result.message = "The search image has no textured region comparable to the references.";
        return result;
    }

    std::stable_sort(peaks.begin(), peaks.end(),
                     [](const Peak& a, const Peak& b) { return a.score > b.score; });
    std::vector<Cluster> clusters;
    for (const Peak& peak : peaks) {
        auto cluster = std::find_if(clusters.begin(), clusters.end(), [&](const Cluster& existing) {
            return rectOverlap(peak.rect, existing.leader.rect) >= kSameObjectOverlap;
        });
        if (cluster == clusters.end()) {
            clusters.push_back({peak, {}});
            cluster = std::prev(clusters.end());
        }
        if (peak.score >= config.match_threshold) {
            cluster->references_at_threshold.insert(peak.reference);
        }
    }

    const Cluster& best = clusters.front();
    const ReferenceExample& responsible = references[best.leader.reference];
    result.has_candidate = true;
    result.candidate = best.leader.rect;
    result.score = best.leader.score;
    result.reference_id = responsible.id;
    result.reference_label = responsible.label;
    result.supporting_references = static_cast<int>(best.references_at_threshold.size());

    if (clusters.size() > 1) {
        const Cluster& other = clusters[1];
        result.has_competitor = true;
        result.competitor = other.leader.rect;
        result.competitor_score = other.leader.score;
        result.competitor_reference_label = references[other.leader.reference].label;
    }

    const std::string threshold_text = formatScore(config.match_threshold);
    if (best.leader.score < config.match_threshold) {
        result.status = RecognitionStatus::NoMatch;
    } else if (result.has_competitor &&
               (result.competitor_score >= config.match_threshold ||
                best.leader.score - result.competitor_score < config.ambiguity_margin)) {
        result.status = RecognitionStatus::Uncertain;
    } else {
        result.status = RecognitionStatus::Match;
    }

    ObjectPose pose;
    pose.valid = result.status == RecognitionStatus::Match;
    pose.rotation_degrees = best.leader.angle;
    pose.hypothesis_angle = best.leader.angle;
    pose.scale = best.leader.scale;
    RotatedVariant variant = makeRotatedVariant(responsible.crop,
                                                pose.rotation_degrees,
                                                pose.scale);
    cv::Mat transform = variant.original_to_variant.clone();
    std::vector<cv::Point2f> unshifted;
    std::vector<cv::Point2f> original_corners{
        {0.0f, 0.0f},
        {static_cast<float>(responsible.crop.cols - 1), 0.0f},
        {static_cast<float>(responsible.crop.cols - 1),
         static_cast<float>(responsible.crop.rows - 1)},
        {0.0f, static_cast<float>(responsible.crop.rows - 1)}};
    cv::transform(original_corners, unshifted, transform);
    int unshift_min_x = static_cast<int>(std::floor(unshifted[0].x));
    int unshift_min_y = static_cast<int>(std::floor(unshifted[0].y));
    int unshift_max_x = static_cast<int>(std::ceil(unshifted[0].x));
    int unshift_max_y = static_cast<int>(std::ceil(unshifted[0].y));
    for (const cv::Point2f& corner : unshifted) {
        unshift_min_x = std::min(unshift_min_x, static_cast<int>(std::floor(corner.x)));
        unshift_min_y = std::min(unshift_min_y, static_cast<int>(std::floor(corner.y)));
        unshift_max_x = std::max(unshift_max_x, static_cast<int>(std::ceil(corner.x)));
        unshift_max_y = std::max(unshift_max_y, static_cast<int>(std::ceil(corner.y)));
    }
    transform.at<double>(0, 2) += best.leader.rect.x - unshift_min_x;
    transform.at<double>(1, 2) += best.leader.rect.y - unshift_min_y;
    pose.transform = transform;
    cv::transform(original_corners, pose.corners, pose.transform);
    int min_x = static_cast<int>(pose.corners[0].x);
    int max_x = static_cast<int>(pose.corners[0].x);
    int min_y = static_cast<int>(pose.corners[0].y);
    int max_y = static_cast<int>(pose.corners[0].y);
    for (const cv::Point2f& corner : pose.corners) {
        min_x = std::min(min_x, static_cast<int>(std::floor(corner.x)));
        max_x = std::max(max_x, static_cast<int>(std::ceil(corner.x)));
        min_y = std::min(min_y, static_cast<int>(std::floor(corner.y)));
        max_y = std::max(max_y, static_cast<int>(std::ceil(corner.y)));
    }
    pose.center_x = min_x + (max_x - min_x) * 0.5;
    pose.center_y = min_y + (max_y - min_y) * 0.5;
    pose.valid = pose.valid && !pose.corners.empty() &&
                 cv::checkRange(pose.transform);
    pose.diagnostic = "Expanded-canvas rotation variant with original-crop corner mapping.";
    result.pose = pose;
    result.elapsed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    result.instrumentation.object_localization_ms = result.elapsed_ms;
    result.instrumentation.total_ms = result.elapsed_ms;
    return result;
}

ObjectRecognitionResult recognizeObject(const std::vector<ReferenceExample>& references,
                                         const cv::Mat& scene,
                                         const RecognitionConfig& config,
                                         RecognitionCache& cache) {
    const auto started = std::chrono::steady_clock::now();
    ObjectRecognitionResult result;
    result.instrumentation.reference_count = static_cast<int>(references.size());
    result.instrumentation.search_image_size = cv::Size(scene.cols, scene.rows);
    cv::Mat scene_gray = toGray(scene);
    if (references.empty()) {
        result.status = RecognitionStatus::Error;
        result.message = "The object has no reference examples.";
        return result;
    }
    if (scene_gray.empty()) {
        result.status = RecognitionStatus::Error;
        result.message = "Failed to preprocess recognition scene.";
        return result;
    }
    const auto prep_started = std::chrono::steady_clock::now();
    cache.prepare(references);
    cv::Mat coarse_scene;
    cv::resize(scene_gray, coarse_scene, cv::Size(), 0.25, 0.25, cv::INTER_AREA);
    result.instrumentation.image_preprocessing_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - prep_started).count();
    result.instrumentation.reference_preprocessing_ms = cache.preprocessingMs();

    std::vector<Peak> peaks;
    for (std::size_t index = 0; index < references.size(); ++index) {
        const auto ref_started = std::chrono::steady_clock::now();
        const ReferenceExample& reference = references[index];
        ReferenceScore entry;
        entry.reference_id = reference.id;
        entry.label = reference.label;
        const cv::Mat& template_gray = cache.gray(reference.id);
        const cv::Mat& coarse_template = cache.coarse(reference.id);
        if (template_gray.cols > scene_gray.cols || template_gray.rows > scene_gray.rows) {
            entry.note = "Reference template is larger than the search image.";
            result.per_reference.push_back(std::move(entry));
            result.instrumentation.per_reference_ms.push_back(0.0);
            continue;
        }
        if (template_gray.empty() || coarse_template.empty()) {
            entry.note = "Reference template could not be preprocessed.";
            result.per_reference.push_back(std::move(entry));
            result.instrumentation.per_reference_ms.push_back(0.0);
            continue;
        }
        const double coarse_factor =
            std::clamp(180.0 / std::max(1, std::max(template_gray.cols, template_gray.rows)),
                       0.25, 0.50);
        cv::Mat adaptive_coarse_scene;
        cv::resize(scene_gray, adaptive_coarse_scene, cv::Size(),
                   coarse_factor, coarse_factor, cv::INTER_AREA);
        cv::Mat adaptive_coarse_template;
        cv::resize(template_gray, adaptive_coarse_template, cv::Size(),
                   coarse_factor, coarse_factor, cv::INTER_AREA);

        std::vector<CandidateHypothesis> hypotheses;
        const std::vector<double> angles{-15.0, -10.0, -5.0, -3.0, -1.0, 0.0, 1.0, 3.0, 5.0, 10.0, 15.0};
        for (double angle : angles) {
            RotatedVariant coarse_variant =
                makeRotatedVariant(adaptive_coarse_template, angle);
            const std::vector<CandidateHypothesis> coarse_hits =
                topTemplateCandidates(coarse_variant.image, adaptive_coarse_scene, 3);
            for (CandidateHypothesis hit : coarse_hits) {
                hit.angle = angle;
                hit.scale = 1.0;
                hypotheses.push_back(hit);
            }
        }
        std::sort(hypotheses.begin(), hypotheses.end(),
                  [](const CandidateHypothesis& a, const CandidateHypothesis& b) {
                      return a.score > b.score;
                  });
        hypotheses.resize(std::min<std::size_t>(hypotheses.size(), 3));

        for (const CandidateHypothesis& hypothesis : hypotheses) {
            cv::Rect approximate(
                static_cast<int>(std::lround(hypothesis.rect.x / coarse_factor)),
                static_cast<int>(std::lround(hypothesis.rect.y / coarse_factor)),
                static_cast<int>(std::lround(hypothesis.rect.width / coarse_factor)),
                static_cast<int>(std::lround(hypothesis.rect.height / coarse_factor)));
            approximate &= cv::Rect(0, 0, scene_gray.cols, scene_gray.rows);
            const int pad_x = std::max(template_gray.cols, approximate.width) / 2;
            const int pad_y = std::max(template_gray.rows, approximate.height) / 2;
            QRect qt_window = searchWindow(toQRect(approximate), pad_x,
                                           QSize(scene_gray.cols, scene_gray.rows));
            cv::Rect search(qt_window.x(), qt_window.y(),
                            qt_window.width(), qt_window.height());
            cv::Mat local = scene_gray(search);

            RecognitionResult refined;
            refined.score = -1.0;
            double refined_rotation = hypothesis.angle;
            RotatedVariant winning_variant;
            for (double angle : {std::max(-15.0, hypothesis.angle - 5.0),
                                  hypothesis.angle,
                                  std::min(15.0, hypothesis.angle + 5.0)}) {
                RotatedVariant variant = makeRotatedVariant(template_gray, angle);
                RecognitionResult candidate = recognizeTemplateGray(variant.image, local, config);
                if (candidate.has_candidate && candidate.score > refined.score) {
                    refined = candidate;
                    refined_rotation = angle;
                    winning_variant = std::move(variant);
                }
            }
            if (refined.has_candidate) {
                cv::Rect variant_rect(search.x + refined.candidate.x,
                                      search.y + refined.candidate.y,
                                      refined.candidate.width,
                                      refined.candidate.height);
                if (!winning_variant.original_to_variant.empty()) {
                    variant_rect = mapVariantRectToOriginal(
                        cv::Rect(search.x + refined.candidate.x,
                                 search.y + refined.candidate.y,
                                 refined.candidate.width,
                                 refined.candidate.height),
                        winning_variant.original_to_variant,
                        template_gray.size());
                }
                if (entry.score < refined.score) {
                    entry.evaluated = true;
                    entry.score = refined.score;
                    entry.rect = variant_rect;
                    entry.note = QString("winning angle=%1")
                                     .arg(refined_rotation, 0, 'f', 1)
                                     .toStdString();
                    cv::Mat scene_transform = winning_variant.original_to_variant.clone();
                    const cv::Rect variant_origin(
                        search.x + refined.candidate.x,
                        search.y + refined.candidate.y,
                        refined.candidate.width,
                        refined.candidate.height);
                    scene_transform.at<double>(0, 2) += variant_origin.x;
                    scene_transform.at<double>(1, 2) += variant_origin.y;
                    peaks.push_back({index, variant_rect, refined.score,
                                     refined_rotation, 1.0, scene_transform});
                    ++result.evaluated_references;
                }
            }
        }
        result.per_reference.push_back(std::move(entry));
        result.instrumentation.per_reference_ms.push_back(
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ref_started).count());
    }
    result.instrumentation.references_evaluated = result.evaluated_references;
    if (result.evaluated_references == 0) {
        result.status = RecognitionStatus::Error;
        result.message = "No cached reference example could be evaluated.";
    } else if (peaks.empty()) {
        result.status = RecognitionStatus::NoMatch;
    } else {
        std::stable_sort(peaks.begin(), peaks.end(),
                         [](const Peak& a, const Peak& b) { return a.score > b.score; });
        std::vector<Cluster> clusters;
        for (const Peak& peak : peaks) {
            auto cluster = std::find_if(clusters.begin(), clusters.end(), [&](const Cluster& existing) {
                return rectOverlap(peak.rect, existing.leader.rect) >= kSameObjectOverlap;
            });
            if (cluster == clusters.end()) {
                clusters.push_back({peak, {}});
                cluster = std::prev(clusters.end());
            }
            if (peak.score >= config.match_threshold) {
                cluster->references_at_threshold.insert(peak.reference);
            }
        }
        const Cluster& best = clusters.front();
        const ReferenceExample& responsible = references[best.leader.reference];
        result.has_candidate = true;
        result.candidate = best.leader.rect;
        result.score = best.leader.score;
        result.reference_id = responsible.id;
        result.reference_label = responsible.label;
        result.supporting_references = static_cast<int>(best.references_at_threshold.size());
        if (clusters.size() > 1) {
            const Cluster& other = clusters[1];
            result.has_competitor = true;
            result.competitor = other.leader.rect;
            result.competitor_score = other.leader.score;
            result.competitor_reference_label = references[other.leader.reference].label;
        }
        if (best.leader.score < config.match_threshold) {
            result.status = RecognitionStatus::NoMatch;
        } else if (result.has_competitor &&
                   (result.competitor_score >= config.match_threshold ||
                    best.leader.score - result.competitor_score < config.ambiguity_margin)) {
            result.status = RecognitionStatus::Uncertain;
        } else {
            result.status = RecognitionStatus::Match;
        }
        ObjectPose pose;
        pose.valid = result.status == RecognitionStatus::Match;
        pose.rotation_degrees = best.leader.angle;
        pose.hypothesis_angle = best.leader.angle;
        pose.scale = best.leader.scale;
        pose.candidate_count = static_cast<int>(peaks.size());
        pose.transform = best.leader.transform.empty()
                             ? cv::Mat()
                             : best.leader.transform.clone();
        std::vector<cv::Point2f> original_corners{
            {0.0f, 0.0f},
            {static_cast<float>(responsible.crop.cols - 1), 0.0f},
            {static_cast<float>(responsible.crop.cols - 1),
             static_cast<float>(responsible.crop.rows - 1)},
            {0.0f, static_cast<float>(responsible.crop.rows - 1)}};
        if (!pose.transform.empty()) {
            cv::transform(original_corners, pose.corners, pose.transform);
            int min_x = static_cast<int>(pose.corners[0].x);
            int max_x = static_cast<int>(pose.corners[0].x);
            int min_y = static_cast<int>(pose.corners[0].y);
            int max_y = static_cast<int>(pose.corners[0].y);
            for (const cv::Point2f& corner : pose.corners) {
                min_x = std::min(min_x, static_cast<int>(std::floor(corner.x)));
                max_x = std::max(max_x, static_cast<int>(std::ceil(corner.x)));
                min_y = std::min(min_y, static_cast<int>(std::floor(corner.y)));
                max_y = std::max(max_y, static_cast<int>(std::ceil(corner.y)));
            }
            pose.center_x = min_x + (max_x - min_x) * 0.5;
            pose.center_y = min_y + (max_y - min_y) * 0.5;
            pose.valid = pose.valid && !pose.corners.empty() &&
                         cv::checkRange(pose.transform);
        } else {
            pose.valid = false;
        }
        pose.diagnostic = "Coarse-to-fine expanded-canvas template variant.";
        result.pose = pose;
    }
    result.elapsed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    result.instrumentation.object_localization_ms = result.elapsed_ms;
    result.instrumentation.total_ms = result.elapsed_ms;
    return result;
}

}  // namespace industrialvision::teaching

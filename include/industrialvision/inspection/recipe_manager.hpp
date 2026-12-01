#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "industrialvision/camera/camera_settings.hpp"
#include "industrialvision/inspection/inspection_rule.hpp"
#include "industrialvision/vision/vision_pipeline.hpp"

namespace industrialvision::inspection {

struct StateCondition {
    std::string state_id;
    std::string state_name;
    std::string condition = "IGNORE"; // ACCEPT, REJECT, or IGNORE
};

struct PresenceSegmentation {
    std::map<std::string, std::vector<cv::Point>> reference_contours;
    std::string comparison_rule_id;
    double minimum_gap_px = 0.0;
    std::optional<double> maximum_gap_px;
    bool point_distance = false;
    bool fail_if_missing = false;
    std::string landmark_name;
    std::map<std::string, cv::Point> reference_landmarks;
    double mm_per_pixel = 0.0;
    cv::Size calibration_frame_size;
};

struct PresenceRule {
    std::string id;
    std::string display_name;
    std::string object_id;
    std::string object_name;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    double threshold = 0.80;
    int tolerance_x = 20;
    int tolerance_y = 20;
    int search_margin_x = 40;
    int search_margin_y = 40;
    std::string required_state_id;
    std::string required_state_name;
    std::vector<StateCondition> state_conditions;
    bool enabled = true;
    PresenceSegmentation segmentation;
};

enum class InspectionOutcome { Pass, Fail, Hold, Error };

struct PresenceRuleResult {
    std::string rule_id;
    std::string rule_name;
    std::string object_id;
    std::string object_name;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    double similarity = -1.0;
    double required_threshold = -1.0;
    int detected_x = -1;
    int detected_y = -1;
    int detected_width = 0;
    int detected_height = 0;
    int offset_x = 0;
    int offset_y = 0;
    int tolerance_x = 0;
    int tolerance_y = 0;
    int search_margin_x = 0;
    int search_margin_y = 0;
    InspectionOutcome outcome = InspectionOutcome::Hold;
    std::string reason;
    std::string reference_id;
    std::string reference_label;
    int reference_width = 0;
    int reference_height = 0;
    int search_x = 0;
    int search_y = 0;
    int search_width = 0;
    int search_height = 0;
    std::string required_state;
    std::string recognized_state;
    double elapsed_ms = 0.0;
    std::vector<cv::Point> silhouette;
    std::optional<double> separation_px;
    std::optional<double> separation_mm;
    std::optional<cv::Point2f> landmark;
    std::optional<cv::Point2f> comparison_landmark;
    std::string landmark_name;
};

struct RecipeInspectionResult {
    std::string recipe_id;
    std::string recipe_version;
    InspectionOutcome overall = InspectionOutcome::Hold;
    std::size_t enabled_rule_count = 0;
    std::size_t evaluated_rule_count = 0;
    std::size_t pass_count = 0;
    std::size_t fail_count = 0;
    std::size_t hold_count = 0;
    std::size_t error_count = 0;
    double elapsed_ms = 0.0;
    std::vector<PresenceRuleResult> presence_results;
};

struct RecipeVersion {
    std::string product_id;
    std::string product_name;
    std::string recipe_id;
    std::string version = "1.0.0";
    camera::CameraSettings camera_settings;
    LogicalOperator rule_operator = LogicalOperator::And;
    std::vector<InspectionRule> rules;
    std::vector<PresenceRule> presence_rules;
    std::unordered_map<std::string, std::string> parameters;
    std::vector<vision::ObjectProfile> object_profiles;
    std::vector<vision::NamedRegion> named_regions;

    std::string exportJson() const {
        QJsonObject camera_json;
        camera_json.insert("camera_id", QString::fromStdString(camera_settings.camera_id));
        camera_json.insert("capture_width", camera_settings.capture_resolution.width);
        camera_json.insert("capture_height", camera_settings.capture_resolution.height);
        camera_json.insert("processing_width", camera_settings.processing_resolution.width);
        camera_json.insert("processing_height", camera_settings.processing_resolution.height);
        camera_json.insert("frame_format", QString::fromLatin1(camera::frameFormatName(camera_settings.frame_format)));
        camera_json.insert("exposure", camera_settings.exposure);
        camera_json.insert("gain", camera_settings.gain);
        camera_json.insert("rotation_degrees", camera_settings.rotation_degrees);
        camera_json.insert("fps", camera_settings.fps);
        camera_json.insert("use_libcamera", camera_settings.use_libcamera);

        QJsonArray rules_json;
        for (const auto& rule : rules) {
            QJsonObject rule_json;
            rule_json.insert("id", QString::fromStdString(rule.id));
            rule_json.insert("metric", QString::fromStdString(rule.metric));
            rule_json.insert("comparator", QString::fromStdString(rule.comparator));
            rule_json.insert("value", rule.value);
            rule_json.insert("tolerance", rule.tolerance);
            rule_json.insert("required", rule.required);
            rule_json.insert("expect_match", rule.expect_match);
            rule_json.insert("defect_message", QString::fromStdString(rule.defect_message));
            rules_json.append(rule_json);
        }

        QJsonObject parameters_json;
        for (const auto& [key, value] : parameters) {
            parameters_json.insert(QString::fromStdString(key), QString::fromStdString(value));
        }
        QJsonArray presence_rules_json;
        for (const auto& rule : presence_rules) {
            QJsonObject rule_json;
            rule_json.insert("id", QString::fromStdString(rule.id));
            rule_json.insert("display_name", QString::fromStdString(rule.display_name));
            rule_json.insert("object_id", QString::fromStdString(rule.object_id));
            rule_json.insert("object_name", QString::fromStdString(rule.object_name));
            rule_json.insert("x", rule.x);
            rule_json.insert("y", rule.y);
            rule_json.insert("width", rule.width);
            rule_json.insert("height", rule.height);
            rule_json.insert("threshold", rule.threshold);
            rule_json.insert("tolerance_x", rule.tolerance_x);
            rule_json.insert("tolerance_y", rule.tolerance_y);
            rule_json.insert("search_margin_x", rule.search_margin_x);
            rule_json.insert("search_margin_y", rule.search_margin_y);
            rule_json.insert("required_state_id", QString::fromStdString(rule.required_state_id));
            rule_json.insert("required_state_name", QString::fromStdString(rule.required_state_name));
            QJsonArray state_conditions_json;
            for (const auto& condition : rule.state_conditions) {
                state_conditions_json.append(QJsonObject{
                    {"state_id", QString::fromStdString(condition.state_id)},
                    {"state_name", QString::fromStdString(condition.state_name)},
                    {"condition", QString::fromStdString(condition.condition)}});
            }
            rule_json.insert("state_conditions", state_conditions_json);
            rule_json.insert("enabled", rule.enabled);
            const auto& segmentation = rule.segmentation;
            if (!segmentation.reference_contours.empty() || !segmentation.comparison_rule_id.empty() ||
                !segmentation.reference_landmarks.empty() || segmentation.mm_per_pixel > 0.0) {
                QJsonObject contours;
                for (const auto& [reference_id, vertices] : segmentation.reference_contours) {
                    QJsonArray points;
                    for (const auto& point : vertices) {
                        points.append(QJsonArray{point.x, point.y});
                    }
                    contours.insert(QString::fromStdString(reference_id), points);
                }
                QJsonObject landmarks;
                for (const auto& [reference_id, point] : segmentation.reference_landmarks) {
                    landmarks.insert(QString::fromStdString(reference_id), QJsonArray{point.x, point.y});
                }
                QJsonObject settings{
                    {"reference_landmarks", landmarks},
                    {"landmark_name", QString::fromStdString(segmentation.landmark_name)},
                    {"point_distance", segmentation.point_distance},
                    {"fail_if_missing", segmentation.fail_if_missing},
                    {"reference_contours", contours},
                    {"comparison_rule_id", QString::fromStdString(segmentation.comparison_rule_id)},
                    {"minimum_gap_px", segmentation.minimum_gap_px}};
                if (segmentation.maximum_gap_px) {
                    settings.insert("maximum_gap_px", *segmentation.maximum_gap_px);
                }
                if (segmentation.mm_per_pixel > 0.0) {
                    settings.insert("calibration", QJsonArray{segmentation.mm_per_pixel,
                        segmentation.calibration_frame_size.width, segmentation.calibration_frame_size.height});
                }
                rule_json.insert("segmentation", settings);
            }
            presence_rules_json.append(rule_json);
        }
        QJsonArray object_profiles_json;
        for (const auto& profile : object_profiles) {
            QJsonObject object_json;
            object_json.insert("name", QString::fromStdString(profile.name));
            object_json.insert("use_pipeline_mask", profile.use_pipeline_mask);
            object_json.insert("hue_min", profile.hue_min);
            object_json.insert("hue_max", profile.hue_max);
            object_json.insert("saturation_min", profile.saturation_min);
            object_json.insert("saturation_max", profile.saturation_max);
            object_json.insert("value_min", profile.value_min);
            object_json.insert("value_max", profile.value_max);
            object_json.insert("min_contour_area", profile.min_contour_area);
            object_json.insert("min_corner_count", profile.min_corner_count);
            object_json.insert("max_corner_count", profile.max_corner_count);
            object_json.insert("min_aspect_ratio", profile.min_aspect_ratio);
            object_json.insert("max_aspect_ratio", profile.max_aspect_ratio);
            object_json.insert("min_circularity", profile.min_circularity);
            object_json.insert("max_circularity", profile.max_circularity);
            object_json.insert("max_contour_area", profile.max_contour_area);
            object_json.insert("min_confidence", profile.min_confidence);
            QJsonArray landmarks_json;
            for (const auto& landmark : profile.landmarks) {
                QJsonObject landmark_json;
                landmark_json.insert("name", QString::fromStdString(landmark.name));
                landmark_json.insert("relative_x", landmark.relative_x);
                landmark_json.insert("relative_y", landmark.relative_y);
                landmark_json.insert("reference_object_width", landmark.reference_object_width);
                landmark_json.insert("reference_object_height", landmark.reference_object_height);
                landmark_json.insert("patch_width", landmark.patch_width);
                landmark_json.insert("patch_height", landmark.patch_height);
                landmark_json.insert("grayscale_patch",
                                     QString::fromLatin1(QByteArray(
                                         reinterpret_cast<const char*>(landmark.grayscale_patch.data()),
                                         static_cast<qsizetype>(landmark.grayscale_patch.size())).toBase64()));
                landmark_json.insert("minimum_match_score", landmark.minimum_match_score);
                landmarks_json.append(landmark_json);
            }
            object_json.insert("landmarks", landmarks_json);
            object_profiles_json.append(object_json);
        }
        QJsonArray named_regions_json;
        for (const auto& region : named_regions) {
            QJsonObject region_json;
            region_json.insert("name", QString::fromStdString(region.name));
            region_json.insert("x", region.bounds.x);
            region_json.insert("y", region.bounds.y);
            region_json.insert("width", region.bounds.width);
            region_json.insert("height", region.bounds.height);
            region_json.insert("reference_width", region.reference_width);
            region_json.insert("reference_height", region.reference_height);
            named_regions_json.append(region_json);
        }

        QJsonObject root;
        root.insert("product_id", QString::fromStdString(product_id));
        root.insert("product_name", QString::fromStdString(product_name));
        root.insert("recipe_id", QString::fromStdString(recipe_id));
        root.insert("version", QString::fromStdString(version));
        root.insert("camera", camera_json);
        root.insert("rule_operator", rule_operator == LogicalOperator::Or
                                          ? QStringLiteral("OR")
                                          : rule_operator == LogicalOperator::Not
                                                ? QStringLiteral("NOT")
                                                : QStringLiteral("AND"));
        root.insert("rules", rules_json);
        root.insert("parameters", parameters_json);
        root.insert("presence_rules", presence_rules_json);
        root.insert("object_profiles", object_profiles_json);
        root.insert("named_regions", named_regions_json);
        return QJsonDocument(root).toJson(QJsonDocument::Indented).toStdString();
    }

    static RecipeVersion importJson(const std::string& json) {
        QJsonParseError parse_error{};
        const QJsonDocument document = QJsonDocument::fromJson(QByteArray::fromStdString(json), &parse_error);
        if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
            throw std::invalid_argument("Invalid recipe JSON: " + parse_error.errorString().toStdString());
        }

        const QJsonObject root = document.object();
        const auto required_string = [&root](const char* key) {
            const QJsonValue value = root.value(QLatin1String(key));
            if (!value.isString() || value.toString().trimmed().isEmpty()) {
                throw std::invalid_argument(std::string("Recipe field is required: ") + key);
            }
            return value.toString().toStdString();
        };

        RecipeVersion recipe;
        recipe.product_id = required_string("product_id");
        recipe.product_name = required_string("product_name");
        recipe.recipe_id = required_string("recipe_id");
        recipe.version = required_string("version");

        const QJsonValue camera_value = root.value("camera");
        if (camera_value.isObject()) {
            const QJsonObject camera_json = camera_value.toObject();
            recipe.camera_settings.camera_id = camera_json.value("camera_id").toString("imx477").toStdString();
            recipe.camera_settings.capture_resolution = {
                camera_json.value("capture_width").toInt(1920),
                camera_json.value("capture_height").toInt(1080)
            };
            recipe.camera_settings.processing_resolution = {
                camera_json.value("processing_width").toInt(1280),
                camera_json.value("processing_height").toInt(720)
            };
            recipe.camera_settings.exposure = camera_json.value("exposure").toInt(0);
            recipe.camera_settings.gain = camera_json.value("gain").toInt(0);
            const auto rotation = camera_json.value("rotation_degrees");
            if (!rotation.isUndefined()) {
                const int degrees = rotation.toInt(-1);
                if (degrees < 0 || degrees >= 360 || degrees % 90 != 0) {
                    throw std::invalid_argument("Invalid camera rotation");
                }
                recipe.camera_settings.rotation_degrees = degrees;
            }
            recipe.camera_settings.fps = camera_json.value("fps").toInt(30);
            recipe.camera_settings.use_libcamera = camera_json.value("use_libcamera").toBool(true);
            const QString format = camera_json.value("frame_format").toString("BayerRGGB");
            if (format == "BGR") {
                recipe.camera_settings.frame_format = camera::FrameFormat::Bgr;
            } else if (format == "RGB") {
                recipe.camera_settings.frame_format = camera::FrameFormat::Rgb;
            } else if (format == "YUV420") {
                recipe.camera_settings.frame_format = camera::FrameFormat::Yuv420;
            } else if (format == "BayerRGGB") {
                recipe.camera_settings.frame_format = camera::FrameFormat::BayerRGGB;
            } else {
                throw std::invalid_argument("Unsupported recipe camera frame format");
            }
            if (recipe.camera_settings.capture_resolution.width <= 0 ||
                recipe.camera_settings.capture_resolution.height <= 0 ||
                recipe.camera_settings.processing_resolution.width <= 0 ||
                recipe.camera_settings.processing_resolution.height <= 0 ||
                recipe.camera_settings.fps <= 0) {
                throw std::invalid_argument("Recipe camera dimensions and frame rate must be positive");
            }
        } else if (!camera_value.isUndefined() && !camera_value.isNull()) {
            throw std::invalid_argument("Recipe camera configuration must be an object");
        }

        const QString operator_name = root.value("rule_operator").toString("AND");
        if (operator_name == "AND") {
            recipe.rule_operator = LogicalOperator::And;
        } else if (operator_name == "OR") {
            recipe.rule_operator = LogicalOperator::Or;
        } else if (operator_name == "NOT") {
            recipe.rule_operator = LogicalOperator::Not;
        } else {
            throw std::invalid_argument("Unsupported recipe rule operator");
        }
        const auto valid_name = [](const QString& name) {
            return !name.trimmed().isEmpty() && !name.contains('|');
        };
        const QJsonValue profiles_value = root.value("object_profiles");
        if (!profiles_value.isUndefined() && !profiles_value.isArray()) {
            throw std::invalid_argument("Recipe object_profiles must be an array");
        }
        std::unordered_set<std::string> profile_names;
        for (const QJsonValue& value : profiles_value.toArray()) {
            if (!value.isObject()) {
                throw std::invalid_argument("Each object profile must be an object");
            }
            const QJsonObject json_profile = value.toObject();
            const QJsonValue name_value = json_profile.value("name");
            if (!name_value.isString() || !valid_name(name_value.toString())) {
                throw std::invalid_argument("Object profile name is required and cannot contain '|'");
            }
            vision::ObjectProfile profile;
            profile.name = name_value.toString().trimmed().toStdString();
            profile.use_pipeline_mask = json_profile.value("use_pipeline_mask").toBool(false);
            if (!profile_names.insert(profile.name).second) {
                throw std::invalid_argument("Object profile names must be unique");
            }
            const auto integer = [&json_profile](const char* key, int fallback) {
                const QJsonValue field = json_profile.value(QLatin1String(key));
                return field.isDouble() ? field.toInt(fallback) : fallback;
            };
            const auto number = [&json_profile](const char* key, double fallback) {
                const QJsonValue field = json_profile.value(QLatin1String(key));
                return field.isDouble() ? field.toDouble(fallback) : fallback;
            };
            profile.hue_min = integer("hue_min", profile.hue_min);
            profile.hue_max = integer("hue_max", profile.hue_max);
            profile.saturation_min = integer("saturation_min", profile.saturation_min);
            profile.saturation_max = integer("saturation_max", profile.saturation_max);
            profile.value_min = integer("value_min", profile.value_min);
            profile.value_max = integer("value_max", profile.value_max);
            profile.min_contour_area = number("min_contour_area", profile.min_contour_area);
            profile.min_corner_count = integer("min_corner_count", profile.min_corner_count);
            profile.max_corner_count = integer("max_corner_count", profile.max_corner_count);
            profile.min_aspect_ratio = number("min_aspect_ratio", profile.min_aspect_ratio);
            profile.max_aspect_ratio = number("max_aspect_ratio", profile.max_aspect_ratio);
            profile.min_circularity = number("min_circularity", profile.min_circularity);
            profile.max_circularity = number("max_circularity", profile.max_circularity);
            profile.max_contour_area = number("max_contour_area", profile.max_contour_area);
            profile.min_confidence = number("min_confidence", profile.min_confidence);
            const QJsonValue landmarks_value = json_profile.value("landmarks");
            if (!landmarks_value.isUndefined() && !landmarks_value.isArray()) {
                throw std::invalid_argument("Object profile landmarks must be an array");
            }
            std::unordered_set<std::string> landmark_names;
            if (landmarks_value.toArray().size() > 32) {
                throw std::invalid_argument("Object profiles may contain at most 32 landmarks");
            }
            for (const QJsonValue& landmark_value : landmarks_value.toArray()) {
                if (!landmark_value.isObject()) {
                    throw std::invalid_argument("Each object landmark must be an object");
                }
                const QJsonObject landmark_json = landmark_value.toObject();
                const QJsonValue landmark_name_value = landmark_json.value("name");
                const QJsonValue patch_value = landmark_json.value("grayscale_patch");
                if (!landmark_name_value.isString() || !valid_name(landmark_name_value.toString()) ||
                    !patch_value.isString()) {
                    throw std::invalid_argument("Landmark name and grayscale template are required");
                }
                vision::LandmarkTemplate landmark;
                landmark.name = landmark_name_value.toString().trimmed().toStdString();
                landmark.relative_x = landmark_json.value("relative_x").toDouble(-1.0);
                landmark.relative_y = landmark_json.value("relative_y").toDouble(-1.0);
                landmark.reference_object_width = landmark_json.value("reference_object_width").toInt(0);
                landmark.reference_object_height = landmark_json.value("reference_object_height").toInt(0);
                landmark.patch_width = landmark_json.value("patch_width").toInt(0);
                landmark.patch_height = landmark_json.value("patch_height").toInt(0);
                landmark.minimum_match_score = landmark_json.value("minimum_match_score").toDouble(0.65);
                if (landmark.patch_width < 3 || landmark.patch_width > 128 ||
                    landmark.patch_height < 3 || landmark.patch_height > 128) {
                    throw std::invalid_argument("Landmark templates must be between 3 and 128 pixels per side");
                }
                const QByteArray patch_data = QByteArray::fromBase64(
                    patch_value.toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
                const qint64 expected_patch_size =
                    static_cast<qint64>(landmark.patch_width) * landmark.patch_height;
                if (!landmark_names.insert(landmark.name).second ||
                    landmark.reference_object_width <= 0 ||
                    landmark.reference_object_height <= 0 ||
                    landmark.patch_width < 3 || landmark.patch_height < 3 ||
                    expected_patch_size != patch_data.size() ||
                    !std::isfinite(landmark.relative_x) || landmark.relative_x < 0.0 ||
                    landmark.relative_x > 1.0 || !std::isfinite(landmark.relative_y) ||
                    landmark.relative_y < 0.0 || landmark.relative_y > 1.0 ||
                    !std::isfinite(landmark.minimum_match_score) ||
                    landmark.minimum_match_score < -1.0 || landmark.minimum_match_score > 1.0) {
                    throw std::invalid_argument("Object landmark template contains invalid values");
                }
                landmark.grayscale_patch.assign(
                    reinterpret_cast<const std::uint8_t*>(patch_data.constData()),
                    reinterpret_cast<const std::uint8_t*>(patch_data.constData()) + patch_data.size());
                profile.landmarks.push_back(std::move(landmark));
            }
            if (profile.hue_min < 0 || profile.hue_min > 179 || profile.hue_max < 0 || profile.hue_max > 179 ||
                profile.saturation_min < 0 || profile.saturation_min > 255 ||
                profile.saturation_max < profile.saturation_min || profile.saturation_max > 255 ||
                profile.value_min < 0 || profile.value_min > 255 ||
                profile.value_max < profile.value_min || profile.value_max > 255 ||
                !std::isfinite(profile.min_contour_area) || profile.min_contour_area < 0.0 ||
                !std::isfinite(profile.max_contour_area) ||
                profile.max_contour_area < profile.min_contour_area ||
                profile.min_corner_count < 0 || profile.max_corner_count < profile.min_corner_count ||
                !std::isfinite(profile.min_aspect_ratio) || !std::isfinite(profile.max_aspect_ratio) ||
                profile.min_aspect_ratio < 0.0 || profile.max_aspect_ratio < profile.min_aspect_ratio ||
                !std::isfinite(profile.min_circularity) || !std::isfinite(profile.max_circularity) ||
                profile.min_circularity < 0.0 || profile.max_circularity < profile.min_circularity ||
                profile.max_circularity > 1.0 ||
                !std::isfinite(profile.min_confidence) ||
                profile.min_confidence < 0.0 || profile.min_confidence > 100.0) {
                throw std::invalid_argument("Object profile contains invalid color or shape limits");
            }
            recipe.object_profiles.push_back(std::move(profile));
        }
        const QJsonValue regions_value = root.value("named_regions");
        if (!regions_value.isUndefined() && !regions_value.isArray()) {
            throw std::invalid_argument("Recipe named_regions must be an array");
        }
        std::unordered_set<std::string> region_names;
        for (const QJsonValue& value : regions_value.toArray()) {
            if (!value.isObject()) {
                throw std::invalid_argument("Each named region must be an object");
            }
            const QJsonObject json_region = value.toObject();
            const QJsonValue name_value = json_region.value("name");
            if (!name_value.isString() || !valid_name(name_value.toString())) {
                throw std::invalid_argument("Named region name is required and cannot contain '|'");
            }
            vision::NamedRegion region;
            region.name = name_value.toString().trimmed().toStdString();
            if (!region_names.insert(region.name).second) {
                throw std::invalid_argument("Named region names must be unique");
            }
            region.bounds.x = json_region.value("x").toInt(-1);
            region.bounds.y = json_region.value("y").toInt(-1);
            region.bounds.width = json_region.value("width").toInt(0);
            region.bounds.height = json_region.value("height").toInt(0);
            region.reference_width = json_region.value("reference_width").toInt(0);
            region.reference_height = json_region.value("reference_height").toInt(0);
            if (region.bounds.x < 0 || region.bounds.y < 0 ||
                region.bounds.width <= 0 || region.bounds.height <= 0 ||
                region.reference_width < 0 || region.reference_height < 0 ||
                ((region.reference_width == 0) != (region.reference_height == 0)) ||
                (region.reference_width > 0 &&
                 (region.bounds.width > region.reference_width ||
                  region.bounds.height > region.reference_height ||
                  region.bounds.x > region.reference_width - region.bounds.width ||
                  region.bounds.y > region.reference_height - region.bounds.height))) {
                throw std::invalid_argument("Named region bounds must be positive image coordinates");
            }
            recipe.named_regions.push_back(std::move(region));
        }

        const QJsonValue rules_value = root.value("rules");
        if (!rules_value.isUndefined() && !rules_value.isArray()) {
            throw std::invalid_argument("Recipe rules must be an array");
        }
        std::unordered_set<std::string> rule_ids;
        for (const QJsonValue& value : rules_value.toArray()) {
            if (!value.isObject()) {
                throw std::invalid_argument("Each recipe rule must be an object");
            }
            const QJsonObject rule_json = value.toObject();
            const auto rule_string = [&rule_json](const char* key) {
                const QJsonValue field = rule_json.value(QLatin1String(key));
                if (!field.isString() || field.toString().trimmed().isEmpty()) {
                    throw std::invalid_argument(std::string("Recipe rule field is required: ") + key);
                }
                return field.toString().toStdString();
            };

            InspectionRule rule;
            rule.id = rule_string("id");
            if (!rule_ids.insert(rule.id).second) {
                throw std::invalid_argument("Recipe rule IDs must be unique");
            }
            rule.metric = rule_string("metric");
            if (!supportsRecipeMeasurement(recipe, rule.metric)) {
                throw std::invalid_argument("Unsupported recipe measurement: " + rule.metric);
            }
            rule.comparator = rule_string("comparator");
            if (rule.comparator != ">=" && rule.comparator != "<=" &&
                rule.comparator != "==" && rule.comparator != ">" &&
                rule.comparator != "<") {
                throw std::invalid_argument("Unsupported recipe rule comparator");
            }
            const QJsonValue rule_value = rule_json.value("value");
            const QJsonValue tolerance_value = rule_json.value("tolerance");
            if (!rule_value.isDouble() || !tolerance_value.isDouble() ||
                !std::isfinite(rule_value.toDouble()) ||
                !std::isfinite(tolerance_value.toDouble()) ||
                rule_value.toDouble() < 0.0 ||
                tolerance_value.toDouble() < 0.0) {
                throw std::invalid_argument("Recipe rule target and tolerance must be finite and non-negative");
            }
            rule.value = rule_value.toDouble();
            rule.tolerance = tolerance_value.toDouble();
            const QJsonValue required_value = rule_json.value("required");
            if (!required_value.isBool()) {
                throw std::invalid_argument("Recipe rule required field must be boolean");
            }
            rule.required = required_value.toBool();
            const QJsonValue expect_match_value = rule_json.value("expect_match");
            if (!expect_match_value.isUndefined() && !expect_match_value.isBool()) {
                throw std::invalid_argument("Recipe rule expect_match field must be boolean");
            }
            rule.expect_match = expect_match_value.toBool(
                recipe.rule_operator != LogicalOperator::Not);
            const QJsonValue defect_message_value = rule_json.value("defect_message");
            if (!defect_message_value.isUndefined() && !defect_message_value.isString()) {
                throw std::invalid_argument("Recipe rule defect_message field must be a string");
            }
            rule.defect_message = defect_message_value.isUndefined()
                                      ? "Inspection condition failed"
                                      : defect_message_value.toString().trimmed().toStdString();
            if (rule.defect_message.empty()) {
                throw std::invalid_argument("Recipe rule defect_message cannot be empty");
            }
            recipe.rules.push_back(std::move(rule));
        }
        if (recipe.rule_operator == LogicalOperator::Not && recipe.rules.size() != 1) {
            throw std::invalid_argument("NOT rule logic requires exactly one rule");
        }
        recipe.rule_operator = LogicalOperator::And;

        const QJsonValue presence_value = root.value("presence_rules");
        if (!presence_value.isUndefined() && !presence_value.isArray()) {
            throw std::invalid_argument("Recipe presence_rules must be an array");
        }
        std::unordered_set<std::string> presence_ids;
        for (const QJsonValue& value : presence_value.toArray()) {
            if (!value.isObject()) {
                throw std::invalid_argument("Each presence rule must be an object");
            }
            const QJsonObject json = value.toObject();
            const auto string_field = [&json](const char* key) {
                const QJsonValue field = json.value(QLatin1String(key));
                if (!field.isString() || field.toString().trimmed().isEmpty()) {
                    throw std::invalid_argument(std::string("Presence rule field is required: ") + key);
                }
                return field.toString().trimmed().toStdString();
            };
            PresenceRule rule;
            rule.id = string_field("id");
            if (!presence_ids.insert(rule.id).second) {
                throw std::invalid_argument("Presence rule IDs must be unique");
            }
            rule.display_name = json.value("display_name").toString().trimmed().toStdString();
            rule.object_id = string_field("object_id");
            rule.object_name = json.value("object_name").toString().trimmed().toStdString();
            for (const char* key : {"x", "y", "width", "height", "tolerance_x", "tolerance_y"}) {
                const QJsonValue field = json.value(QLatin1String(key));
                if (!field.isDouble() || field.toInt() != field.toDouble()) {
                    throw std::invalid_argument(std::string("Presence rule field must be an integer: ") + key);
                }
            }
            rule.x = json.value("x").toInt();
            rule.y = json.value("y").toInt();
            rule.width = json.value("width").toInt();
            rule.height = json.value("height").toInt();
            rule.tolerance_x = json.value("tolerance_x").toInt();
            rule.tolerance_y = json.value("tolerance_y").toInt();
            rule.search_margin_x = json.value("search_margin_x").isDouble()
                                      ? json.value("search_margin_x").toInt()
                                      : rule.tolerance_x;
            rule.search_margin_y = json.value("search_margin_y").isDouble()
                                      ? json.value("search_margin_y").toInt()
                                      : rule.tolerance_y;
            for (const char* key : {"search_margin_x", "search_margin_y"}) {
                if (json.contains(QLatin1String(key))) {
                    const QJsonValue field = json.value(QLatin1String(key));
                    if (!field.isDouble() || field.toInt() != field.toDouble()) {
                        throw std::invalid_argument(std::string("Presence rule field must be an integer: ") + key);
                    }
                }
            }
            const QJsonValue threshold = json.value("threshold");
            if (!threshold.isDouble() || !std::isfinite(threshold.toDouble()) ||
                threshold.toDouble() < 0.0 || threshold.toDouble() > 1.0) {
                throw std::invalid_argument("Presence rule threshold must be between 0 and 1");
            }
            rule.threshold = threshold.toDouble();
            const QJsonValue enabled = json.value("enabled");
            if (!enabled.isBool()) {
                throw std::invalid_argument("Presence rule enabled field must be boolean");
            }
            rule.enabled = enabled.toBool();
            rule.required_state_id = json.value("required_state_id").toString().toStdString();
            rule.required_state_name = json.value("required_state_name").toString().toStdString();
            const QJsonValue conditions_value = json.value("state_conditions");
            if (!conditions_value.isUndefined() && !conditions_value.isArray()) {
                throw std::invalid_argument("Presence rule state_conditions must be an array");
            }
            if (conditions_value.isArray()) {
                for (const QJsonValue& condition_value : conditions_value.toArray()) {
                    if (!condition_value.isObject()) {
                        throw std::invalid_argument("Each state condition must be an object");
                    }
                    const QJsonObject condition_json = condition_value.toObject();
                    const QString state_id = condition_json.value("state_id").toString().trimmed();
                    const QString state_name = condition_json.value("state_name").toString().trimmed();
                    const QString condition = condition_json.value("condition").toString().trimmed().toUpper();
                    if (state_id.isEmpty() || state_name.isEmpty() ||
                        (condition != "ACCEPT" && condition != "REJECT" && condition != "IGNORE")) {
                        throw std::invalid_argument("Invalid state condition");
                    }
                    rule.state_conditions.push_back({
                        state_id.toStdString(), state_name.toStdString(), condition.toStdString()});
                }
            } else if (!rule.required_state_id.empty()) {
                // Legacy single-state recipes mean exactly this state is ACCEPTed and
                // every other taught state remains outside this rule's explicit conditions.
                rule.state_conditions.push_back({
                    rule.required_state_id, rule.required_state_name, "ACCEPT"});
            }
            if (rule.width <= 0 || rule.height <= 0 ||
                rule.tolerance_x < 0 || rule.tolerance_y < 0 ||
                rule.search_margin_x < 0 || rule.search_margin_y < 0) {
                throw std::invalid_argument("Presence rule ROI and tolerances must be positive");
            }
            if (json.contains("segmentation")) {
                const auto segmentation = json.value("segmentation").toObject();
                const auto contours_field = segmentation.value("reference_contours");
                const auto peer = segmentation.value("comparison_rule_id");
                const auto gap = segmentation.value("minimum_gap_px");
                if (!contours_field.isObject() || !peer.isString() || !gap.isDouble() ||
                    !std::isfinite(gap.toDouble()) || gap.toDouble() < 0.0 ||
                    peer.toString().toStdString() == rule.id) {
                    throw std::invalid_argument("Invalid inspection segmentation");
                }
                rule.segmentation.comparison_rule_id = peer.toString().toStdString();
                rule.segmentation.minimum_gap_px = gap.toDouble();
                auto& settings = rule.segmentation;
                const auto maximum = segmentation.value("maximum_gap_px");
                if (!maximum.isUndefined()) {
                    if (!maximum.isDouble() || !std::isfinite(maximum.toDouble()) ||
                        maximum.toDouble() < settings.minimum_gap_px) {
                        throw std::invalid_argument("Invalid maximum inspection separation");
                    }
                    settings.maximum_gap_px = maximum.toDouble();
                }
                const auto point_distance = segmentation.value("point_distance");
                const auto landmarks_field = segmentation.value("reference_landmarks");
                const auto name = segmentation.value("landmark_name");
                if ((!point_distance.isUndefined() && !point_distance.isBool()) ||
                    (!landmarks_field.isUndefined() && !landmarks_field.isObject()) ||
                    (!name.isUndefined() && !name.isString())) {
                    throw std::invalid_argument("Invalid inspection landmarks");
                }
                const auto fail_if_missing = segmentation.value("fail_if_missing");
                if (!fail_if_missing.isUndefined() && !fail_if_missing.isBool()) {
                    throw std::invalid_argument("Invalid missing-component setting");
                }
                settings.fail_if_missing = fail_if_missing.toBool();
                settings.point_distance = point_distance.toBool();
                settings.landmark_name = name.toString().trimmed().toStdString();
                const auto landmarks = landmarks_field.toObject();
                for (auto it = landmarks.begin(); it != landmarks.end(); ++it) {
                    const auto xy = it.value().toArray();
                    if (it.key().isEmpty() || xy.size() != 2 ||
                        xy[0].toInt(-1) < 0 || xy[1].toInt(-1) < 0 ||
                        xy[0].toInt() != xy[0].toDouble(-1) || xy[1].toInt() != xy[1].toDouble(-1)) {
                        throw std::invalid_argument("Invalid inspection landmark point");
                    }
                    settings.reference_landmarks.emplace(it.key().toStdString(),
                                                         cv::Point(xy[0].toInt(), xy[1].toInt()));
                }
                if ((!settings.reference_landmarks.empty() && settings.landmark_name.empty()) ||
                    (settings.point_distance && !settings.comparison_rule_id.empty() &&
                     settings.reference_landmarks.empty())) {
                    throw std::invalid_argument("Named landmark required");
                }
                const auto calibration_field = segmentation.value("calibration");
                if (!calibration_field.isUndefined()) {
                    const auto calibration = calibration_field.toArray();
                    if (calibration.size() != 3 || !std::isfinite(calibration[0].toDouble()) ||
                        calibration[0].toDouble() <= 0.0 ||
                        calibration[1].toInt() < 1 || calibration[2].toInt() < 1 ||
                        calibration[1].toInt() != calibration[1].toDouble() ||
                        calibration[2].toInt() != calibration[2].toDouble()) {
                        throw std::invalid_argument("Invalid inspection distance calibration");
                    }
                    settings.mm_per_pixel = calibration[0].toDouble();
                    settings.calibration_frame_size = {calibration[1].toInt(), calibration[2].toInt()};
                }
                const auto contours = contours_field.toObject();
                for (auto it = contours.begin(); it != contours.end(); ++it) {
                    const auto points = it.value().toArray();
                    if (it.key().isEmpty() || points.size() < 3 || points.size() > 1024) {
                        throw std::invalid_argument("Invalid inspection silhouette");
                    }
                    auto& vertices = rule.segmentation.reference_contours[it.key().toStdString()];
                    for (const auto& point : points) {
                        const auto xy = point.toArray();
                        if (xy.size() != 2 || !xy[0].isDouble() || !xy[1].isDouble() ||
                            xy[0].toInt(-1) < 0 || xy[1].toInt(-1) < 0 ||
                            xy[0].toInt() != xy[0].toDouble() || xy[1].toInt() != xy[1].toDouble()) {
                            throw std::invalid_argument("Invalid inspection silhouette point");
                        }
                        vertices.emplace_back(xy[0].toInt(), xy[1].toInt());
                    }
                }
            }
            recipe.presence_rules.push_back(std::move(rule));
        }

        const QJsonValue parameters_value = root.value("parameters");
        if (!parameters_value.isUndefined() && !parameters_value.isObject()) {
            throw std::invalid_argument("Recipe parameters must be an object");
        }
        const QJsonObject parameters_json = parameters_value.toObject();
        for (auto it = parameters_json.begin(); it != parameters_json.end(); ++it) {
            if (!it.value().isString()) {
                throw std::invalid_argument("Recipe parameter values must be strings");
            }
            recipe.parameters.emplace(it.key().toStdString(), it.value().toString().toStdString());
        }
        const auto scale_factor = recipe.parameters.find("vision.scale.units_per_pixel");
        const auto scale_unit = recipe.parameters.find("vision.scale.unit");
        const auto scale_width = recipe.parameters.find("vision.scale.reference_width");
        const bool has_scale_setting = scale_factor != recipe.parameters.end() ||
                                       scale_unit != recipe.parameters.end() ||
                                       scale_width != recipe.parameters.end();
        double parsed_scale_factor = 0.0;
        int parsed_scale_width = 0;
        if (has_scale_setting) {
            const auto scale_conversion = scale_factor == recipe.parameters.end()
                ? std::from_chars_result{}
                : std::from_chars(scale_factor->second.data(),
                                  scale_factor->second.data() + scale_factor->second.size(),
                                  parsed_scale_factor);
            const auto width_conversion = scale_width == recipe.parameters.end()
                ? std::from_chars_result{}
                : std::from_chars(scale_width->second.data(),
                                  scale_width->second.data() + scale_width->second.size(),
                                  parsed_scale_width);
            if (scale_factor == recipe.parameters.end() ||
                scale_unit == recipe.parameters.end() || scale_unit->second.empty() ||
                scale_unit->second == "px" || scale_width == recipe.parameters.end() ||
                scale_conversion.ec != std::errc{} ||
                scale_conversion.ptr != scale_factor->second.data() + scale_factor->second.size() ||
                !std::isfinite(parsed_scale_factor) || parsed_scale_factor <= 0.0 ||
                width_conversion.ec != std::errc{} ||
                width_conversion.ptr != scale_width->second.data() + scale_width->second.size() ||
                parsed_scale_width <= 0) {
                throw std::invalid_argument("Recipe physical scale calibration is invalid");
            }
        }
        for (const auto& rule : recipe.rules) {
            const auto unit_marker = rule.metric.rfind('|');
            if (rule.metric.rfind("object|", 0) == 0 &&
                rule.metric.find("|distance|") != std::string::npos &&
                unit_marker != std::string::npos &&
                rule.metric.substr(unit_marker + 1) != "px") {
                if (!has_scale_setting || scale_unit == recipe.parameters.end() ||
                    rule.metric.substr(unit_marker + 1) != scale_unit->second) {
                    throw std::invalid_argument("Physical distance rule requires a matching valid scale calibration");
                }
            }
        }

        return recipe;
    }

private:
    static bool supportsRecipeMeasurement(const RecipeVersion& recipe, const std::string& metric) {
        if (isSupportedMeasurement(metric) &&
            metric.rfind("object|", 0) != 0 && metric.rfind("overlap|", 0) != 0) {
            return true;
        }
        for (const auto& profile : recipe.object_profiles) {
            const std::string prefix = "object|" + profile.name + "|";
            if (metric == prefix + "count" || metric == prefix + "total_area_px" ||
                metric == prefix + "largest_area_px" || metric == prefix + "center_x_px" ||
                metric == prefix + "center_y_px" || metric == prefix + "corners" ||
                metric == prefix + "aspect_ratio" || metric == prefix + "circularity") {
                return true;
            }
            for (const auto& region : recipe.named_regions) {
                if (metric == prefix + "inside|" + region.name + "|count" ||
                    metric == prefix + "inside|" + region.name + "|minimum_coverage_percent") {
                    return true;
                }
            }
            for (const auto& landmark : profile.landmarks) {
                if (metric == prefix + "landmark|" + landmark.name + "|found_count") {
                    return true;
                }
            }
            for (std::size_t a = 0; a < profile.landmarks.size(); ++a) {
                for (std::size_t b = a + 1; b < profile.landmarks.size(); ++b) {
                    const std::string distance_prefix =
                        prefix + "distance|" + profile.landmarks[a].name + "|" +
                        profile.landmarks[b].name + "|";
                    if (metric == distance_prefix + "px" ||
                        (metric.rfind(distance_prefix, 0) == 0 &&
                         metric.size() > distance_prefix.size())) {
                        return true;
                    }
                }
            }
        }
        for (std::size_t a = 0; a < recipe.object_profiles.size(); ++a) {
            for (std::size_t b = a + 1; b < recipe.object_profiles.size(); ++b) {
                const std::string expected = "overlap|" + recipe.object_profiles[a].name + "|" +
                                             recipe.object_profiles[b].name + "|count";
                if (metric == expected) {
                    return true;
                }
            }
        }
        return false;
    }
};

class RecipeManager {
public:
    RecipeVersion createRecipe(const std::string& product_id,
                               const std::string& product_name,
                               const std::string& recipe_id,
                               const camera::CameraSettings& camera_settings = camera::CameraSettings{}) {
        RecipeVersion recipe;
        recipe.product_id = product_id;
        recipe.product_name = product_name;
        recipe.recipe_id = recipe_id;
        recipe.version = nextVersion(recipe_id);
        recipe.camera_settings = camera_settings;
        recipes_[recipe_id].push_back(recipe);
        return recipe;
    }

    RecipeVersion createRecipe(const std::string& product_id,
                               const std::string& product_name,
                               const std::string& recipe_id,
                               const std::vector<InspectionRule>& rules,
                               const camera::CameraSettings& camera_settings = camera::CameraSettings{}) {
        RecipeVersion recipe;
        recipe.product_id = product_id;
        recipe.product_name = product_name;
        recipe.recipe_id = recipe_id;
        recipe.version = nextVersion(recipe_id);
        recipe.camera_settings = camera_settings;
        recipe.rules = rules;
        recipes_[recipe_id].push_back(recipe);
        return recipe;
    }

    std::string nextVersion(const std::string& recipe_id) const {
        const auto it = recipes_.find(recipe_id);
        if (it == recipes_.end() || it->second.empty()) {
            return "1.0.0";
        }

        const std::string& last = it->second.back().version;
        const std::size_t dot = last.find_last_of('.');
        if (dot == std::string::npos || dot + 1 == last.size()) {
            throw std::invalid_argument("Cannot increment malformed recipe version");
        }

        unsigned int patch = 0;
        const char* first = last.data() + dot + 1;
        const char* last_char = last.data() + last.size();
        const auto parsed = std::from_chars(first, last_char, patch);
        if (parsed.ec != std::errc{} || parsed.ptr != last_char) {
            throw std::invalid_argument("Cannot increment malformed recipe version");
        }
        return last.substr(0, dot + 1) + std::to_string(patch + 1);
    }

    const std::vector<RecipeVersion>& history(const std::string& recipe_id) const {
        static const std::vector<RecipeVersion> empty;
        const auto it = recipes_.find(recipe_id);
        return it == recipes_.end() ? empty : it->second;
    }

    bool hasRecipe(const std::string& recipe_id) const {
        return recipes_.find(recipe_id) != recipes_.end();
    }

    std::optional<RecipeVersion> findByVersion(const std::string& recipe_id, const std::string& version) const {
        const auto it = recipes_.find(recipe_id);
        if (it == recipes_.end()) {
            return std::nullopt;
        }

        for (const auto& recipe : it->second) {
            if (recipe.version == version) {
                return recipe;
            }
        }
        return std::nullopt;
    }

    std::string exportRecipeJson(const std::string& recipe_id, const std::string& version = "") const {
        const auto it = recipes_.find(recipe_id);
        if (it == recipes_.end()) {
            return "{}";
        }

        for (const auto& recipe : it->second) {
            if (version.empty() || recipe.version == version) {
                return recipe.exportJson();
            }
        }
        return "{}";
    }

    std::optional<RecipeVersion> importRecipeJson(const std::string& json) {
        const RecipeVersion recipe = RecipeVersion::importJson(json);
        if (findByVersion(recipe.recipe_id, recipe.version).has_value()) {
            return std::nullopt;
        }
        recipes_[recipe.recipe_id].push_back(recipe);
        return recipe;
    }

    bool removeVersion(const std::string& recipe_id, const std::string& version) {
        const auto it = recipes_.find(recipe_id);
        if (it == recipes_.end()) {
            return false;
        }
        auto& versions = it->second;
        const auto removed = std::remove_if(versions.begin(), versions.end(),
                                            [&version](const RecipeVersion& recipe) {
                                                return recipe.version == version;
                                            });
        if (removed == versions.end()) {
            return false;
        }
        versions.erase(removed, versions.end());
        if (versions.empty()) {
            recipes_.erase(it);
        }
        return true;
    }

private:
    std::unordered_map<std::string, std::vector<RecipeVersion>> recipes_;
};

}  // namespace industrialvision::inspection

#pragma once

#include <charconv>
#include <cmath>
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

struct RecipeVersion {
    std::string product_id;
    std::string product_name;
    std::string recipe_id;
    std::string version = "1.0.0";
    camera::CameraSettings camera_settings;
    LogicalOperator rule_operator = LogicalOperator::And;
    std::vector<InspectionRule> rules;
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
            rules_json.append(rule_json);
        }

        QJsonObject parameters_json;
        for (const auto& [key, value] : parameters) {
            parameters_json.insert(QString::fromStdString(key), QString::fromStdString(value));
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
            recipe.rules.push_back(std::move(rule));
        }
        if (recipe.rule_operator == LogicalOperator::Not && recipe.rules.size() != 1) {
            throw std::invalid_argument("NOT rule logic requires exactly one rule");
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

private:
    std::unordered_map<std::string, std::vector<RecipeVersion>> recipes_;
};

}  // namespace industrialvision::inspection

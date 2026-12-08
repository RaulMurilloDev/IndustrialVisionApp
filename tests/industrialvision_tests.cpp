#include <cassert>
#include <cstdio>
#include <iostream>
#include <unordered_map>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "industrialvision/industrialvision.hpp"

int main() {
    {
        industrialvision::core::ConfigurationManager config;
        config.set("mode", "production");
        assert(config.get("mode").value() == "production");
    }

    {
        industrialvision::camera::CameraManager camera_manager;
        industrialvision::camera::CameraSettings settings;
        settings.capture_resolution = {640, 480};
        camera_manager.configure(settings);
        assert(camera_manager.settings().capture_resolution.width == 640);
        assert(camera_manager.selectCamera("mock_camera"));
        assert(camera_manager.selectedCamera() == "mock_camera");
        assert(!camera_manager.isRunning());
    }

    {
        industrialvision::vision::VisionEngine engine;
        const std::vector<uint8_t> image(1024, 0x80);
        auto result = engine.run(image, 32, 32, "color_segmentation", {{"target", "red"}});
        assert(result.passed);
        assert(!result.detections.empty());
    }

    {
        industrialvision::vision::PipelineConfig config;
        config.algorithm = "hsv_color_segmentation";
        config.hue_min = 0;
        config.hue_max = 10;
        config.saturation_min = 100;
        config.value_min = 100;
        config.min_contour_area = 50;

        industrialvision::vision::VisionPipeline pipeline;
        cv::Mat image = cv::Mat::zeros(100, 120, CV_8UC3);
        cv::rectangle(image, cv::Rect(20, 25, 30, 25), cv::Scalar(0, 0, 255), cv::FILLED);
        cv::rectangle(image, cv::Rect(80, 25, 20, 20), cv::Scalar(255, 0, 0), cv::FILLED);
        const auto result = pipeline.process(image, config);
        assert(result.passed);
        assert(result.blobs.size() == 1);
        assert(result.blobs.front().x == 20);
        assert(result.measurements.at("object_count") == 1.0);
        assert(result.measurements.at("total_area_px") > 500.0);
        assert(result.algorithm == "hsv_color_segmentation");

        cv::Mat multiple_targets = cv::Mat::zeros(100, 120, CV_8UC3);
        cv::rectangle(multiple_targets, cv::Rect(5, 5, 20, 20),
                      cv::Scalar(0, 0, 255), cv::FILLED);
        cv::rectangle(multiple_targets, cv::Rect(60, 10, 40, 35),
                      cv::Scalar(0, 0, 255), cv::FILLED);
        const auto all_targets = pipeline.process(multiple_targets, config);
        assert(all_targets.blobs.size() == 2);
        config.max_objects = 1;
        const auto capped_targets = pipeline.process(multiple_targets, config);
        assert(capped_targets.blobs.size() == 1);
        assert(capped_targets.blobs.front().area == 1326.0);
        assert(capped_targets.measurements.at("object_count") == 1.0);
        config.max_objects = 0;

        config.rois = {{70, 0, 40, 100, true}};
        const auto roi_result = pipeline.process(image, config);
        assert(!roi_result.passed);
        assert(roi_result.measurements.at("object_count") == 0.0);

        config.algorithm = "canny_edge_detection";
        config.canny_low = 20;
        config.canny_high = 80;
        const auto edges = pipeline.process(image, config);
        assert(edges.measurements.at("edge_pixels") > 0.0);

        config.algorithm = "binary_threshold";
        config.threshold = 10;
        const auto threshold = pipeline.process(image, config);
        assert(threshold.measurements.at("foreground_pixels") > 0.0);

        config.rois.clear();
        config.algorithm = "morphology_open";
        assert(pipeline.process(image, config).measurements.at("object_count") == 1.0);
        config.algorithm = "morphology_close";
        assert(pipeline.process(image, config).measurements.at("object_count") == 1.0);

        config.algorithm = "not_a_real_tool";
        assert(pipeline.process(image, config).diagnostic == "unsupported_algorithm");
    }

    {
        industrialvision::vision::PipelineConfig config;
        config.algorithm = "background_color_segmentation";
        config.min_contour_area = 20.0;
        config.morphology_kernel = 1;
        industrialvision::vision::VisionPipeline pipeline;
        cv::Mat image(100, 120, CV_8UC3, cv::Scalar(100, 100, 100));
        cv::rectangle(image, cv::Rect(15, 20, 25, 30),
                      cv::Scalar(0, 0, 255), cv::FILLED);
        cv::rectangle(image, cv::Rect(75, 35, 30, 25),
                      cv::Scalar(255, 0, 0), cv::FILLED);
        assert(pipeline.process(image, config).diagnostic == "background_sample_required");

        cv::Mat background_lab;
        cv::cvtColor(cv::Mat(1, 1, CV_8UC3, cv::Scalar(100, 100, 100)),
                     background_lab, cv::COLOR_BGR2Lab);
        const cv::Vec3b sample = background_lab.at<cv::Vec3b>(0, 0);
        config.background_sampled = true;
        config.background_lab_l = sample[0];
        config.background_lab_a = sample[1];
        config.background_lab_b = sample[2];
        config.background_tolerance = 12;
        config.box_color_red = 0;
        config.box_color_green = 0;
        config.box_color_blue = 255;
        config.box_fill_opacity = 100;
        const auto result = pipeline.process(image, config);
        assert(result.diagnostic == "ok");
        assert(result.blobs.size() == 2);
        assert(result.measurements.at("object_count") == 2.0);
        assert(result.overlay.at<cv::Vec3b>(25, 25) == cv::Vec3b(255, 0, 0));
    }

    {
        industrialvision::vision::PipelineConfig config;
        config.algorithm = "hsv_color_segmentation";
        config.min_contour_area = 10.0;
        config.object_profiles = {
            {"Part A", false, 0, 10, 100, 255, 100, 255, 10.0, 4, 4},
            {"Part B", false, 110, 130, 100, 255, 100, 255, 10.0, 4, 4}
        };
        config.named_regions = {
            {"Pocket", {5, 5, 55, 55, true}, 120, 100},
            {"HalfPocket", {30, 5, 55, 55, true}, 120, 100}
        };

        cv::Mat image = cv::Mat::zeros(100, 120, CV_8UC3);
        cv::rectangle(image, cv::Rect(10, 10, 40, 40), cv::Scalar(0, 0, 255), cv::FILLED);
        cv::rectangle(image, cv::Rect(20, 20, 12, 12), cv::Scalar(255, 0, 0), cv::FILLED);
        const industrialvision::vision::VisionPipeline pipeline;
        const auto result = pipeline.process(image, config);
        assert(result.diagnostic == "ok");
        assert(result.named_detections.size() == 2);
        assert(result.measurements.at("object|Part A|count") == 1.0);
        assert(result.measurements.at("object|Part A|inside|Pocket|count") == 1.0);
        assert(result.measurements.at("object|Part A|inside|Pocket|minimum_coverage_percent") == 100.0);
        const double half_pocket_coverage =
            result.measurements.at("object|Part A|inside|HalfPocket|minimum_coverage_percent");
        assert(half_pocket_coverage >= 49.0 && half_pocket_coverage <= 51.0);
        assert(result.measurements.at("object|Part A|corners") == 4.0);
        assert(result.measurements.at("overlap|Part A|Part B|count") == 1.0);

        industrialvision::inspection::RuleSet location_rules;
        location_rules.rules = {
            {"a_present", "object|Part A|count", ">=", 1.0, 0.0, true},
            {"a_in_pocket", "object|Part A|inside|Pocket|count", "==", 1.0, 0.0, true},
            {"a_coverage", "object|Part A|inside|HalfPocket|minimum_coverage_percent", ">=", 80.0, 0.0, true},
            {"no_collision", "overlap|Part A|Part B|count", "==", 0.0, 0.0, true}
        };
        assert(!location_rules.evaluate(result.measurements));
        location_rules.rules.back().value = 1.0;
        assert(!location_rules.evaluate(result.measurements));
        location_rules.rules[2].value = 50.0;
        assert(location_rules.evaluate(result.measurements));
        cv::Mat resized;
        cv::resize(image, resized, cv::Size(240, 200), 0.0, 0.0, cv::INTER_NEAREST);
        const auto resized_result = pipeline.process(resized, config);
        assert(resized_result.diagnostic == "ok");
        assert(resized_result.measurements.at("object|Part A|inside|Pocket|count") == 1.0);

        cv::Mat triangle_image = cv::Mat::zeros(80, 90, CV_8UC3);
        const std::vector<cv::Point> triangle{{20, 15}, {70, 15}, {45, 65}};
        cv::fillConvexPoly(triangle_image, triangle, cv::Scalar(255, 255, 255));
        industrialvision::vision::PipelineConfig shape_config;
        shape_config.algorithm = "binary_threshold";
        shape_config.threshold = 10;
        shape_config.morphology_kernel = 1;
        shape_config.object_profiles = {
            {"BrightTriangle", true, 0, 179, 0, 255, 0, 255, 20.0, 3, 3}
        };
        const auto shape_result = pipeline.process(triangle_image, shape_config);
        assert(shape_result.diagnostic == "ok");
        assert(shape_result.measurements.at("object|BrightTriangle|count") == 1.0);
        assert(shape_result.measurements.at("object|BrightTriangle|corners") == 3.0);

        industrialvision::vision::PipelineConfig quality_config;
        quality_config.algorithm = "hsv_color_segmentation";
        quality_config.object_profiles = {
            {"RedPart", false, 170, 10, 200, 255, 200, 255, 100.0, 4, 4}
        };
        cv::Mat quality_image = cv::Mat::zeros(100, 120, CV_8UC3);
        cv::rectangle(quality_image, cv::Rect(10, 10, 40, 40),
                      cv::Scalar(0, 0, 255), cv::FILLED);
        cv::circle(quality_image, cv::Point(22, 30), 4, cv::Scalar(0, 0, 0), cv::FILLED);
        cv::rectangle(quality_image, cv::Rect(37, 26, 7, 9),
                      cv::Scalar(255, 255, 255), cv::FILLED);
        auto& red_profile = quality_config.object_profiles.front();
        red_profile.max_contour_area = 2000.0;
        red_profile.min_confidence = 30.0;
        cv::Mat quality_gray;
        cv::cvtColor(quality_image, quality_gray, cv::COLOR_BGR2GRAY);
        const auto make_landmark = [&quality_gray](const std::string& name, int x, int y) {
            const cv::Mat patch = quality_gray(cv::Rect(x - 4, y - 4, 9, 9)).clone();
            industrialvision::vision::LandmarkTemplate landmark;
            landmark.name = name;
            landmark.relative_x = static_cast<double>(x - 10) / 40.0;
            landmark.relative_y = static_cast<double>(y - 10) / 40.0;
            landmark.reference_object_width = 40;
            landmark.reference_object_height = 40;
            landmark.patch_width = patch.cols;
            landmark.patch_height = patch.rows;
            landmark.grayscale_patch.assign(patch.datastart, patch.dataend);
            return landmark;
        };
        red_profile.landmarks = {
            make_landmark("left", 22, 30),
            make_landmark("right", 42, 30)
        };
        quality_config.units_per_pixel = 0.5;
        quality_config.measurement_unit = "mm";
        quality_config.calibration_reference_width = quality_image.cols;
        const auto quality_result = pipeline.process(quality_image, quality_config);
        assert(quality_result.diagnostic == "ok");
        assert(quality_result.measurements.at("object|RedPart|count") == 1.0);
        assert(quality_result.named_detections.front().blob.confidence >= 30.0f);
        assert(quality_result.named_landmarks.size() == 2);
        assert(quality_result.measurements.at("object|RedPart|landmark|left|found_count") == 1.0);
        assert(std::abs(quality_result.measurements.at(
                   "object|RedPart|distance|left|right|mm") - 10.0) < 0.1);
        cv::Mat resized_quality_image;
        cv::resize(quality_image, resized_quality_image, cv::Size(240, 200),
                   0.0, 0.0, cv::INTER_NEAREST);
        red_profile.max_contour_area = 10000.0;
        const auto resized_quality_result = pipeline.process(
            resized_quality_image, quality_config);
        assert(resized_quality_result.diagnostic == "ok");
        assert(resized_quality_result.named_landmarks.size() == 2);
        assert(std::abs(resized_quality_result.measurements.at(
                   "object|RedPart|distance|left|right|mm") - 10.0) < 0.2);
        red_profile.max_contour_area = 2000.0;
        industrialvision::inspection::RuleSet measured_distance_rule;
        measured_distance_rule.rules = {{
            "landmark_spacing", "object|RedPart|distance|left|right|mm", "==", 10.0, 0.2, true
        }};
        assert(measured_distance_rule.evaluate(quality_result.measurements));

        red_profile.min_confidence = 34.0;
        const auto low_score_result = pipeline.process(quality_image, quality_config);
        assert(low_score_result.measurements.at("object|RedPart|count") == 0.0);
        red_profile.min_confidence = 0.0;
        red_profile.max_contour_area = 100.0;
        const auto oversized_result = pipeline.process(quality_image, quality_config);
        assert(oversized_result.measurements.at("object|RedPart|count") == 0.0);
        red_profile.use_pipeline_mask = true;
        red_profile.max_contour_area = 2000.0;
        red_profile.min_confidence = 100.0;
        quality_config.algorithm = "binary_threshold";
        quality_config.threshold = 10;
        const auto shape_only_result = pipeline.process(quality_image, quality_config);
        assert(shape_only_result.measurements.at("object|RedPart|count") == 1.0);
        assert(shape_only_result.named_detections.front().blob.confidence == 100.0f);
    }

    {
        industrialvision::inspection::RecipeManager recipes;
        const auto first = recipes.createRecipe("p1", "Product One", "inspect_recipe");
        const auto second = recipes.createRecipe("p1", "Product One", "inspect_recipe");
        assert(first.version == "1.0.0");
        assert(second.version == "1.0.1");

        industrialvision::camera::CameraSettings camera_settings;
        camera_settings.camera_id = "imx477 \"HQ\"\nline";
        camera_settings.capture_resolution = {1920, 1080};
        camera_settings.processing_resolution = {1280, 720};
        camera_settings.exposure = 150;
        camera_settings.gain = 12;
        camera_settings.fps = 24;
        camera_settings.use_libcamera = false;

        industrialvision::inspection::InspectionRule pass_rule;
        pass_rule.id = "r1";
        pass_rule.metric = "largest_area_px";
        pass_rule.comparator = ">=";
        pass_rule.value = 200.0;
        pass_rule.tolerance = 5.0;
        pass_rule.required = true;
        pass_rule.expect_match = false;
        pass_rule.defect_message = "Unexpected oversized component";

        industrialvision::inspection::RecipeVersion recipe = recipes.createRecipe("p2", "Product \"Two\"", "inspect_recipe_json", {pass_rule}, camera_settings);
        recipe.rule_operator = industrialvision::inspection::LogicalOperator::Or;
        recipe.parameters.emplace("threshold", "128");
        recipe.parameters.emplace("label", "connector \"A\"");
        recipe.object_profiles = {
            {"Part A", false, 0, 12, 80, 255, 70, 255, 20.0, 4, 4},
            {"Part B", true, 0, 179, 0, 255, 0, 255, 10.0, 0, 100}
        };
        recipe.object_profiles[0].max_contour_area = 1234.0;
        recipe.object_profiles[0].min_confidence = 37.5;
        recipe.object_profiles[0].landmarks = {
            {"left", 0.25, 0.5, 20, 20, 3, 3, {0, 10, 0, 10, 255, 10, 0, 10, 0}, 0.7},
            {"right", 0.75, 0.5, 20, 20, 3, 3, {255, 0, 255, 0, 20, 0, 255, 0, 255}, 0.6}
        };
        recipe.named_regions = {{"Pocket", {20, 30, 40, 50, true}, 120, 100}};
        recipe.parameters.emplace("vision.scale.units_per_pixel", "0.5");
        recipe.parameters.emplace("vision.scale.unit", "mm");
        recipe.parameters.emplace("vision.scale.reference_width", "120");
        recipe.rules.push_back(
            {"r2", "object|Part A|inside|Pocket|count", "==", 1.0, 0.0, true});
        recipe.rules.push_back(
            {"r3", "overlap|Part A|Part B|count", "==", 0.0, 0.0, true});
        recipe.rules.push_back(
            {"r4", "object|Part A|distance|left|right|mm", ">=", 2.0, 0.1, true});
        const std::string json = recipe.exportJson();
        const auto imported = industrialvision::inspection::RecipeVersion::importJson(json);
        assert(imported.product_id == "p2");
        assert(imported.product_name == "Product \"Two\"");
        assert(imported.recipe_id == "inspect_recipe_json");
        assert(imported.rules.size() == 4);
        assert(imported.rules.front().metric == "largest_area_px");
        assert(imported.rules.front().value == 200.0);
        assert(imported.rules.front().tolerance == 5.0);
        assert(!imported.rules.front().expect_match);
        assert(imported.rules.front().defect_message == "Unexpected oversized component");
        assert(imported.rule_operator == industrialvision::inspection::LogicalOperator::And);
        assert(imported.parameters.at("threshold") == "128");
        assert(imported.parameters.at("label") == "connector \"A\"");
        assert(imported.camera_settings.camera_id == "imx477 \"HQ\"\nline");
        assert(imported.camera_settings.capture_resolution.width == 1920);
        assert(imported.camera_settings.fps == 24);
        assert(!imported.camera_settings.use_libcamera);
        assert(imported.object_profiles.size() == 2);
        assert(imported.object_profiles[0].name == "Part A");
        assert(imported.object_profiles[0].max_contour_area == 1234.0);
        assert(imported.object_profiles[0].min_confidence == 37.5);
        assert(imported.object_profiles[0].landmarks.size() == 2);
        assert(imported.object_profiles[0].landmarks[0].name == "left");
        assert(imported.object_profiles[0].landmarks[0].grayscale_patch.size() == 9);
        assert(imported.parameters.at("vision.scale.unit") == "mm");
        assert(imported.object_profiles[1].use_pipeline_mask);
        assert(imported.named_regions.size() == 1);
        assert(imported.named_regions.front().name == "Pocket");
        assert(imported.named_regions.front().reference_width == 120);
        assert(imported.named_regions.front().reference_height == 100);
        assert(recipes.exportRecipeJson("inspect_recipe_json").find("product_id") != std::string::npos);

        bool rejected_invalid_json = false;
        try {
            industrialvision::inspection::RecipeVersion::importJson("{not-json}");
        } catch (const std::invalid_argument&) {
            rejected_invalid_json = true;
        }
        assert(rejected_invalid_json);

        auto invalid_measurement = recipe;
        invalid_measurement.rules.front().metric = "unknown_height";
        bool rejected_unknown_measurement = false;
        try {
            industrialvision::inspection::RecipeVersion::importJson(invalid_measurement.exportJson());
        } catch (const std::invalid_argument&) {
            rejected_unknown_measurement = true;
        }
        assert(rejected_unknown_measurement);

        auto invalid_not_rules = recipe;
        invalid_not_rules.rule_operator = industrialvision::inspection::LogicalOperator::Not;
        invalid_not_rules.rules.clear();
        bool rejected_empty_not = false;
        try {
            industrialvision::inspection::RecipeVersion::importJson(invalid_not_rules.exportJson());
        } catch (const std::invalid_argument&) {
            rejected_empty_not = true;
        }
        assert(rejected_empty_not);

        QJsonObject legacy_json = QJsonDocument::fromJson(
            QByteArray::fromStdString(recipe.exportJson())).object();
        QJsonArray legacy_rules = legacy_json.value("rules").toArray();
        QJsonObject legacy_rule = legacy_rules.at(0).toObject();
        legacy_rule.remove("expect_match");
        legacy_rule.remove("defect_message");
        legacy_rules[0] = legacy_rule;
        legacy_json.insert("rules", legacy_rules);
        const auto legacy_imported = industrialvision::inspection::RecipeVersion::importJson(
            QJsonDocument(legacy_json).toJson(QJsonDocument::Compact).toStdString());
        assert(legacy_imported.rules.front().expect_match);
        assert(legacy_imported.rules.front().defect_message == "Inspection condition failed");
        assert(legacy_imported.rule_operator == industrialvision::inspection::LogicalOperator::And);

        legacy_json.insert("rule_operator", "NOT");
        legacy_json.insert("rules", QJsonArray{legacy_rule});
        const auto legacy_not_imported = industrialvision::inspection::RecipeVersion::importJson(
            QJsonDocument(legacy_json).toJson(QJsonDocument::Compact).toStdString());
        assert(!legacy_not_imported.rules.front().expect_match);
        assert(legacy_not_imported.rule_operator == industrialvision::inspection::LogicalOperator::And);
    }

    {
        industrialvision::inspection::RuleSet rules;
        rules.logical_operator = industrialvision::inspection::LogicalOperator::And;
        rules.rules = {
            {"r1", "height", ">=", 10.0, 1.0, true},
            {"r2", "width", ">=", 22.0, 2.0, true}
        };
        assert(rules.evaluate({{"height", 12.0}, {"width", 25.0}}));
        assert(!rules.evaluate({{"height", 12.0}, {"width", 10.0}}));
        assert(rules.evaluateEach({{"height", 12.0}, {"width", 25.0}}).size() == 2);

        rules.rules = {{"area", "largest_area_px", "==", 100.0, 5.0, true}};
        assert(rules.evaluate({{"largest_area_px", 96.0}}));
        assert(!rules.evaluate({{"largest_area_px", 90.0}}));

        rules.rules = {
            {"reject-extra", "extra_count", ">=", 1.0, 0.0, true, false,
             "Unexpected object detected"},
            {"require-part", "part_count", ">=", 1.0, 0.0, true, true,
             "Required part was not found"}
        };
        const auto rule_results = rules.evaluateEach({{"extra_count", 0.0}, {"part_count", 1.0}});
        assert(rule_results.size() == 2);
        assert(rule_results[0]);
        assert(rule_results[1]);
        assert(rules.evaluateEveryRule({{"extra_count", 0.0}, {"part_count", 1.0}}));
        assert(!rules.evaluateEveryRule({{"extra_count", 1.0}, {"part_count", 1.0}}));
        assert(!rules.evaluateEveryRule({{"extra_count", 0.0}}));
    }

    {
        const std::string database_path = "/tmp/industrialvision_test.db";
        std::remove(database_path.c_str());

        industrialvision::database::DatabaseManager database(database_path);
        assert(database.open());
        assert(database.initializeSchema());

        industrialvision::database::UserRepository users(database);
        assert(users.createUser("demo_engineer", "Demo Engineer", "Engineer", "hash_abc"));
        const auto user = users.findByUsername("demo_engineer");
        assert(user.has_value());
        assert(user->username == "demo_engineer");

        industrialvision::database::ProductRepository products(database);
        assert(products.createProduct("prod-01", "Harness Connector", "Primary inspection product"));
        const auto product = products.findByProductId("prod-01");
        assert(product.has_value());
        assert(product->name == "Harness Connector");

        industrialvision::database::RecipeRepository recipes(database);
        assert(recipes.createRecipe("recipe-01", "prod-01", "Connector Inspection", "1.0.0", "{\"tool\": \"color_segmentation\"}"));
        const auto recipe = recipes.findByRecipeId("recipe-01");
        assert(recipe.has_value());
        assert(recipe->version == "1.0.0");

        assert(recipes.createRecipe(
            "recipe-' OR 1=1 --", "prod-quoted", "Connector's Inspection", "1.0.0",
            "{\"label\":\"Connector's\"}"));
        const auto quoted_recipe = recipes.findByRecipeId("recipe-' OR 1=1 --");
        assert(quoted_recipe.has_value());
        assert(quoted_recipe->recipe_name == "Connector's Inspection");
        assert(quoted_recipe->definition_json == "{\"label\":\"Connector's\"}");
        assert(!recipes.createRecipe(
            "recipe-' OR 1=1 --", "changed-product", "Changed", "1.0.0", "{\"changed\":true}"));
        const auto unchanged_recipe = recipes.findByRecipeId("recipe-' OR 1=1 --");
        assert(unchanged_recipe.has_value());
        assert(unchanged_recipe->product_id == "prod-quoted");
        std::vector<industrialvision::database::RecipeRecord> recipe_versions;
        assert(recipes.listVersions(recipe_versions));
        assert(recipe_versions.size() == 2);

        assert(!recipes.createRecipeVersions({
            {0, "recipe-01", "prod-01", "Connector Inspection", "1.0.1", "{}"},
            {0, "recipe-' OR 1=1 --", "prod-quoted", "Duplicate", "1.0.0", "{}"}}));
        assert(recipes.findByRecipeId("recipe-01")->version == "1.0.0");
        assert(recipes.listVersions(recipe_versions));
        assert(recipe_versions.size() == 2);

        industrialvision::database::ResultRepository results(database);
        assert(results.createResult("inspection-001", "recipe-01", "prod-01", "Harness Connector", true, 0.98, "PASS", "ok"));
        const auto inspection = results.findByInspectionId("inspection-001");
        assert(inspection.has_value());
        assert(inspection->passed);
        assert(inspection->score > 0.9);
        for (int i = 2; i <= 5; ++i) {
            assert(results.createResult("inspection-00" + std::to_string(i), "recipe-01", "prod-01",
                                        "Harness Connector", i % 2 == 0, 0.9, "TEST", ""));
        }
        assert(results.count() == 5);
        assert(results.pruneOldest(2) == 2);
        assert(results.count() == 3);
        assert(!results.findByInspectionId("inspection-001").has_value());
        assert(results.findByInspectionId("inspection-003").has_value());

        assert(database.queryCount("SELECT COUNT(*) FROM users") == 1);
        assert(database.queryCount("SELECT COUNT(*) FROM products") == 1);
        assert(database.queryCount("SELECT COUNT(*) FROM recipes") == 2);
        assert(database.queryCount("SELECT COUNT(*) FROM recipe_versions") == 2);
        assert(database.queryCount("SELECT COUNT(*) FROM inspection_results") == 3);
    }

    {
        const std::string database_path = "/tmp/industrialvision_version_delete_test.db";
        std::remove(database_path.c_str());
        industrialvision::database::DatabaseManager database(database_path);
        assert(database.open());
        assert(database.initializeSchema());
        industrialvision::database::RecipeRepository recipes(database);
        assert(recipes.createRecipe("a", "p-a", "a", "1.0.0", "{\"v\":1}"));
        assert(recipes.createRecipe("a", "p-a", "a", "1.0.1", "{\"v\":2}"));
        assert(recipes.createRecipe("b", "p-b", "b", "1.0.0", "{\"v\":3}"));

        assert(recipes.deleteRecipeVersion("a", "1.0.1"));
        assert(database.queryCount("SELECT COUNT(*) FROM recipe_versions") == 2);
        const auto remaining = recipes.findByRecipeId("a");
        assert(remaining.has_value());
        assert(remaining->version == "1.0.0");
        assert(!recipes.deleteRecipeVersion("a", "9.9.9"));

        assert(recipes.deleteRecipeVersion("a", "1.0.0"));
        assert(!recipes.findByRecipeId("a").has_value());
        assert(recipes.findByRecipeId("b").has_value());
        assert(database.queryCount("SELECT COUNT(*) FROM recipe_versions") == 1);
    }

    {
        industrialvision::inspection::RecipeVersion presence_recipe;
        presence_recipe.product_id = "prod-presence";
        presence_recipe.product_name = "Presence Assembly";
        presence_recipe.recipe_id = "presence-recipe";
        presence_recipe.version = "1.0.0";
        industrialvision::inspection::PresenceRule rule;
        rule.id = "presence-a";
        rule.display_name = "CPA presence";
        rule.object_id = "2f9b811d-37b7-4333-b152-12878e49eb38";
        rule.object_name = "door";
        rule.x = 300;
        rule.y = 200;
        rule.width = 100;
        rule.height = 80;
        rule.threshold = 0.80;
        rule.tolerance_x = 20;
        rule.tolerance_y = 20;
        rule.enabled = true;
        presence_recipe.presence_rules.push_back(rule);
        const std::string presence_json = presence_recipe.exportJson();
        const auto restored = industrialvision::inspection::RecipeManager().importRecipeJson(presence_json);
        assert(restored.has_value());
        assert(restored->presence_rules.size() == 1);
        assert(restored->presence_rules[0].id == "presence-a");
        assert(restored->presence_rules[0].x == 300);
        assert(restored->presence_rules[0].y == 200);
        assert(restored->presence_rules[0].width == 100);
        assert(restored->presence_rules[0].height == 80);
        assert(restored->presence_rules[0].threshold == 0.80);
        assert(restored->presence_rules[0].tolerance_x == 20);
        assert(restored->presence_rules[0].tolerance_y == 20);
    }

    {
        industrialvision::production::ResultManager result_manager;
        const auto result = result_manager.createResult("inspection-002", "recipe-02", "prod-02", "Harness Clip", true, 0.94, {"Dimension within tolerance"});
        assert(result.inspection_id == "inspection-002");
        assert(result.status == "PASS");
        assert(result_manager.hasResult("inspection-002"));
        assert(result_manager.all().size() == 1);
    }

    std::cout << "industrialvision_tests: OK\n";
    return 0;
}

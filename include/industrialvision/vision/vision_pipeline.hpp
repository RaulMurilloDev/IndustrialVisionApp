#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

namespace industrialvision::vision {

struct ROI {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool enabled = true;

    bool contains(int px, int py) const {
        return enabled && width > 0 && height > 0 &&
               px >= x && py >= y && px < x + width && py < y + height;
    }
};

struct NamedRegion {
    std::string name;
    ROI bounds;
    int reference_width = 0;
    int reference_height = 0;

    ROI boundsForImage(int width, int height) const {
        if (reference_width <= 0 || reference_height <= 0) {
            return bounds;
        }
        ROI scaled = bounds;
        const double scale_x = static_cast<double>(width) / reference_width;
        const double scale_y = static_cast<double>(height) / reference_height;
        scaled.x = static_cast<int>(std::lround(bounds.x * scale_x));
        scaled.y = static_cast<int>(std::lround(bounds.y * scale_y));
        const int right = static_cast<int>(std::lround(
            (static_cast<double>(bounds.x) + bounds.width) * scale_x));
        const int bottom = static_cast<int>(std::lround(
            (static_cast<double>(bounds.y) + bounds.height) * scale_y));
        scaled.width = std::max(1, right - scaled.x);
        scaled.height = std::max(1, bottom - scaled.y);
        return scaled;
    }
};

struct LandmarkTemplate {
    std::string name;
    double relative_x = 0.5;
    double relative_y = 0.5;
    int reference_object_width = 0;
    int reference_object_height = 0;
    int patch_width = 0;
    int patch_height = 0;
    std::vector<std::uint8_t> grayscale_patch;
    double minimum_match_score = 0.65;
};

struct ObjectProfile {
    std::string name;
    bool use_pipeline_mask = false;
    int hue_min = 0;
    int hue_max = 179;
    int saturation_min = 32;
    int saturation_max = 255;
    int value_min = 64;
    int value_max = 255;
    double min_contour_area = 10.0;
    int min_corner_count = 0;
    int max_corner_count = 100;
    double min_aspect_ratio = 0.0;
    double max_aspect_ratio = 100.0;
    double min_circularity = 0.0;
    double max_circularity = 1.0;
    double max_contour_area = 100000000.0;
    double min_confidence = 0.0;
    std::vector<LandmarkTemplate> landmarks;
};

struct PipelineConfig {
    std::string algorithm = "hsv_color_segmentation";
    int threshold = 128;
    int hue_min = 0;
    int hue_max = 179;
    int saturation_min = 32;
    int saturation_max = 255;
    int value_min = 64;
    int value_max = 255;
    int canny_low = 60;
    int canny_high = 160;
    int morphology_kernel = 3;
    double min_contour_area = 10.0;
    int max_objects = 0;
    bool background_sampled = false;
    double background_lab_l = 0.0;
    double background_lab_a = 0.0;
    double background_lab_b = 0.0;
    int background_tolerance = 24;
    int box_color_red = 60;
    int box_color_green = 220;
    int box_color_blue = 120;
    int box_fill_opacity = 0;
    double units_per_pixel = 0.0;
    std::string measurement_unit;
    int calibration_reference_width = 0;
    bool invert = false;
    std::vector<ROI> rois;
    std::vector<ObjectProfile> object_profiles;
    std::vector<NamedRegion> named_regions;
};

struct Blob {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    double area = 0.0;
    float confidence = 0.0f;
    int corner_count = 0;
    double aspect_ratio = 0.0;
    double circularity = 0.0;
};

struct NamedDetection {
    std::string profile_name;
    Blob blob;
};

struct NamedLandmarkDetection {
    std::string profile_name;
    std::string landmark_name;
    std::size_t object_index = 0;
    cv::Point2f position;
    double match_score = 0.0;
};

struct VisionPipelineResult {
    std::string algorithm;
    cv::Mat mask;
    cv::Mat overlay;
    std::vector<Blob> blobs;
    std::vector<NamedDetection> named_detections;
    std::vector<NamedLandmarkDetection> named_landmarks;
    std::unordered_map<std::string, double> measurements;
    bool passed = false;
    double processing_time_ms = 0.0;
    std::string diagnostic;
};

class VisionPipeline {
public:
    VisionPipelineResult process(const cv::Mat& image,
                                 const PipelineConfig& config,
                                 const std::vector<ROI>& rois = {}) const {
        VisionPipelineResult result;
        result.algorithm = config.algorithm;
        if (image.empty()) {
            result.diagnostic = "empty_image";
            return result;
        }
        if (image.depth() != CV_8U || (image.channels() != 1 && image.channels() != 3 && image.channels() != 4)) {
            result.diagnostic = "unsupported_image_format";
            return result;
        }
        for (const auto& region : config.named_regions) {
            if (region.bounds.x < 0 || region.bounds.y < 0 ||
                region.bounds.width <= 0 || region.bounds.height <= 0 ||
                region.reference_width < 0 || region.reference_height < 0 ||
                ((region.reference_width == 0) != (region.reference_height == 0)) ||
                (region.reference_width > 0 &&
                 (region.bounds.width > region.reference_width ||
                  region.bounds.height > region.reference_height ||
                  region.bounds.x > region.reference_width - region.bounds.width ||
                  region.bounds.y > region.reference_height - region.bounds.height))) {
                result.diagnostic = "invalid_named_region";
                return result;
            }
            const ROI bounds = region.boundsForImage(image.cols, image.rows);
            if (bounds.x < 0 || bounds.y < 0 || bounds.width <= 0 || bounds.height <= 0 ||
                bounds.width > image.cols || bounds.height > image.rows ||
                bounds.x > image.cols - bounds.width || bounds.y > image.rows - bounds.height) {
                result.diagnostic = "named_region_out_of_bounds";
                return result;
            }
        }
        if (config.morphology_kernel <= 0 ||
            (config.morphology_kernel % 2) == 0 ||
            config.canny_low < 0 || config.canny_high <= config.canny_low ||
            !std::isfinite(config.min_contour_area) || config.min_contour_area < 0.0 ||
            config.max_objects < 0 || config.box_color_red < 0 || config.box_color_red > 255 ||
            config.box_color_green < 0 || config.box_color_green > 255 ||
            config.box_color_blue < 0 || config.box_color_blue > 255 ||
            config.box_fill_opacity < 0 || config.box_fill_opacity > 100) {
            result.diagnostic = "invalid_pipeline_parameters";
            return result;
        }
        if (config.algorithm == "background_color_segmentation" &&
            (!config.background_sampled ||
             !std::isfinite(config.background_lab_l) ||
             !std::isfinite(config.background_lab_a) ||
             !std::isfinite(config.background_lab_b) ||
             config.background_lab_l < 0.0 || config.background_lab_l > 255.0 ||
             config.background_lab_a < 0.0 || config.background_lab_a > 255.0 ||
             config.background_lab_b < 0.0 || config.background_lab_b > 255.0 ||
             config.background_tolerance < 1 || config.background_tolerance > 128)) {
            result.diagnostic = config.background_sampled
                                    ? "invalid_background_sample"
                                    : "background_sample_required";
            return result;
        }
        if (!std::isfinite(config.units_per_pixel) || config.units_per_pixel < 0.0 ||
            (config.units_per_pixel > 0.0 &&
             (config.measurement_unit.empty() || config.calibration_reference_width <= 0))) {
            result.diagnostic = "invalid_measurement_calibration";
            return result;
        }

        const auto started = std::chrono::steady_clock::now();
        cv::Mat gray;
        cv::Mat bgr;
        if (image.channels() == 1) {
            gray = image;
            cv::cvtColor(image, bgr, cv::COLOR_GRAY2BGR);
        } else {
            if (image.channels() == 3) {
                bgr = image;
            } else {
                cv::cvtColor(image, bgr, cv::COLOR_BGRA2BGR);
            }
            cv::cvtColor(bgr, gray, cv::COLOR_BGR2GRAY);
        }

        if (config.algorithm == "hsv_color_segmentation") {
            makeHsvMask(bgr, config, result.mask);
        } else if (config.algorithm == "background_color_segmentation") {
            cv::Mat lab;
            cv::cvtColor(bgr, lab, cv::COLOR_BGR2Lab);
            const cv::Mat sampled_background(
                lab.size(), CV_8UC3,
                cv::Scalar(std::lround(config.background_lab_l),
                           std::lround(config.background_lab_a),
                           std::lround(config.background_lab_b)));
            cv::Mat difference;
            cv::absdiff(lab, sampled_background, difference);
            cv::inRange(difference, cv::Scalar(0, 0, 0),
                        cv::Scalar(config.background_tolerance,
                                   config.background_tolerance,
                                   config.background_tolerance), result.mask);
            cv::bitwise_not(result.mask, result.mask);
        } else if (config.algorithm == "binary_threshold") {
            cv::threshold(gray, result.mask, config.threshold, 255, cv::THRESH_BINARY);
        } else if (config.algorithm == "canny_edge_detection") {
            cv::Canny(gray, result.mask, config.canny_low, config.canny_high);
        } else if (config.algorithm == "morphology_open" ||
                   config.algorithm == "morphology_close") {
            makeHsvMask(bgr, config, result.mask);
            const cv::Mat kernel = cv::getStructuringElement(
                cv::MORPH_RECT,
                cv::Size(config.morphology_kernel, config.morphology_kernel));
            const int operation = config.algorithm == "morphology_open" ? cv::MORPH_OPEN : cv::MORPH_CLOSE;
            cv::morphologyEx(result.mask, result.mask, operation, kernel);
        } else if (config.algorithm == "contour_detection") {
            makeHsvMask(bgr, config, result.mask);
        } else {
            result.diagnostic = "unsupported_algorithm";
            return result;
        }

        if (config.invert) {
            cv::bitwise_not(result.mask, result.mask);
        }
        applyRoiMask(result.mask, rois.empty() ? config.rois : rois);

        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(result.mask.clone(), contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
        std::sort(contours.begin(), contours.end(),
                  [](const auto& first, const auto& second) {
                      return cv::contourArea(first) > cv::contourArea(second);
                  });
        result.overlay = bgr.clone();
        const auto& active_rois = rois.empty() ? config.rois : rois;
        for (const auto& roi : active_rois) {
            if (!roi.enabled || roi.width <= 0 || roi.height <= 0) {
                continue;
            }
            const cv::Rect clipped = cv::Rect(roi.x, roi.y, roi.width, roi.height) &
                                     cv::Rect(0, 0, image.cols, image.rows);
            if (!clipped.empty()) {
                cv::rectangle(result.overlay, clipped, cv::Scalar(220, 180, 40), 2);
            }
        }
        for (const auto& region : config.named_regions) {
            const ROI bounds = region.boundsForImage(image.cols, image.rows);
            if (!bounds.enabled || bounds.width <= 0 || bounds.height <= 0) {
                continue;
            }
            const cv::Rect clipped = cv::Rect(bounds.x, bounds.y, bounds.width, bounds.height) &
                                     cv::Rect(0, 0, image.cols, image.rows);
            if (!clipped.empty()) {
                cv::rectangle(result.overlay, clipped, cv::Scalar(255, 180, 40), 2);
                cv::putText(result.overlay, region.name,
                            cv::Point(clipped.x, std::max(14, clipped.y - 5)),
                            cv::FONT_HERSHEY_SIMPLEX, 0.55, cv::Scalar(255, 180, 40), 2);
            }
        }
        double total_area = 0.0;
        double largest_area = 0.0;
        double mean_corner_count = 0.0;
        double mean_aspect_ratio = 0.0;
        double mean_circularity = 0.0;
        double mean_center_x = 0.0;
        double mean_center_y = 0.0;
        int edge_pixels = 0;
        if (config.algorithm == "canny_edge_detection") {
            edge_pixels = cv::countNonZero(result.mask);
        }

        const cv::Scalar box_color(config.box_color_blue, config.box_color_green,
                                   config.box_color_red);
        for (const auto& contour : contours) {
            const double area = cv::contourArea(contour);
            if (area < config.min_contour_area) {
                continue;
            }
            if (config.max_objects > 0 &&
                result.blobs.size() >= static_cast<std::size_t>(config.max_objects)) {
                break;
            }
            const cv::Rect bounds = cv::boundingRect(contour);
            result.blobs.push_back(describeBlob(contour, area, bounds));
            total_area += area;
            largest_area = std::max(largest_area, area);
            mean_corner_count += result.blobs.back().corner_count;
            mean_aspect_ratio += result.blobs.back().aspect_ratio;
            mean_circularity += result.blobs.back().circularity;
            mean_center_x += bounds.x + bounds.width / 2.0;
            mean_center_y += bounds.y + bounds.height / 2.0;
            drawConfiguredBox(result.overlay, bounds, box_color, config.box_fill_opacity);
            cv::putText(result.overlay, std::to_string(result.blobs.size()),
                        cv::Point(bounds.x, std::max(14, bounds.y - 5)),
                        cv::FONT_HERSHEY_SIMPLEX, 0.5, box_color, 1);
        }

        const double count = static_cast<double>(result.blobs.size());
        result.measurements = {
            {"object_count", count},
            {"total_area_px", total_area},
            {"largest_area_px", largest_area},
            {"mean_area_px", count > 0.0 ? total_area / count : 0.0},
            {"foreground_pixels", static_cast<double>(cv::countNonZero(result.mask))},
            {"edge_pixels", static_cast<double>(edge_pixels)},
            {"image_width_px", static_cast<double>(image.cols)},
            {"image_height_px", static_cast<double>(image.rows)},
            {"mean_corner_count", count > 0.0 ? mean_corner_count / count : 0.0},
            {"mean_aspect_ratio", count > 0.0 ? mean_aspect_ratio / count : 0.0},
            {"mean_circularity", count > 0.0 ? mean_circularity / count : 0.0},
            {"mean_center_x_px", count > 0.0 ? mean_center_x / count : 0.0},
            {"mean_center_y_px", count > 0.0 ? mean_center_y / count : 0.0}
        };
        cv::Mat profile_hsv;
        if (std::any_of(config.object_profiles.begin(), config.object_profiles.end(),
                        [](const ObjectProfile& profile) { return !profile.use_pipeline_mask; })) {
            cv::cvtColor(bgr, profile_hsv, cv::COLOR_BGR2HSV);
        }
        for (const auto& profile : config.object_profiles) {
            if (profile.name.empty() ||
                profile.hue_min < 0 || profile.hue_min > 179 ||
                profile.hue_max < 0 || profile.hue_max > 179 ||
                profile.saturation_min < 0 || profile.saturation_max < profile.saturation_min ||
                profile.saturation_max > 255 || profile.value_min < 0 ||
                profile.value_max < profile.value_min || profile.value_max > 255 ||
                !std::isfinite(profile.min_contour_area) || profile.min_contour_area < 0.0 ||
                !std::isfinite(profile.max_contour_area) ||
                profile.max_contour_area < profile.min_contour_area ||
                profile.min_corner_count < 0 || profile.max_corner_count < profile.min_corner_count ||
                !std::isfinite(profile.min_aspect_ratio) ||
                !std::isfinite(profile.max_aspect_ratio) ||
                profile.min_aspect_ratio < 0.0 || profile.max_aspect_ratio < profile.min_aspect_ratio ||
                !std::isfinite(profile.min_circularity) ||
                !std::isfinite(profile.max_circularity) ||
                profile.min_circularity < 0.0 || profile.max_circularity < profile.min_circularity ||
                profile.max_circularity > 1.0 ||
                !std::isfinite(profile.min_confidence) || profile.min_confidence < 0.0 ||
                profile.min_confidence > 100.0) {
                result.diagnostic = "invalid_object_profile";
                return result;
            }
            std::unordered_map<std::string, bool> landmark_names;
            if (profile.landmarks.size() > 32) {
                result.diagnostic = "too_many_landmarks";
                return result;
            }
            for (const auto& landmark : profile.landmarks) {
                if (landmark.name.empty() || landmark.name.find('|') != std::string::npos ||
                    !landmark_names.emplace(landmark.name, true).second ||
                    !std::isfinite(landmark.relative_x) || !std::isfinite(landmark.relative_y) ||
                    landmark.relative_x < 0.0 || landmark.relative_x > 1.0 ||
                    landmark.relative_y < 0.0 || landmark.relative_y > 1.0 ||
                    landmark.reference_object_width <= 0 || landmark.reference_object_height <= 0 ||
                    landmark.patch_width < 3 || landmark.patch_width > 128 ||
                    landmark.patch_height < 3 || landmark.patch_height > 128 ||
                    landmark.grayscale_patch.size() !=
                        static_cast<std::size_t>(landmark.patch_width) * landmark.patch_height ||
                    !std::isfinite(landmark.minimum_match_score) ||
                    landmark.minimum_match_score < -1.0 || landmark.minimum_match_score > 1.0) {
                    result.diagnostic = "invalid_landmark_template";
                    return result;
                }
            }
            cv::Mat profile_mask;
            if (profile.use_pipeline_mask) {
                profile_mask = result.mask.clone();
            } else {
                makeHsvMask(profile_hsv, profile, profile_mask);
            }
            const cv::Mat kernel = cv::getStructuringElement(
                cv::MORPH_RECT, cv::Size(config.morphology_kernel, config.morphology_kernel));
            cv::morphologyEx(profile_mask, profile_mask, cv::MORPH_OPEN, kernel);
            std::vector<std::vector<cv::Point>> profile_contours;
            cv::findContours(profile_mask.clone(), profile_contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
            std::sort(profile_contours.begin(), profile_contours.end(),
                      [](const auto& first, const auto& second) {
                          return cv::contourArea(first) > cv::contourArea(second);
                      });
            int profile_count = 0;
            double profile_total_area = 0.0;
            double profile_largest_area = 0.0;
            std::unordered_map<std::string, double> minimum_region_coverage;
            for (const auto& region : config.named_regions) {
                minimum_region_coverage.emplace(region.name, 100.0);
            }
            for (const auto& contour : profile_contours) {
                const double area = cv::contourArea(contour);
                if (area < profile.min_contour_area || area > profile.max_contour_area) {
                    continue;
                }
                if (config.max_objects > 0 &&
                    profile_count >= config.max_objects) {
                    break;
                }
                const cv::Rect bounds = cv::boundingRect(contour);
                Blob blob = describeBlob(contour, area, bounds);
                if (blob.corner_count < profile.min_corner_count ||
                    blob.corner_count > profile.max_corner_count ||
                    blob.aspect_ratio < profile.min_aspect_ratio ||
                    blob.aspect_ratio > profile.max_aspect_ratio ||
                    blob.circularity < profile.min_circularity ||
                    blob.circularity > profile.max_circularity) {
                    continue;
                }
                blob.confidence = profile.use_pipeline_mask
                                      ? 100.0f
                                      : colorMatchConfidence(profile_hsv, profile_mask, bounds, profile);
                if (blob.confidence < profile.min_confidence) {
                    continue;
                }
                if (!config.named_regions.empty()) {
                    cv::Mat object_mask = cv::Mat::zeros(bounds.size(), CV_8UC1);
                    const std::vector<std::vector<cv::Point>> object_contour{contour};
                    cv::drawContours(object_mask, object_contour, 0, cv::Scalar(255), cv::FILLED,
                                     cv::LINE_8, cv::noArray(), 0,
                                     cv::Point(-bounds.x, -bounds.y));
                    const int object_pixels = cv::countNonZero(object_mask);
                    for (const auto& region : config.named_regions) {
                        const ROI scaled_region = region.boundsForImage(image.cols, image.rows);
                        const cv::Rect region_box(scaled_region.x, scaled_region.y,
                                                  scaled_region.width, scaled_region.height);
                        const cv::Rect intersection = bounds & region_box;
                        double coverage_percent = 0.0;
                        if (!intersection.empty() && object_pixels > 0) {
                            const cv::Rect local_intersection(
                                intersection.x - bounds.x, intersection.y - bounds.y,
                                intersection.width, intersection.height);
                            coverage_percent =
                                100.0 * cv::countNonZero(object_mask(local_intersection)) / object_pixels;
                        }
                        minimum_region_coverage[region.name] =
                            std::min(minimum_region_coverage[region.name], coverage_percent);
                    }
                }
                result.named_detections.push_back({profile.name, blob});
                const std::size_t object_index = static_cast<std::size_t>(profile_count);
                for (const auto& landmark : profile.landmarks) {
                    const auto match = locateLandmark(gray, bounds, landmark);
                    if (!match.has_value() || match->second < landmark.minimum_match_score) {
                        continue;
                    }
                    result.named_landmarks.push_back(
                        {profile.name, landmark.name, object_index, match->first, match->second});
                    cv::drawMarker(result.overlay, match->first, cv::Scalar(0, 255, 255),
                                   cv::MARKER_CROSS, 13, 2);
                    cv::putText(result.overlay, landmark.name,
                                cv::Point(static_cast<int>(match->first.x) + 6,
                                          static_cast<int>(match->first.y) - 6),
                                cv::FONT_HERSHEY_SIMPLEX, 0.45, cv::Scalar(0, 255, 255), 1);
                }
                ++profile_count;
                profile_total_area += area;
                profile_largest_area = std::max(profile_largest_area, area);
                drawConfiguredBox(result.overlay, bounds, box_color, config.box_fill_opacity);
                const std::string label = profile.use_pipeline_mask
                                              ? profile.name
                                              : profile.name + " [score " +
                                                    std::to_string(static_cast<int>(
                                                        std::lround(blob.confidence))) + "]";
                cv::putText(result.overlay, label,
                            cv::Point(bounds.x, std::min(image.rows - 4, bounds.y + bounds.height + 16)),
                            cv::FONT_HERSHEY_SIMPLEX, 0.55, box_color, 2);
            }
            const std::string prefix = "object|" + profile.name + "|";
            result.measurements[prefix + "count"] = profile_count;
            result.measurements[prefix + "total_area_px"] = profile_total_area;
            result.measurements[prefix + "largest_area_px"] = profile_largest_area;
            double mean_x = 0.0;
            double mean_y = 0.0;
            double mean_corners = 0.0;
            double mean_aspect_ratio = 0.0;
            double mean_circularity = 0.0;
            for (const auto& detection : result.named_detections) {
                if (detection.profile_name == profile.name) {
                    mean_x += detection.blob.x + detection.blob.width / 2.0;
                    mean_y += detection.blob.y + detection.blob.height / 2.0;
                    mean_corners += detection.blob.corner_count;
                    mean_aspect_ratio += detection.blob.aspect_ratio;
                    mean_circularity += detection.blob.circularity;
                }
            }
            result.measurements[prefix + "center_x_px"] = profile_count > 0 ? mean_x / profile_count : 0.0;
            result.measurements[prefix + "center_y_px"] = profile_count > 0 ? mean_y / profile_count : 0.0;
            result.measurements[prefix + "corners"] = profile_count > 0 ? mean_corners / profile_count : 0.0;
            result.measurements[prefix + "aspect_ratio"] = profile_count > 0 ? mean_aspect_ratio / profile_count : 0.0;
            result.measurements[prefix + "circularity"] = profile_count > 0 ? mean_circularity / profile_count : 0.0;
            for (const auto& landmark : profile.landmarks) {
                double mean_x = 0.0;
                double mean_y = 0.0;
                int found = 0;
                for (const auto& detection : result.named_landmarks) {
                    if (detection.profile_name == profile.name &&
                        detection.landmark_name == landmark.name) {
                        mean_x += detection.position.x;
                        mean_y += detection.position.y;
                        ++found;
                    }
                }
                const std::string landmark_prefix = prefix + "landmark|" + landmark.name + "|";
                result.measurements[landmark_prefix + "found_count"] = found;
                if (found > 0) {
                    result.measurements[landmark_prefix + "mean_x_px"] = mean_x / found;
                    result.measurements[landmark_prefix + "mean_y_px"] = mean_y / found;
                }
            }
            for (std::size_t a = 0; a < profile.landmarks.size(); ++a) {
                for (std::size_t b = a + 1; b < profile.landmarks.size(); ++b) {
                    const auto& first = profile.landmarks[a];
                    const auto& second = profile.landmarks[b];
                    double total_distance_px = 0.0;
                    int pair_count = 0;
                    for (const auto& first_detection : result.named_landmarks) {
                        if (first_detection.profile_name != profile.name ||
                            first_detection.landmark_name != first.name) {
                            continue;
                        }
                        const auto second_detection = std::find_if(
                            result.named_landmarks.begin(), result.named_landmarks.end(),
                            [&](const NamedLandmarkDetection& detection) {
                                return detection.profile_name == profile.name &&
                                       detection.landmark_name == second.name &&
                                       detection.object_index == first_detection.object_index;
                            });
                        if (second_detection != result.named_landmarks.end()) {
                            total_distance_px += cv::norm(first_detection.position -
                                                          second_detection->position);
                            ++pair_count;
                        }
                    }
                    const std::string distance_prefix = prefix + "distance|" + first.name + "|" +
                                                        second.name + "|";
                    result.measurements[distance_prefix + "found_count"] = pair_count;
                    if (pair_count > 0) {
                        const double mean_distance = total_distance_px / pair_count;
                        result.measurements[distance_prefix + "px"] = mean_distance;
                        if (config.units_per_pixel > 0.0) {
                            result.measurements[distance_prefix + config.measurement_unit] =
                                mean_distance * config.units_per_pixel *
                                config.calibration_reference_width / image.cols;
                        }
                    }
                }
            }

            for (const auto& region : config.named_regions) {
                const ROI region_bounds = region.boundsForImage(image.cols, image.rows);
                int inside_count = 0;
                for (const auto& detection : result.named_detections) {
                    if (detection.profile_name != profile.name) {
                        continue;
                    }
                    const cv::Rect object_box(detection.blob.x, detection.blob.y,
                                              detection.blob.width, detection.blob.height);
                    const cv::Rect region_box(region_bounds.x, region_bounds.y,
                                              region_bounds.width, region_bounds.height);
                    if ((region_box & object_box) == object_box) {
                        ++inside_count;
                    }
                }
                result.measurements[prefix + "inside|" + region.name + "|count"] = inside_count;
                const double minimum_coverage = profile_count > 0
                                                    ? minimum_region_coverage.at(region.name)
                                                    : 0.0;
                result.measurements[prefix + "inside|" + region.name +
                                    "|minimum_coverage_percent"] = minimum_coverage;
            }
        }
        for (std::size_t first = 0; first < config.object_profiles.size(); ++first) {
            for (std::size_t second = first + 1; second < config.object_profiles.size(); ++second) {
                const auto& a = config.object_profiles[first];
                const auto& b = config.object_profiles[second];
                int overlap_count = 0;
                for (const auto& detection_a : result.named_detections) {
                    if (detection_a.profile_name != a.name) {
                        continue;
                    }
                    const cv::Rect box_a(detection_a.blob.x, detection_a.blob.y,
                                         detection_a.blob.width, detection_a.blob.height);
                    for (const auto& detection_b : result.named_detections) {
                        if (detection_b.profile_name != b.name) {
                            continue;
                        }
                        const cv::Rect box_b(detection_b.blob.x, detection_b.blob.y,
                                             detection_b.blob.width, detection_b.blob.height);
                        if (!(box_a & box_b).empty()) {
                            ++overlap_count;
                        }
                    }
                }
                result.measurements["overlap|" + a.name + "|" + b.name + "|count"] = overlap_count;
            }
        }
        result.passed = !result.blobs.empty();
        result.diagnostic = "ok";
        result.processing_time_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        return result;
    }

private:
    static void drawConfiguredBox(cv::Mat& image, const cv::Rect& bounds,
                                  const cv::Scalar& color, int fill_opacity) {
        if (fill_opacity > 0) {
            cv::Mat region = image(bounds);
            cv::Mat tint(region.size(), region.type(), color);
            cv::addWeighted(tint, fill_opacity / 100.0,
                            region, 1.0 - fill_opacity / 100.0, 0.0, region);
        }
        cv::rectangle(image, bounds, color, 2);
    }

    static std::optional<std::pair<cv::Point2f, double>> locateLandmark(
        const cv::Mat& gray, const cv::Rect& object_bounds, const LandmarkTemplate& landmark) {
        const double scale_x = static_cast<double>(object_bounds.width) /
                               landmark.reference_object_width;
        const double scale_y = static_cast<double>(object_bounds.height) /
                               landmark.reference_object_height;
        const int template_width = std::max(3, static_cast<int>(std::lround(landmark.patch_width * scale_x)));
        const int template_height = std::max(3, static_cast<int>(std::lround(landmark.patch_height * scale_y)));
        if (template_width >= object_bounds.width || template_height >= object_bounds.height) {
            return std::nullopt;
        }

        cv::Mat patch(landmark.patch_height, landmark.patch_width, CV_8UC1);
        std::copy(landmark.grayscale_patch.begin(), landmark.grayscale_patch.end(),
                  patch.ptr<std::uint8_t>());
        cv::Mat scaled_patch;
        cv::resize(patch, scaled_patch, cv::Size(template_width, template_height),
                   0.0, 0.0, cv::INTER_LINEAR);
        const int expected_x = object_bounds.x +
            static_cast<int>(std::lround(landmark.relative_x * object_bounds.width));
        const int expected_y = object_bounds.y +
            static_cast<int>(std::lround(landmark.relative_y * object_bounds.height));
        const int search_radius_x = std::max(4, object_bounds.width / 5);
        const int search_radius_y = std::max(4, object_bounds.height / 5);
        const cv::Rect image_bounds(0, 0, gray.cols, gray.rows);
        const cv::Rect search_bounds(expected_x - search_radius_x - template_width / 2,
                                     expected_y - search_radius_y - template_height / 2,
                                     search_radius_x * 2 + template_width,
                                     search_radius_y * 2 + template_height);
        const cv::Rect clipped_search = search_bounds & object_bounds & image_bounds;
        if (clipped_search.width < template_width || clipped_search.height < template_height) {
            return std::nullopt;
        }
        cv::Mat scores;
        cv::matchTemplate(gray(clipped_search), scaled_patch, scores, cv::TM_CCOEFF_NORMED);
        double maximum_score = -1.0;
        cv::Point maximum_location;
        cv::minMaxLoc(scores, nullptr, &maximum_score, nullptr, &maximum_location);
        if (!std::isfinite(maximum_score)) {
            return std::nullopt;
        }
        return std::make_pair(
            cv::Point2f(static_cast<float>(clipped_search.x + maximum_location.x +
                                           template_width / 2.0),
                        static_cast<float>(clipped_search.y + maximum_location.y +
                                           template_height / 2.0)),
            maximum_score);
    }

    static double rangeConfidence(double value, int minimum, int maximum) {
        if (minimum == maximum) {
            return std::abs(value - minimum) < 0.5 ? 100.0 : 0.0;
        }
        const double midpoint = (minimum + maximum) / 2.0;
        const double half_range = (maximum - minimum) / 2.0;
        return std::clamp(1.0 - std::abs(value - midpoint) / half_range, 0.0, 1.0) * 100.0;
    }

    static double hueRangeConfidence(double hue, int minimum, int maximum) {
        const int span = (maximum - minimum + 180) % 180;
        if (span == 0) {
            return std::abs(hue - minimum) < 0.5 ? 100.0 : 0.0;
        }
        const double offset = std::fmod(hue - minimum + 180.0, 180.0);
        const double midpoint = span / 2.0;
        const double distance = std::abs(offset - midpoint);
        return std::clamp(1.0 - distance / midpoint, 0.0, 1.0) * 100.0;
    }

    static float colorMatchConfidence(const cv::Mat& hsv,
                                      const cv::Mat& color_mask,
                                      const cv::Rect& bounds,
                                      const ObjectProfile& profile) {
        const cv::Scalar mean = cv::mean(hsv(bounds), color_mask(bounds));
        const double hue_score = hueRangeConfidence(mean[0], profile.hue_min, profile.hue_max);
        const double saturation_score = rangeConfidence(
            mean[1], profile.saturation_min, profile.saturation_max);
        const double value_score = rangeConfidence(mean[2], profile.value_min, profile.value_max);
        return static_cast<float>((hue_score + saturation_score + value_score) / 3.0);
    }

    static Blob describeBlob(const std::vector<cv::Point>& contour, double area, const cv::Rect& bounds) {
        std::vector<cv::Point> approximation;
        cv::approxPolyDP(contour, approximation, 0.02 * cv::arcLength(contour, true), true);
        const double perimeter = cv::arcLength(contour, true);
        const double circularity = perimeter > 0.0
            ? 4.0 * CV_PI * area / (perimeter * perimeter) : 0.0;
        const double aspect_ratio = bounds.height > 0
            ? static_cast<double>(bounds.width) / bounds.height : 0.0;
        return {bounds.x, bounds.y, bounds.width, bounds.height, area, 100.0f,
                static_cast<int>(approximation.size()), aspect_ratio, circularity};
    }

    static void makeHsvMask(const cv::Mat& bgr, const PipelineConfig& config, cv::Mat& mask) {
        cv::Mat hsv;
        cv::cvtColor(bgr, hsv, cv::COLOR_BGR2HSV);
        makeHsvRangeMask(hsv, config.hue_min, config.hue_max,
                         config.saturation_min, config.saturation_max,
                         config.value_min, config.value_max, mask);
    }

    static void makeHsvMask(const cv::Mat& hsv, const ObjectProfile& profile, cv::Mat& mask) {
        makeHsvRangeMask(hsv, profile.hue_min, profile.hue_max,
                         profile.saturation_min, profile.saturation_max,
                         profile.value_min, profile.value_max, mask);
    }

    static void makeHsvRangeMask(const cv::Mat& hsv, int requested_hue_min, int requested_hue_max,
                                 int saturation_min, int saturation_max,
                                 int value_min, int value_max, cv::Mat& mask) {
        const int hue_min = std::clamp(requested_hue_min, 0, 179);
        const int hue_max = std::clamp(requested_hue_max, 0, 179);
        const cv::Scalar lower_a(hue_min, std::clamp(saturation_min, 0, 255),
                                std::clamp(value_min, 0, 255));
        const cv::Scalar upper_a(hue_max, std::clamp(saturation_max, 0, 255),
                                std::clamp(value_max, 0, 255));
        if (hue_min <= hue_max) {
            cv::inRange(hsv, lower_a, upper_a, mask);
            return;
        }

        cv::Mat first;
        cv::Mat second;
        cv::inRange(hsv, cv::Scalar(0, lower_a[1], lower_a[2]),
                    cv::Scalar(hue_max, upper_a[1], upper_a[2]), first);
        cv::inRange(hsv, cv::Scalar(hue_min, lower_a[1], lower_a[2]),
                    cv::Scalar(179, upper_a[1], upper_a[2]), second);
        cv::bitwise_or(first, second, mask);
    }

    static void applyRoiMask(cv::Mat& mask, const std::vector<ROI>& rois) {
        if (rois.empty()) {
            return;
        }
        cv::Mat allowed = cv::Mat::zeros(mask.size(), CV_8UC1);
        for (const auto& roi : rois) {
            if (!roi.enabled || roi.width <= 0 || roi.height <= 0) {
                continue;
            }
            const cv::Rect bounds(roi.x, roi.y, roi.width, roi.height);
            const cv::Rect clipped = bounds & cv::Rect(0, 0, mask.cols, mask.rows);
            if (!clipped.empty()) {
                allowed(clipped).setTo(255);
            }
        }
        cv::bitwise_and(mask, allowed, mask);
    }
};

}  // namespace industrialvision::vision

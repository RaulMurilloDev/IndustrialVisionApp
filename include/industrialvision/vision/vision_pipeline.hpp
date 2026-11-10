#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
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

struct VisionPipelineResult {
    std::string algorithm;
    cv::Mat mask;
    cv::Mat overlay;
    std::vector<Blob> blobs;
    std::vector<NamedDetection> named_detections;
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
            config.max_objects < 0) {
            result.diagnostic = "invalid_pipeline_parameters";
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
            cv::rectangle(result.overlay, bounds, cv::Scalar(60, 220, 120), 2);
            cv::putText(result.overlay, std::to_string(result.blobs.size()),
                        cv::Point(bounds.x, std::max(14, bounds.y - 5)),
                        cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(60, 220, 120), 1);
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
                ++profile_count;
                profile_total_area += area;
                profile_largest_area = std::max(profile_largest_area, area);
                cv::rectangle(result.overlay, bounds, cv::Scalar(255, 80, 220), 2);
                const std::string label = profile.use_pipeline_mask
                                              ? profile.name
                                              : profile.name + " [score " +
                                                    std::to_string(static_cast<int>(
                                                        std::lround(blob.confidence))) + "]";
                cv::putText(result.overlay, label,
                            cv::Point(bounds.x, std::min(image.rows - 4, bounds.y + bounds.height + 16)),
                            cv::FONT_HERSHEY_SIMPLEX, 0.55, cv::Scalar(255, 80, 220), 2);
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

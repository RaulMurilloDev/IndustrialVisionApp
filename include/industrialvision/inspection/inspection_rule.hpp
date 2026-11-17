#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

namespace industrialvision::inspection {

enum class LogicalOperator {
    And,
    Or,
    Not
};

inline bool isSupportedMeasurement(const std::string& metric) {
    return metric == "object_count" ||
           metric == "total_area_px" ||
           metric == "largest_area_px" ||
           metric == "mean_area_px" ||
           metric == "foreground_pixels" ||
           metric == "edge_pixels" ||
           metric == "image_width_px" ||
           metric == "image_height_px" ||
           metric == "mean_corner_count" ||
           metric == "mean_aspect_ratio" ||
           metric == "mean_circularity" ||
           metric == "mean_center_x_px" ||
           metric == "mean_center_y_px" ||
           metric.rfind("object|", 0) == 0 ||
           metric.rfind("overlap|", 0) == 0;
}

struct InspectionRule {
    std::string id;
    std::string metric;
    std::string comparator = ">=";
    double value = 0.0;
    double tolerance = 0.0;
    bool required = true;
    bool expect_match = true;
    std::string defect_message = "Inspection condition failed";
};

struct RuleSet {
    LogicalOperator logical_operator = LogicalOperator::And;
    std::vector<InspectionRule> rules;

    bool evaluate(const std::unordered_map<std::string, double>& measurements) const {
        const std::vector<bool> evaluations = evaluateEach(measurements);
        if (evaluations.empty()) {
            return false;
        }

        if (logical_operator == LogicalOperator::Not) {
            return rules.size() == 1 && !evaluations.front();
        }

        bool aggregate = logical_operator == LogicalOperator::And ? true : false;
        for (bool value : evaluations) {
            if (logical_operator == LogicalOperator::And) {
                aggregate = aggregate && value;
            } else {
                aggregate = aggregate || value;
            }
        }
        return aggregate;
    }

    bool evaluateEveryRule(const std::unordered_map<std::string, double>& measurements) const {
        const std::vector<bool> evaluations = evaluateEach(measurements);
        return !evaluations.empty() &&
               std::all_of(evaluations.begin(), evaluations.end(), [](bool passed) { return passed; });
    }

    std::vector<bool> evaluateEach(const std::unordered_map<std::string, double>& measurements) const {
        std::vector<bool> evaluations;
        evaluations.reserve(rules.size());
        for (const auto& rule : rules) {
            const auto found = measurements.find(rule.metric);
            if (found == measurements.end()) {
                evaluations.push_back(!rule.required || !rule.expect_match);
                continue;
            }

            const double actual = found->second;
            bool matched = false;
            bool valid_comparator = true;
            if (rule.comparator == ">=") {
                matched = actual >= rule.value - rule.tolerance;
            } else if (rule.comparator == "<=") {
                matched = actual <= rule.value + rule.tolerance;
            } else if (rule.comparator == "==") {
                matched = std::abs(actual - rule.value) <= rule.tolerance;
            } else if (rule.comparator == ">") {
                matched = actual > rule.value + rule.tolerance;
            } else if (rule.comparator == "<") {
                matched = actual < rule.value - rule.tolerance;
            } else {
                valid_comparator = false;
            }
            evaluations.push_back(valid_comparator && matched == rule.expect_match);
        }
        return evaluations;
    }
};

}  // namespace industrialvision::inspection

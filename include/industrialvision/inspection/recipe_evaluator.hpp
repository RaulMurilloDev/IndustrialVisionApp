#pragma once

#include <string>

#include <QString>

#include <opencv2/core.hpp>

#include "industrialvision/inspection/recipe_manager.hpp"

namespace industrialvision::inspection {

// Single evaluation entry point shared by Engineering Test and Production.
// Evaluates every enabled presence rule of the recipe snapshot against one image; when
// `only_rule_id` is set, only that rule is reported. Its separation check can also
// locate the enabled comparison object in the same image.
RecipeInspectionResult evaluateRecipe(const RecipeVersion& recipe, const cv::Mat& bgr,
                                      const QString& object_library_root,
                                      const std::string& only_rule_id = {});

const char* outcomeLabel(InspectionOutcome outcome);

// Structured per-rule evidence stored next to the inspection images.
std::string inspectionEvidenceJson(const RecipeInspectionResult& result, const std::string& serial,
                                   const std::string& mode, const std::string& inspection_id,
                                   double capture_ms, double total_ms);

}  // namespace industrialvision::inspection

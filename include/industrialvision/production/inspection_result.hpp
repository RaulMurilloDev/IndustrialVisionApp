#pragma once

#include <string>
#include <vector>

namespace industrialvision::production {

struct InspectionResult {
    std::string inspection_id;
    std::string recipe_id;
    std::string product_id;
    std::string product_name;
    bool passed = false;
    double score = 0.0;
    std::string status = "PASS";
    std::string created_at;
    std::vector<std::string> notes;
};

class ResultManager {
public:
    InspectionResult createResult(const std::string& inspection_id,
                                 const std::string& recipe_id,
                                 const std::string& product_id,
                                 const std::string& product_name,
                                 bool passed,
                                 double score,
                                 const std::vector<std::string>& notes = {}) {
        InspectionResult result;
        result.inspection_id = inspection_id;
        result.recipe_id = recipe_id;
        result.product_id = product_id;
        result.product_name = product_name;
        result.passed = passed;
        result.score = score;
        result.status = passed ? "PASS" : "FAIL";
        result.created_at = "2026-11-09T21:52:58Z";
        result.notes = notes;
        results_.push_back(result);
        return result;
    }

    std::vector<InspectionResult> all() const {
        return results_;
    }

    bool hasResult(const std::string& inspection_id) const {
        for (const auto& result : results_) {
            if (result.inspection_id == inspection_id) {
                return true;
            }
        }
        return false;
    }

private:
    std::vector<InspectionResult> results_;
};

}  // namespace industrialvision::production

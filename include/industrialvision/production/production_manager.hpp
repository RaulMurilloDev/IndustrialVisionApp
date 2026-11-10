#pragma once

#include <string>
#include <vector>

#include "industrialvision/production/inspection_result.hpp"

namespace industrialvision::production {

class ProductionManager {
public:
    ProductionManager() = default;

    std::vector<InspectionResult> createBatch(const std::vector<InspectionResult>& results) {
        for (const auto& result : results) {
            results_.push_back(result);
        }
        return results_;
    }

    std::vector<InspectionResult> allResults() const {
        return results_;
    }

    bool contains(const std::string& inspection_id) const {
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

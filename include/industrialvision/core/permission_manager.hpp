#pragma once

#include <map>
#include <set>
#include <string>

namespace industrialvision::core {

enum class Role {
    Operator,
    Engineer,
    Administrator
};

class PermissionManager {
public:
    PermissionManager() {
        permissions_[Role::Operator] = {"view_dashboard", "view_inspection_results"};
        permissions_[Role::Engineer] = {"view_dashboard", "view_inspection_results", "configure_recipe", "calibrate_camera"};
        permissions_[Role::Administrator] = {"view_dashboard", "view_inspection_results", "configure_recipe", "calibrate_camera", "manage_users", "manage_system"};
    }

    bool hasPermission(Role role, const std::string& permission) const {
        const auto it = permissions_.find(role);
        if (it == permissions_.end()) {
            return false;
        }
        return it->second.find(permission) != it->second.end();
    }

private:
    std::map<Role, std::set<std::string>> permissions_;
};

}  // namespace industrialvision::core

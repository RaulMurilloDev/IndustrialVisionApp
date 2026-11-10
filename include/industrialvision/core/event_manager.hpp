#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace industrialvision::core {

class EventManager {
public:
    using Callback = std::function<void(const std::string&, const std::string&)>;

    void subscribe(const std::string& event_name, Callback callback) {
        callbacks_[event_name].push_back(std::move(callback));
    }

    void publish(const std::string& event_name, const std::string& payload) {
        const auto it = callbacks_.find(event_name);
        if (it == callbacks_.end()) {
            return;
        }

        for (const auto& callback : it->second) {
            callback(event_name, payload);
        }
    }

    std::size_t subscriberCount(const std::string& event_name) const {
        const auto it = callbacks_.find(event_name);
        if (it == callbacks_.end()) {
            return 0;
        }
        return it->second.size();
    }

private:
    std::unordered_map<std::string, std::vector<Callback>> callbacks_;
};

}  // namespace industrialvision::core

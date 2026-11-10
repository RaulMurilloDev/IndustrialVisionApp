#pragma once

#include <optional>
#include <string>
#include <unordered_map>

namespace industrialvision::core {

class ConfigurationManager {
public:
    using Entries = std::unordered_map<std::string, std::string>;

    void set(const std::string& key, const std::string& value) {
        entries_[key] = value;
    }

    std::optional<std::string> get(const std::string& key) const {
        const auto it = entries_.find(key);
        if (it == entries_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    bool contains(const std::string& key) const {
        return entries_.find(key) != entries_.end();
    }

    void remove(const std::string& key) {
        entries_.erase(key);
    }

    std::string toJson() const {
        std::string json = "{";
        bool first = true;
        for (const auto& [key, value] : entries_) {
            if (!first) {
                json += ", ";
            }
            json += "\"" + key + "\": \"" + value + "\"";
            first = false;
        }
        json += "}";
        return json;
    }

    void loadJson(const std::string& json) {
        entries_.clear();
        if (json.empty() || json == "{}") {
            return;
        }

        std::string trimmed = json;
        if (trimmed.size() >= 2 && trimmed.front() == '{' && trimmed.back() == '}') {
            trimmed = trimmed.substr(1, trimmed.size() - 2);
        }

        std::string current;
        for (std::size_t i = 0; i < trimmed.size(); ++i) {
            if (trimmed[i] == ':') {
                const std::string key = current;
                std::string value;
                std::size_t j = i + 1;
                while (j < trimmed.size() && trimmed[j] != ',') {
                    value.push_back(trimmed[j]);
                    ++j;
                }
                entries_[key] = value;
                current.clear();
                i = j;
            } else if (trimmed[i] != '{' && trimmed[i] != '}' && trimmed[i] != ' ' && trimmed[i] != '"' && trimmed[i] != '\n' && trimmed[i] != '\r' && trimmed[i] != '\t') {
                current.push_back(trimmed[i]);
            }
        }
    }

    std::size_t size() const {
        return entries_.size();
    }

private:
    Entries entries_;
};

}  // namespace industrialvision::core

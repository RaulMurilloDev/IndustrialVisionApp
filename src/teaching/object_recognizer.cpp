#include "industrialvision/teaching/object_recognizer.hpp"

#include <algorithm>
#include <chrono>
#include <set>
#include <sstream>

namespace industrialvision::teaching {

namespace {

struct Peak {
    std::size_t reference = 0;
    cv::Rect rect;
    double score = 0.0;
};

struct Cluster {
    Peak leader;
    std::set<std::size_t> references_at_threshold;
};

std::string formatScore(double value) {
    std::ostringstream stream;
    stream.precision(3);
    stream << std::fixed << value;
    return stream.str();
}

}  // namespace

double rectOverlap(const cv::Rect& a, const cv::Rect& b) {
    const double intersection = static_cast<double>((a & b).area());
    const double combined = static_cast<double>(a.area()) + static_cast<double>(b.area()) - intersection;
    return combined > 0.0 ? intersection / combined : 0.0;
}

ObjectRecognitionResult recognizeObject(const std::vector<ReferenceExample>& references, const cv::Mat& scene,
                                        const RecognitionConfig& config) {
    const auto started = std::chrono::steady_clock::now();
    ObjectRecognitionResult result;
    const auto finish = [&](ObjectRecognitionResult& value) {
        value.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        return value;
    };
    if (references.empty()) {
        result.message = "The object has no reference examples.";
        return finish(result);
    }

    std::vector<Peak> peaks;
    std::string first_error;
    double best_raw = -1.0;
    for (std::size_t index = 0; index < references.size(); ++index) {
        const ReferenceExample& reference = references[index];
        ReferenceScore entry;
        entry.reference_id = reference.id;
        entry.label = reference.label;
        const RecognitionResult single = recognizeTemplate(reference.crop, scene, config);
        if (single.status == RecognitionStatus::Error) {
            entry.note = single.message;
            if (first_error.empty()) {
                first_error = reference.label.toStdString() + ": " + single.message;
            }
            result.per_reference.push_back(std::move(entry));
            continue;
        }
        entry.evaluated = true;
        entry.score = single.score;
        entry.rect = single.candidate;
        best_raw = std::max(best_raw, single.score);
        ++result.evaluated_references;
        if (single.has_candidate) {
            peaks.push_back({index, single.candidate, single.score});
        }
        if (single.has_competitor) {
            peaks.push_back({index, single.competitor, single.competitor_score});
        }
        result.per_reference.push_back(std::move(entry));
    }

    if (result.evaluated_references == 0) {
        result.message = first_error.empty() ? "No reference example could be evaluated." : first_error;
        return finish(result);
    }
    if (peaks.empty()) {
        result.status = RecognitionStatus::NoMatch;
        result.score = best_raw;
        result.message = "The search image has no textured region comparable to the references.";
        return finish(result);
    }

    std::stable_sort(peaks.begin(), peaks.end(), [](const Peak& a, const Peak& b) { return a.score > b.score; });
    std::vector<Cluster> clusters;
    for (const Peak& peak : peaks) {
        auto cluster = std::find_if(clusters.begin(), clusters.end(), [&](const Cluster& existing) {
            return rectOverlap(peak.rect, existing.leader.rect) >= kSameObjectOverlap;
        });
        if (cluster == clusters.end()) {
            clusters.push_back({peak, {}});
            cluster = std::prev(clusters.end());
        }
        if (peak.score >= config.match_threshold) {
            cluster->references_at_threshold.insert(peak.reference);
        }
    }

    const Cluster& best = clusters.front();
    const ReferenceExample& responsible = references[best.leader.reference];
    result.has_candidate = true;
    result.candidate = best.leader.rect;
    result.score = best.leader.score;
    result.reference_id = responsible.id;
    result.reference_label = responsible.label;
    result.supporting_references = static_cast<int>(best.references_at_threshold.size());

    if (clusters.size() > 1) {
        const Cluster& other = clusters[1];
        result.has_competitor = true;
        result.competitor = other.leader.rect;
        result.competitor_score = other.leader.score;
        result.competitor_reference_label = references[other.leader.reference].label;
    }

    const std::string threshold_text = formatScore(config.match_threshold);
    if (best.leader.score < config.match_threshold) {
        result.status = RecognitionStatus::NoMatch;
        result.message = "Best score " + formatScore(best.leader.score) + " (" + responsible.label.toStdString() +
                         ") is below the provisional threshold " + threshold_text + ".";
    } else if (result.has_competitor && (result.competitor_score >= config.match_threshold ||
                                         best.leader.score - result.competitor_score < config.ambiguity_margin)) {
        result.status = RecognitionStatus::Uncertain;
        result.message = "Distinct candidates compete: " + responsible.label.toStdString() + " scored " +
                         formatScore(best.leader.score) + " and " + result.competitor_reference_label.toStdString() +
                         " scored " + formatScore(result.competitor_score) + " elsewhere in the image.";
    } else {
        result.status = RecognitionStatus::Match;
        result.message = "Best score " + formatScore(best.leader.score) + " (" + responsible.label.toStdString() +
                         ") meets the provisional threshold " + threshold_text + "; " +
                         std::to_string(result.supporting_references) + " of " +
                         std::to_string(result.evaluated_references) + " references agree.";
    }
    return finish(result);
}

}  // namespace industrialvision::teaching

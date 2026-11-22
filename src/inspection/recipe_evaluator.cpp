#include "industrialvision/inspection/recipe_evaluator.hpp"

#include <chrono>
#include <map>

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "industrialvision/teaching/object_recognizer.hpp"
#include "industrialvision/teaching/reference_store.hpp"
#include "industrialvision/teaching/state_recognizer.hpp"

namespace industrialvision::inspection {

namespace {

namespace teaching = industrialvision::teaching;

double millisecondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void applyFixtureResult(const teaching::FixtureResult& fixture, PresenceRuleResult& out) {
    out.similarity = fixture.score;
    out.reason = fixture.message;
    out.offset_x = fixture.offset.x;
    out.offset_y = fixture.offset.y;
    out.reference_id = fixture.winning_reference_id.toStdString();
    out.reference_label = fixture.winning_reference.toStdString();
    out.reference_width = fixture.reference_crop_size.width;
    out.reference_height = fixture.reference_crop_size.height;
    out.search_x = fixture.search_crop.x;
    out.search_y = fixture.search_crop.y;
    out.search_width = fixture.search_crop.width;
    out.search_height = fixture.search_crop.height;
    out.recognized_state = fixture.detected_state.toStdString();
    if (fixture.detected_roi.area() > 0) {
        out.detected_x = fixture.detected_roi.x;
        out.detected_y = fixture.detected_roi.y;
        out.detected_width = fixture.detected_roi.width;
        out.detected_height = fixture.detected_roi.height;
    }
    switch (fixture.decision) {
    case teaching::FixtureDecision::Pass:
        out.outcome = InspectionOutcome::Pass;
        break;
    case teaching::FixtureDecision::Fail:
        out.outcome = InspectionOutcome::Fail;
        break;
    case teaching::FixtureDecision::Unknown:
        out.outcome = InspectionOutcome::Hold;
        break;
    case teaching::FixtureDecision::Error:
        out.outcome = InspectionOutcome::Error;
        break;
    }
}

}  // namespace

const char* outcomeLabel(InspectionOutcome outcome) {
    switch (outcome) {
    case InspectionOutcome::Pass:
        return "PASS";
    case InspectionOutcome::Fail:
        return "FAIL";
    case InspectionOutcome::Hold:
        return "HOLD";
    case InspectionOutcome::Error:
        return "ERROR";
    }
    return "ERROR";
}

RecipeInspectionResult evaluateRecipe(const RecipeVersion& recipe, const cv::Mat& bgr,
                                      const QString& object_library_root,
                                      const std::string& only_rule_id) {
    const auto started = std::chrono::steady_clock::now();
    RecipeInspectionResult result;
    result.recipe_id = recipe.recipe_id;
    result.recipe_version = recipe.version;

    const teaching::ReferenceStore store(object_library_root);
    std::map<std::string, teaching::ObjectLoad> loaded_objects;

    for (const PresenceRule& rule : recipe.presence_rules) {
        if (!rule.enabled || (!only_rule_id.empty() && rule.id != only_rule_id)) {
            continue;
        }
        ++result.enabled_rule_count;
        const auto rule_started = std::chrono::steady_clock::now();

        PresenceRuleResult out;
        out.rule_id = rule.id;
        out.rule_name = rule.display_name.empty() ? rule.id : rule.display_name;
        out.object_id = rule.object_id;
        out.object_name = rule.object_name;
        out.x = rule.x;
        out.y = rule.y;
        out.width = rule.width;
        out.height = rule.height;
        out.required_threshold = rule.threshold;
        out.tolerance_x = rule.tolerance_x;
        out.tolerance_y = rule.tolerance_y;
        out.search_margin_x = rule.search_margin_x >= 0 ? rule.search_margin_x : rule.tolerance_x;
        out.search_margin_y = rule.search_margin_y >= 0 ? rule.search_margin_y : rule.tolerance_y;
        out.required_state = rule.required_state_name;

        auto cached = loaded_objects.find(rule.object_id);
        if (cached == loaded_objects.end()) {
            cached = loaded_objects.emplace(rule.object_id, store.load(QString::fromStdString(rule.object_id))).first;
        }
        const teaching::ObjectLoad& loaded = cached->second;

        ++result.evaluated_rule_count;
        if (!loaded.ok) {
            out.outcome = InspectionOutcome::Error;
            out.reason = "INVALID REFERENCE: taught object is missing or unreadable (" +
                         loaded.error.toStdString() + ")";
        } else if (loaded.definition.references.empty()) {
            out.outcome = InspectionOutcome::Error;
            out.reason = "INVALID REFERENCE: taught object has no reference images";
        } else {
            teaching::ObjectDefinition definition = loaded.definition;
            if (out.object_name.empty()) {
                out.object_name = definition.name.toStdString();
            }
            definition.fixture = {};
            definition.fixture.enabled = true;
            definition.fixture.expected_roi = cv::Rect(rule.x, rule.y, rule.width, rule.height);
            definition.fixture.tolerance_x = rule.tolerance_x;
            definition.fixture.tolerance_y = rule.tolerance_y;
            definition.fixture.search_margin_x = out.search_margin_x;
            definition.fixture.search_margin_y = out.search_margin_y;
            // Presence and position are evaluated first. State conditions are applied
            // below so one fixture can classify several taught states independently.
            definition.fixture.required_state_id.clear();
            definition.fixture.required_state_name.clear();
            if (!rule.state_conditions.empty()) {
                for (const StateCondition& condition : rule.state_conditions) {
                    definition.fixture.state_conditions.push_back({
                        QString::fromStdString(condition.state_id),
                        QString::fromStdString(condition.state_name),
                        QString::fromStdString(condition.condition)});
                }
                if (!rule.required_state_id.empty()) {
                    definition.fixture.required_state_id =
                        QString::fromStdString(rule.required_state_id);
                    definition.fixture.required_state_name =
                        QString::fromStdString(rule.required_state_name);
                }
            } else if (!rule.required_state_id.empty()) {
                // JSON-imported legacy rules normally already have a migration
                // condition. This fallback preserves direct in-memory construction.
                definition.fixture.required_state_id =
                    QString::fromStdString(rule.required_state_id);
                definition.fixture.required_state_name =
                    QString::fromStdString(rule.required_state_name);
            }
            definition.recognition.match_threshold = rule.threshold;
            applyFixtureResult(teaching::recognizeFixture(definition, bgr), out);
        }
        out.elapsed_ms = millisecondsSince(rule_started);

        switch (out.outcome) {
        case InspectionOutcome::Pass:
            ++result.pass_count;
            break;
        case InspectionOutcome::Fail:
            ++result.fail_count;
            break;
        case InspectionOutcome::Hold:
            ++result.hold_count;
            break;
        case InspectionOutcome::Error:
            ++result.error_count;
            break;
        }
        result.presence_results.push_back(std::move(out));
    }

    if (result.error_count > 0) {
        result.overall = InspectionOutcome::Error;
    } else if (result.fail_count > 0) {
        result.overall = InspectionOutcome::Fail;
    } else if (result.hold_count > 0) {
        result.overall = InspectionOutcome::Hold;
    } else if (result.enabled_rule_count > 0 && result.pass_count == result.enabled_rule_count) {
        result.overall = InspectionOutcome::Pass;
    } else {
        result.overall = InspectionOutcome::Hold;  // nothing enabled is never a PASS
    }
    result.elapsed_ms = millisecondsSince(started);
    return result;
}

std::string inspectionEvidenceJson(const RecipeInspectionResult& result, const std::string& serial,
                                   const std::string& mode, const std::string& inspection_id,
                                   double capture_ms, double total_ms) {
    QJsonArray rules;
    for (const PresenceRuleResult& r : result.presence_results) {
        rules.append(QJsonObject{
            {"rule_id", QString::fromStdString(r.rule_id)},
            {"rule_name", QString::fromStdString(r.rule_name)},
            {"object_id", QString::fromStdString(r.object_id)},
            {"object_name", QString::fromStdString(r.object_name)},
            {"reference_id", QString::fromStdString(r.reference_id)},
            {"reference_label", QString::fromStdString(r.reference_label)},
            {"reference_size", QJsonArray{r.reference_width, r.reference_height}},
            {"expected_roi", QJsonArray{r.x, r.y, r.width, r.height}},
            {"search_crop", QJsonArray{r.search_x, r.search_y, r.search_width, r.search_height}},
            {"detected_roi", QJsonArray{r.detected_x, r.detected_y, r.detected_width, r.detected_height}},
            {"similarity_raw_correlation", r.similarity},
            {"required_threshold", r.required_threshold},
            {"offset_px", QJsonArray{r.offset_x, r.offset_y}},
            {"tolerance_px", QJsonArray{r.tolerance_x, r.tolerance_y}},
            {"search_margin_px", QJsonArray{r.search_margin_x, r.search_margin_y}},
            {"required_state", QString::fromStdString(r.required_state)},
            {"recognized_state", QString::fromStdString(r.recognized_state)},
            {"outcome", outcomeLabel(r.outcome)},
            {"reason", QString::fromStdString(r.reason)},
            {"elapsed_ms", r.elapsed_ms}});
    }
    const QJsonObject root{
        {"inspection_id", QString::fromStdString(inspection_id)},
        {"serial", QString::fromStdString(serial)},
        {"mode", QString::fromStdString(mode)},
        {"timestamp", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {"recipe_id", QString::fromStdString(result.recipe_id)},
        {"recipe_version", QString::fromStdString(result.recipe_version)},
        {"overall", outcomeLabel(result.overall)},
        {"counts", QJsonObject{{"enabled", static_cast<int>(result.enabled_rule_count)},
                               {"evaluated", static_cast<int>(result.evaluated_rule_count)},
                               {"pass", static_cast<int>(result.pass_count)},
                               {"fail", static_cast<int>(result.fail_count)},
                               {"hold", static_cast<int>(result.hold_count)},
                               {"error", static_cast<int>(result.error_count)}}},
        {"timing_ms", QJsonObject{{"capture", capture_ms}, {"evaluation", result.elapsed_ms}, {"total", total_ms}}},
        {"rules", rules}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented).toStdString();
}

}  // namespace industrialvision::inspection

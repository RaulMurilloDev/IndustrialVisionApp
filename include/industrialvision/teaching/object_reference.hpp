#pragma once

#include <string>
#include <vector>

#include <QRect>
#include <QString>

#include <opencv2/core.hpp>

#include "industrialvision/teaching/template_recognizer.hpp"

namespace industrialvision::teaching {

// Schema 2 holds many reference examples and named states per object.
// Schema 1 (MVP 1: one reference per object) is still loaded and migrated on the first change.
constexpr int kReferenceSchemaVersion = 2;
constexpr int kLegacySchemaVersion = 1;
constexpr int kMaximumObjectNameLength = 64;

// PROVISIONAL criteria for state recognition; raw correlation values, not probabilities.
struct StateConfig {
    double min_similarity = 0.75;   // provisional; keeps weak/unrelated state regions UNKNOWN
    double min_separation = 0.05;   // provisional; keep close ties UNKNOWN
    int search_margin_px = 24;      // +/- translation tolerance around the mapped State ROI
    bool provisional = true;
};

// Fixture mode: a fixed inspection window and only its allowed integer-pixel translations.
struct FixtureConfig {
    bool enabled = false;
    cv::Rect expected_roi;
    int tolerance_x = 0;
    int tolerance_y = 0;
    int search_margin_x = -1;
    int search_margin_y = -1;
    QString required_state_id;
    QString required_state_name;
    struct StateCondition {
        QString state_id;
        QString state_name;
        QString condition; // ACCEPT, REJECT, IGNORE
    };
    std::vector<StateCondition> state_conditions;
};

// One manually drawn example of the whole object. Images are stored on disk;
// only the small crop is kept in memory.
struct ReferenceExample {
    QString id;
    QString label;  // e.g. Reference_002
    QString created_utc;
    QString source_file;  // relative to the object folder
    QString crop_file;
    QString source_hash;  // pixel hash of the lossless source image
    QString crop_hash;    // hash of the crop file bytes
    cv::Size source_size;
    cv::Rect roi;  // object ROI in original source pixels
    cv::Mat crop;
};

// One example of a physical state, labelled by the engineer.
struct StateExample {
    QString id;
    QString label;  // e.g. CLOSED_001
    QString created_utc;
    QString source_file;
    QString crop_file;
    QString source_hash;
    QString crop_hash;
    cv::Size source_size;
    cv::Rect object_roi;  // in source pixels
    cv::Rect state_roi;   // in source pixels
    cv::Mat crop;         // source(state_roi)
};

struct ObjectState {
    QString id;
    QString name;  // e.g. OPEN; states are physical conditions, not verdicts
    QString created_utc;
    int next_example_number = 1;
    std::vector<StateExample> examples;
};

struct ObjectDefinition {
    int schema_version = kReferenceSchemaVersion;
    QString id;
    QString name;
    QString created_utc;
    int next_reference_number = 1;
    std::vector<ReferenceExample> references;
    std::vector<ObjectState> states;
    // Relative to the top-left corner of the object ROI; shared by every state example.
    bool has_state_roi = false;
    cv::Rect state_roi;
    RecognitionConfig recognition;
    StateConfig state;
    FixtureConfig fixture;
    bool loaded_from_legacy = false;  // schema 1 data not yet rewritten as schema 2
};

inline QRect toQRect(const cv::Rect& rect) { return QRect(rect.x, rect.y, rect.width, rect.height); }
inline cv::Rect toCvRect(const QRect& rect) { return cv::Rect(rect.x(), rect.y(), rect.width(), rect.height()); }

// Returns an empty string when valid (also used for state names).
QString validateObjectName(const QString& name);

const ObjectState* findState(const ObjectDefinition& definition, const QString& state_id);
int stateExampleCount(const ObjectDefinition& definition);
// States that have at least one example.
int populatedStateCount(const ObjectDefinition& definition);

// Hash of the decoded pixels (size included), used to recognise a teaching image.
QString pixelHash(const cv::Mat& bgr);
bool isTeachingImage(const ObjectDefinition& definition, const cv::Mat& scene_bgr);

struct ReferenceDraft {
    cv::Mat source;
    cv::Rect roi;
    cv::Mat crop;
};

struct ReferenceDraftResult {
    bool ok = false;
    ReferenceDraft draft;
    QString error;
};

// Validates the ROI and template quality; nothing is written.
ReferenceDraftResult makeReferenceDraft(const cv::Mat& source_bgr, const QRect& roi,
                                        const RecognitionConfig& recognition = {});

struct StateExampleDraft {
    cv::Mat source;
    cv::Rect object_roi;
    cv::Rect state_roi;
    cv::Mat crop;
};

struct StateExampleDraftResult {
    bool ok = false;
    StateExampleDraft draft;
    QString error;
};

// Empty when `state_roi` lies inside `object_roi` and is consistent with the object's defined State ROI.
QString validateStateExampleGeometry(const ObjectDefinition& definition, const QRect& object_roi,
                                     const QRect& state_roi);

StateExampleDraftResult makeStateExampleDraft(const ObjectDefinition& definition, const cv::Mat& source_bgr,
                                              const QRect& object_roi, const QRect& state_roi);

}  // namespace industrialvision::teaching

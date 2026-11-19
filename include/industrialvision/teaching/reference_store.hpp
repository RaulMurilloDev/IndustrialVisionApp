#pragma once

#include <functional>
#include <vector>

#include <QString>
#include <QStringList>

#include <opencv2/core.hpp>

#include "industrialvision/teaching/object_reference.hpp"

namespace industrialvision::teaching {

struct StoreResult {
    bool ok = false;
    QString error;
    QString id;  // id of the object / reference / state / example that was created
};

struct ObjectLoad {
    bool ok = false;
    ObjectDefinition definition;
    QString error;
};

struct ObjectSummary {
    QString id;
    QString name;
    int reference_count = 0;
    int state_count = 0;
    int state_example_count = 0;
};

struct ObjectListing {
    std::vector<ObjectSummary> objects;  // valid objects, sorted by name
    QStringList problems;                // unreadable or invalid object folders
};

// Layout of <root>/<object-id>/:
//   reference.json                      metadata (schema 2; schema 1 is read and upgraded on the first change)
//   references/<ref-id>/{source,crop}.png
//   states/<state-id>/<example-id>/{source,crop}.png
// Schema 1 objects keep their root-level source.png / crop.png; they are never moved.
// New folders are assembled under a hidden staging name and renamed into place, and
// reference.json is always replaced atomically (QSaveFile), so an interrupted change never
// leaves a half-written object. Nothing is ever overwritten: ids and names are unique.
class ReferenceStore {
public:
    explicit ReferenceStore(QString root_directory);

    const QString& rootDirectory() const { return root_directory_; }
    QString directoryFor(const QString& object_id) const;

    ObjectListing list() const;
    // Loads crops only (small); source images are read lazily through loadImage().
    ObjectLoad load(const QString& object_id) const;
    cv::Mat loadImage(const QString& object_id, const QString& relative_file, QString* error = nullptr) const;

    StoreResult createObject(const QString& name, const ReferenceDraft& first_reference,
                             const RecognitionConfig& recognition = {}) const;
    // Permanently removes the object folder and every reference/state/example in it.
    StoreResult removeObject(const QString& object_id) const;

    StoreResult addReference(const QString& object_id, const ReferenceDraft& draft) const;
    // An object keeps at least one reference; the parent object is never deleted by this call.
    StoreResult removeReference(const QString& object_id, const QString& reference_id) const;

    StoreResult addState(const QString& object_id, const QString& state_name) const;
    StoreResult removeState(const QString& object_id, const QString& state_id) const;
    StoreResult addStateExample(const QString& object_id, const QString& state_id,
                                const StateExampleDraft& draft) const;
    StoreResult removeStateExample(const QString& object_id, const QString& state_id,
                                   const QString& example_id) const;
    // Deletes every state example (states stay) so a new State ROI can be defined.
    StoreResult resetStateRoi(const QString& object_id) const;

    StoreResult updateConfig(const QString& object_id, const RecognitionConfig& recognition,
                             const StateConfig& state) const;
    StoreResult updateFixtureConfig(const QString& object_id, const FixtureConfig& fixture) const;

private:
    StoreResult commit(ObjectDefinition& definition) const;
    // Loads the object, applies `change` (returns an error or ""), then writes the metadata atomically.
    StoreResult modify(const QString& object_id,
                       const std::function<QString(ObjectDefinition&)>& change) const;

    QString root_directory_;
};

}  // namespace industrialvision::teaching

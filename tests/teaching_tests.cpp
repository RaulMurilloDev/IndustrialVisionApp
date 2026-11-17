#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "industrialvision/teaching/object_recognizer.hpp"
#include "industrialvision/teaching/object_reference.hpp"
#include "industrialvision/teaching/reference_store.hpp"
#include "industrialvision/teaching/roi_geometry.hpp"
#include "industrialvision/teaching/state_recognizer.hpp"
#include "industrialvision/teaching/template_recognizer.hpp"
#include "teaching_test_support.hpp"

using namespace industrialvision::teaching;

namespace {

ObjectDefinition loadOk(const ReferenceStore& store, const QString& id) {
    const ObjectLoad loaded = store.load(id);
    if (!loaded.ok) {
        qWarning() << "load failed:" << loaded.error;
    }
    return loaded.definition;
}

QString stateIdByName(const ObjectDefinition& definition, const QString& name) {
    for (const ObjectState& state : definition.states) {
        if (state.name == name) {
            return state.id;
        }
    }
    return {};
}

double stateScore(const StateResult& result, const QString& name) {
    for (const StateScore& score : result.scores) {
        if (score.state_name == name) {
            return score.score;
        }
    }
    return -2.0;
}

bool near(const cv::Rect& rect, cv::Point expected, int tolerance = 1) {
    return std::abs(rect.x - expected.x) <= tolerance && std::abs(rect.y - expected.y) <= tolerance;
}

}  // namespace

class TeachingTests : public QObject {
    Q_OBJECT

private slots:
    // ---- geometry and validation -----------------------------------------------------------------

    void roiMappingHandlesLetterboxing() {
        const ImageViewTransform wide(QSizeF(800, 400), QSize(1000, 1000));
        QVERIFY(wide.isValid());
        QCOMPARE(wide.scale(), 0.4);
        QCOMPARE(wide.displayRect(), QRectF(200, 0, 400, 400));
        QCOMPARE(wide.toImagePoint(QPointF(200, 0), false), QPointF(0, 0));
        QCOMPARE(wide.toImagePoint(QPointF(600, 400), false), QPointF(1000, 1000));
        QCOMPARE(wide.toImagePoint(QPointF(400, 200), false), QPointF(500, 500));
        QVERIFY(!wide.displayContains(QPointF(100, 200)));
        QCOMPARE(wide.toImagePoint(QPointF(10, 500), true), QPointF(0, 1000));
        QCOMPARE(wide.toWidgetPoint(QPointF(500, 500)), QPointF(400, 200));

        const ImageViewTransform tall(QSizeF(300, 600), QSize(600, 300));
        QCOMPARE(tall.scale(), 0.5);
        QCOMPARE(tall.displayRect(), QRectF(0, 225, 300, 150));
        QVERIFY(!tall.displayContains(QPointF(150, 100)));

        const ImageViewTransform zoomed(QSizeF(500, 500), QSize(1000, 1000), QRectF(250, 250, 500, 500));
        QCOMPARE(zoomed.scale(), 1.0);
        QCOMPARE(zoomed.toImagePoint(QPointF(0, 0), false), QPointF(250, 250));
        QCOMPARE(zoomed.toWidgetRect(QRect(300, 300, 100, 50)), QRectF(50, 50, 100, 50));
        QVERIFY(!ImageViewTransform(QSizeF(0, 0), QSize(10, 10)).isValid());
        QVERIFY(!ImageViewTransform(QSizeF(10, 10), QSize()).isValid());
    }

    void roiFromPointsClampsAndOrders() {
        const QSize image(200, 100);
        QCOMPARE(roiFromImagePoints(QPointF(50.4, 20.6), QPointF(10.2, 80.0), image), QRect(10, 21, 40, 59));
        QCOMPARE(roiFromImagePoints(QPointF(-30, -5), QPointF(500, 400), image), QRect(0, 0, 200, 100));
        QVERIFY(roiFromImagePoints(QPointF(30, 30), QPointF(30.2, 90), image).isEmpty());
    }

    void roiValidationRejectsBadSelections() {
        const QSize image(200, 100);
        QCOMPARE(validateRoi(QRect(10, 10, 50, 50), image), RoiValidation::Ok);
        QCOMPARE(validateRoi(QRect(0, 0, 200, 100), image), RoiValidation::Ok);
        QCOMPARE(validateRoi(QRect(), image), RoiValidation::Empty);
        QCOMPARE(validateRoi(QRect(-1, 10, 50, 50), image), RoiValidation::OutOfBounds);
        QCOMPARE(validateRoi(QRect(160, 10, 50, 50), image), RoiValidation::OutOfBounds);
        QCOMPARE(validateRoi(QRect(10, 10, 15, 50), image), RoiValidation::TooSmall);
        QCOMPARE(validateRoi(QRect(10, 10, 50, 50), QSize()), RoiValidation::InvalidImage);
        QCOMPARE(validateRoi(QRect(10, 10, 9, 9), image, kMinimumStateRoiSize), RoiValidation::Ok);
        QCOMPARE(validateRoi(QRect(10, 10, 7, 9), image, kMinimumStateRoiSize), RoiValidation::TooSmall);
    }

    void stateRoiCoordinateTransformations() {
        const QRect object(120, 80, 160, 100);
        const QRect state(220, 110, 36, 28);
        const QRect relative = relativeToObject(state, object);
        QCOMPARE(relative, QRect(100, 30, 36, 28));
        QCOMPARE(mapToScene(relative, object.topLeft()), state);
        // Another object position: the State ROI follows by translation only.
        QCOMPARE(mapToScene(relative, QPoint(300, 200)), QRect(400, 230, 36, 28));
        QCOMPARE(mapToScene(relativeToObject(QRect(5, 6, 10, 10), QRect(0, 0, 50, 50)), QPoint(0, 0)),
                 QRect(5, 6, 10, 10));
        QCOMPARE(searchWindow(QRect(100, 100, 36, 28), 12, QSize(640, 480)), QRect(88, 88, 60, 52));
        QCOMPARE(searchWindow(QRect(2, 3, 36, 28), 12, QSize(100, 100)), QRect(0, 0, 50, 43));
        QCOMPARE(searchWindow(QRect(600, 450, 36, 28), 12, QSize(640, 480)), QRect(588, 438, 52, 42));
        QCOMPARE(searchWindow(QRect(10, 10, 20, 20), -5, QSize(100, 100)), QRect(10, 10, 20, 20));
    }

    void objectNameValidation() {
        QVERIFY(validateObjectName("CPA_Type_A").isEmpty());
        QVERIFY(validateObjectName("Connector 2-B.v1").isEmpty());
        QVERIFY(!validateObjectName("").isEmpty());
        QVERIFY(!validateObjectName("   ").isEmpty());
        QVERIFY(!validateObjectName(" padded").isEmpty());
        QVERIFY(!validateObjectName("../escape").isEmpty());
        QVERIFY(!validateObjectName("a/b").isEmpty());
        QVERIFY(!validateObjectName(QString(kMaximumObjectNameLength + 1, 'x')).isEmpty());
    }

    // ---- drafts ------------------------------------------------------------------------------------

    void referenceDraftRejectsInvalidInput() {
        const cv::Mat scene = ts::sceneWithObject(1, {120, 80});
        QVERIFY(makeReferenceDraft(scene, QRect(120, 80, 96, 64)).ok);
        QVERIFY(!makeReferenceDraft(scene, QRect(600, 400, 96, 64)).ok);
        QVERIFY(!makeReferenceDraft(scene, QRect(10, 10, 8, 8)).ok);
        QVERIFY(!makeReferenceDraft(cv::Mat(), QRect(0, 0, 50, 50)).ok);
        QVERIFY(!makeReferenceDraft(cv::Mat(100, 100, CV_8UC1, cv::Scalar(5)), QRect(0, 0, 50, 50)).ok);
    }

    void lowVarianceTemplateIsRejected() {
        cv::Mat flat = ts::backgroundScene(1);
        flat(cv::Rect(100, 100, 120, 120)).setTo(cv::Scalar(128, 128, 128));
        const ReferenceDraftResult draft = makeReferenceDraft(flat, QRect(110, 110, 80, 80));
        QVERIFY(!draft.ok);
        QVERIFY2(draft.error.contains("contrast"), qPrintable(draft.error));
        const RecognitionResult result =
            recognizeTemplate(cv::Mat(64, 64, CV_8UC3, cv::Scalar(90, 90, 90)), ts::sceneWithObject(2, {300, 150}), {});
        QCOMPARE(result.status, RecognitionStatus::Error);
        QVERIFY(!result.has_candidate);
    }

    void stateExampleDraftValidatesGeometry() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point p(120, 80);
        const cv::Mat scene = ts::sceneWithDevice(1, p, true);
        const QString id = store.createObject("Dev", ts::makeDraft(scene, ts::deviceRoi(p))).id;
        ObjectDefinition definition = loadOk(store, id);

        QVERIFY(makeStateExampleDraft(definition, scene, ts::deviceRoi(p), ts::latchRoi(p)).ok);
        // Outside the object ROI, too small, and flat regions are rejected.
        QVERIFY(!makeStateExampleDraft(definition, scene, ts::deviceRoi(p), QRect(p.x - 5, p.y, 36, 28)).ok);
        QVERIFY(!makeStateExampleDraft(definition, scene, ts::deviceRoi(p), QRect(p.x + 100, p.y + 30, 6, 28)).ok);
        cv::Mat flat = scene.clone();
        flat(cv::Rect(p.x + 100, p.y + 30, 36, 28)).setTo(cv::Scalar(120, 120, 120));
        const StateExampleDraftResult flat_draft =
            makeStateExampleDraft(definition, flat, ts::deviceRoi(p), ts::latchRoi(p));
        QVERIFY(!flat_draft.ok);
        QVERIFY2(flat_draft.error.contains("contrast"), qPrintable(flat_draft.error));

        // Once a State ROI is defined, further examples must match its size and stay near its position.
        definition.has_state_roi = true;
        definition.state_roi = cv::Rect(100, 30, 36, 28);
        QVERIFY(makeStateExampleDraft(definition, scene, ts::deviceRoi(p), ts::latchRoi(p, {3, 2})).ok);
        const auto resized = makeStateExampleDraft(definition, scene, ts::deviceRoi(p), QRect(p.x + 100, p.y + 30, 40, 28));
        QVERIFY(!resized.ok);
        QVERIFY2(resized.error.contains("36"), qPrintable(resized.error));
        const auto far_away = makeStateExampleDraft(definition, scene, ts::deviceRoi(p), ts::latchRoi(p, {-20, 0}));
        QVERIFY(!far_away.ok);
        QVERIFY2(far_away.error.contains("tolerance"), qPrintable(far_away.error));
    }

    // ---- persistence ---------------------------------------------------------------------------------

    void referenceSurvivesNewStoreInstance() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString root = QDir(directory.path()).filePath("refs");
        const cv::Point p(120, 80);
        const cv::Mat scene = ts::sceneWithObject(1, p);
        RecognitionConfig config;
        config.match_threshold = 0.85;
        QString id;
        {
            const ReferenceStore store(root);
            const StoreResult created = store.createObject("CPA_Type_A", ts::makeDraft(scene, QRect(p.x, p.y, 96, 64), config), config);
            QVERIFY2(created.ok, qPrintable(created.error));
            id = created.id;
        }
        const ReferenceStore reopened(root);
        const ObjectListing listing = reopened.list();
        QVERIFY(listing.problems.isEmpty());
        QCOMPARE(listing.objects.size(), size_t(1));
        QCOMPARE(listing.objects[0].name, QString("CPA_Type_A"));
        QCOMPARE(listing.objects[0].reference_count, 1);
        const ObjectLoad loaded = reopened.load(id);
        QVERIFY2(loaded.ok, qPrintable(loaded.error));
        const ObjectDefinition& definition = loaded.definition;
        QCOMPARE(definition.schema_version, kReferenceSchemaVersion);
        QCOMPARE(definition.name, QString("CPA_Type_A"));
        QCOMPARE(definition.recognition.match_threshold, 0.85);
        QVERIFY(definition.recognition.threshold_provisional);
        QCOMPARE(definition.references.size(), size_t(1));
        const ReferenceExample& reference = definition.references[0];
        QCOMPARE(reference.label, QString("Reference_001"));
        QCOMPARE(reference.roi, cv::Rect(p.x, p.y, 96, 64));
        QCOMPARE(reference.source_size, scene.size());
        QCOMPARE(cv::norm(reference.crop, scene(reference.roi), cv::NORM_INF), 0.0);
        // The lossless source image is kept and reloaded on demand.
        const cv::Mat source = reopened.loadImage(id, reference.source_file);
        QCOMPARE(cv::norm(source, scene, cv::NORM_INF), 0.0);
        QVERIFY(isTeachingImage(definition, scene));
        QVERIFY(!isTeachingImage(definition, ts::sceneWithObject(2, p)));
    }

    void duplicateObjectNamesAreNotOverwritten() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point p(120, 80);
        const QString first = store.createObject("CPA_Type_A", ts::makeDraft(ts::sceneWithObject(1, p), QRect(p.x, p.y, 96, 64))).id;
        QVERIFY(!first.isEmpty());
        const StoreResult duplicate =
            store.createObject("cpa_type_a", ts::makeDraft(ts::sceneWithObject(2, {200, 150}), QRect(200, 150, 96, 64)));
        QVERIFY(!duplicate.ok);
        QVERIFY2(duplicate.error.contains("already exists"), qPrintable(duplicate.error));
        QCOMPARE(store.list().objects.size(), size_t(1));
        QCOMPARE(loadOk(store, first).references[0].roi, cv::Rect(p.x, p.y, 96, 64));
        QVERIFY(store.createObject("CPA_Type_B", ts::makeDraft(ts::sceneWithObject(2, {200, 150}), QRect(200, 150, 96, 64))).ok);
        QCOMPARE(store.list().objects.size(), size_t(2));
        QVERIFY(!ReferenceStore(QString()).createObject("X", ts::makeDraft(ts::sceneWithObject(1, p), QRect(p.x, p.y, 96, 64))).ok);
        QVERIFY(!store.createObject("", ts::makeDraft(ts::sceneWithObject(1, p), QRect(p.x, p.y, 96, 64))).ok);
        QVERIFY(!store.createObject("Nothing", ReferenceDraft{}).ok);
    }

    void multipleReferencesBelongToOneObject() {
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("refs");
        QString id;
        QString second_id;
        {
            const ReferenceStore store(root);
            const cv::Point p1(120, 80);
            const cv::Point p2(300, 220);
            const cv::Point p3(40, 350);
            id = store.createObject("CPA_Type_A", ts::makeDraft(ts::sceneWithObject(1, p1), QRect(p1.x, p1.y, 96, 64))).id;
            const StoreResult second = store.addReference(id, ts::makeDraft(ts::sceneWithObject(2, p2, 5.0), QRect(p2.x, p2.y, 96, 64)));
            QVERIFY2(second.ok, qPrintable(second.error));
            second_id = second.id;
            QVERIFY(store.addReference(id, ts::makeDraft(ts::sceneWithObject(3, p3, -5.0), QRect(p3.x, p3.y, 96, 64))).ok);
            QCOMPARE(store.list().objects.size(), size_t(1));  // no new object identity per example
        }
        const ReferenceStore reopened(root);
        ObjectDefinition definition = loadOk(reopened, id);
        QCOMPARE(definition.references.size(), size_t(3));
        QCOMPARE(definition.references[0].label, QString("Reference_001"));
        QCOMPARE(definition.references[1].label, QString("Reference_002"));
        QCOMPARE(definition.references[2].label, QString("Reference_003"));
        QCOMPARE(definition.references[1].id, second_id);
        QCOMPARE(definition.references[1].roi, cv::Rect(300, 220, 96, 64));
        QCOMPARE(reopened.list().objects[0].reference_count, 3);
        QVERIFY(reopened.loadImage(id, definition.references[2].source_file).cols == ts::kSceneWidth);

        // Deleting a reference keeps the parent; labels are never reused; the last one cannot be removed.
        QVERIFY(reopened.removeReference(id, second_id).ok);
        definition = loadOk(reopened, id);
        QCOMPARE(definition.references.size(), size_t(2));
        QVERIFY(!QFileInfo::exists(QDir(reopened.directoryFor(id)).filePath("references/" + second_id)));
        const cv::Point p4(400, 100);
        QVERIFY(reopened.addReference(id, ts::makeDraft(ts::sceneWithObject(4, p4), QRect(p4.x, p4.y, 96, 64))).ok);
        definition = loadOk(reopened, id);
        QCOMPARE(definition.references.back().label, QString("Reference_004"));
        QVERIFY(!reopened.removeReference(id, "11111111-1111-1111-1111-111111111111").ok);
        QVERIFY(reopened.removeReference(id, definition.references[0].id).ok);
        QVERIFY(reopened.removeReference(id, definition.references[1].id).ok);
        const StoreResult last = reopened.removeReference(id, definition.references[2].id);
        QVERIFY(!last.ok);
        QVERIFY2(last.error.contains("at least one"), qPrintable(last.error));
        QCOMPARE(loadOk(reopened, id).references.size(), size_t(1));
        QCOMPARE(reopened.list().objects.size(), size_t(1));
    }

    void statesAndExamplesPersistWithCorrectOwnership() {
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("refs");
        ts::TaughtDevice taught;
        {
            const ReferenceStore store(root);
            taught = ts::teachDevice(store);
        }
        const ReferenceStore reopened(root);
        const ObjectDefinition definition = loadOk(reopened, taught.object_id);
        QCOMPARE(definition.references.size(), size_t(3));
        QCOMPARE(definition.states.size(), size_t(2));
        QVERIFY(definition.has_state_roi);
        QCOMPARE(definition.state_roi, ts::kLatchInObject);  // stored relative to the object ROI
        const ObjectState* closed = findState(definition, taught.closed_state_id);
        const ObjectState* open = findState(definition, taught.open_state_id);
        QVERIFY(closed && open);
        QCOMPARE(closed->name, QString("CLOSED"));
        QCOMPARE(open->name, QString("OPEN"));
        QCOMPARE(closed->examples.size(), size_t(2));
        QCOMPARE(open->examples.size(), size_t(2));
        QCOMPARE(closed->examples[0].label, QString("CLOSED_001"));
        QCOMPARE(open->examples[1].label, QString("OPEN_002"));
        QCOMPARE(closed->examples[0].object_roi, cv::Rect(60, 60, 160, 100));
        QCOMPARE(closed->examples[0].state_roi, cv::Rect(160, 90, 36, 28));
        QCOMPARE(open->examples[0].crop.size(), ts::kLatchInObject.size());
        QCOMPARE(stateExampleCount(definition), 4);
        QCOMPARE(populatedStateCount(definition), 2);
        QCOMPARE(reopened.list().objects[0].state_example_count, 4);
        QVERIFY(stateRecognitionConfigured(definition));
        // The example images are stored next to the object and survive a reload.
        QVERIFY(!reopened.loadImage(taught.object_id, closed->examples[0].source_file).empty());
        // The states' examples never mix: the OPEN crop is not the CLOSED texture.
        QVERIFY(cv::norm(closed->examples[0].crop, open->examples[0].crop, cv::NORM_INF) > 0.0);
        // Closed examples were cut from closed devices, open ones from open devices.
        QVERIFY(cv::norm(closed->examples[0].crop, ts::latchTexture(true), cv::NORM_INF) == 0.0);
        QVERIFY(cv::norm(open->examples[0].crop, ts::latchTexture(false), cv::NORM_INF) == 0.0);
    }

    void stateManagementRules() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const QString& id = taught.object_id;

        QVERIFY(!store.addState(id, "closed").ok);  // duplicate names are not silently merged
        QVERIFY(!store.addState(id, "").ok);
        QVERIFY(!store.addState(id, "../bad").ok);
        QVERIFY(!store.addState("11111111-1111-1111-1111-111111111111", "OTHER").ok);
        const StoreResult extra = store.addState(id, "MISALIGNED");
        QVERIFY(extra.ok);  // states are not limited to OPEN/CLOSED

        // Examples are only accepted for an existing state of the same object.
        const cv::Point p(250, 150);
        const ObjectDefinition definition = loadOk(store, id);
        const auto draft = makeStateExampleDraft(definition, ts::sceneWithDevice(30, p, true), ts::deviceRoi(p), ts::latchRoi(p));
        QVERIFY(draft.ok);
        QVERIFY(!store.addStateExample(id, "11111111-1111-1111-1111-111111111111", draft.draft).ok);
        const StoreResult added = store.addStateExample(id, taught.closed_state_id, draft.draft);
        QVERIFY2(added.ok, qPrintable(added.error));
        QCOMPARE(findState(loadOk(store, id), taught.closed_state_id)->examples.size(), size_t(3));
        QCOMPARE(findState(loadOk(store, id), taught.open_state_id)->examples.size(), size_t(2));
        // A draft whose State ROI differs in size from the defined one is refused by the store as well.
        StateExampleDraft wrong = draft.draft;
        wrong.state_roi = cv::Rect(p.x + 100, p.y + 30, 40, 28);
        wrong.crop = wrong.source(wrong.state_roi).clone();
        QVERIFY(!store.addStateExample(id, taught.closed_state_id, wrong).ok);
        QVERIFY(!QDir(QDir(store.directoryFor(id)).filePath("states/" + taught.closed_state_id)).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).filter(".staging").size());

        // Removing one example keeps the others and the parent; removal of unknown ids fails.
        QVERIFY(!store.removeStateExample(id, taught.closed_state_id, "11111111-1111-1111-1111-111111111111").ok);
        QVERIFY(store.removeStateExample(id, taught.closed_state_id, added.id).ok);
        QCOMPARE(findState(loadOk(store, id), taught.closed_state_id)->examples.size(), size_t(2));
        QVERIFY(!QFileInfo::exists(QDir(store.directoryFor(id)).filePath("states/" + taught.closed_state_id + "/" + added.id)));

        // Resetting the State ROI deletes all examples but keeps the states and references.
        QVERIFY(store.resetStateRoi(id).ok);
        const ObjectDefinition reset = loadOk(store, id);
        QVERIFY(!reset.has_state_roi);
        QCOMPARE(stateExampleCount(reset), 0);
        QCOMPARE(reset.states.size(), size_t(3));
        QCOMPARE(reset.references.size(), size_t(3));
        // The next example defines a new, different State ROI.
        const QRect other(p.x + 20, p.y + 10, 50, 40);
        const auto redefined = makeStateExampleDraft(reset, ts::sceneWithDevice(30, p, true), ts::deviceRoi(p), other);
        QVERIFY(redefined.ok);
        QVERIFY(store.addStateExample(id, taught.closed_state_id, redefined.draft).ok);
        QCOMPARE(loadOk(store, id).state_roi, cv::Rect(20, 10, 50, 40));
        // Removing the last example clears the State ROI again; removing a state removes its files.
        const ObjectDefinition one = loadOk(store, id);
        QVERIFY(store.removeStateExample(id, taught.closed_state_id, findState(one, taught.closed_state_id)->examples[0].id).ok);
        QVERIFY(!loadOk(store, id).has_state_roi);
        QVERIFY(store.removeState(id, taught.open_state_id).ok);
        QVERIFY(!QFileInfo::exists(QDir(store.directoryFor(id)).filePath("states/" + taught.open_state_id)));
        QCOMPARE(loadOk(store, id).states.size(), size_t(2));
    }

    void configurationIsPersistedAndValidated() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        RecognitionConfig recognition = loadOk(store, taught.object_id).recognition;
        StateConfig state;
        recognition.match_threshold = 0.9;
        state.min_similarity = 0.7;
        state.min_separation = 0.1;
        state.search_margin_px = 6;
        QVERIFY(store.updateConfig(taught.object_id, recognition, state).ok);
        const ObjectDefinition reloaded = loadOk(ReferenceStore(store.rootDirectory()), taught.object_id);
        QCOMPARE(reloaded.recognition.match_threshold, 0.9);
        QCOMPARE(reloaded.state.min_similarity, 0.7);
        QCOMPARE(reloaded.state.min_separation, 0.1);
        QCOMPARE(reloaded.state.search_margin_px, 6);
        QVERIFY(reloaded.state.provisional);
        recognition.match_threshold = 0.0;
        QVERIFY(!store.updateConfig(taught.object_id, recognition, state).ok);
        recognition.match_threshold = 0.8;
        state.min_separation = 1.5;
        QVERIFY(!store.updateConfig(taught.object_id, recognition, state).ok);
        QCOMPARE(loadOk(store, taught.object_id).state.min_separation, 0.1);
    }

    void invalidFilesAreRejectedOnLoad() {
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("refs");
        const ReferenceStore store(root);
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const QString id = taught.object_id;
        const QDir folder(store.directoryFor(id));
        const ObjectDefinition definition = loadOk(store, id);
        const QByteArray good_json = ts::readAll(folder.filePath("reference.json"));
        QVERIFY(!good_json.isEmpty());

        QVERIFY(!store.load("not-a-uuid").ok);
        QVERIFY(!store.load("../" + id).ok);
        QVERIFY(!store.load("11111111-1111-1111-1111-111111111111").ok);

        const auto expect_rejected = [&](const QByteArray& json, const char* what) {
            QVERIFY2(ts::overwrite(folder.filePath("reference.json"), json), what);
            QVERIFY2(!store.load(id).ok, what);
        };
        expect_rejected("{ not json", "corrupted JSON");
        expect_rejected("{}", "empty JSON");
        QCOMPARE(store.list().problems.size(), 1);
        QVERIFY(store.list().objects.empty());
        QByteArray changed = good_json;
        changed.replace("\"schema_version\": 2", "\"schema_version\": 99");
        expect_rejected(changed, "unknown schema");
        changed = good_json;
        changed.replace("\"x\": 120", "\"x\": 9000");
        expect_rejected(changed, "ROI outside the image");
        changed = good_json;
        changed.replace("\"name\": \"CPA_Type_A\"", "\"name\": \"\"");
        expect_rejected(changed, "missing name");
        changed = good_json;
        changed.replace("references/" + definition.references[0].id.toUtf8() + "/crop.png", "../../escape.png");
        expect_rejected(changed, "path traversal");
        changed = good_json;
        changed.replace(definition.references[0].crop_hash.toUtf8(), QByteArray(64, '0'));
        expect_rejected(changed, "wrong checksum");
        QVERIFY(ts::overwrite(folder.filePath("reference.json"), good_json));
        QVERIFY(store.load(id).ok);  // the untouched metadata loads again
    }

    void damagedImageFilesAreRejectedOrReported() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const QString id = taught.object_id;
        const QDir folder(store.directoryFor(id));
        const ObjectDefinition definition = loadOk(store, id);
        const QString crop_path = folder.filePath(definition.references[0].crop_file);
        const QByteArray crop_bytes = ts::readAll(crop_path);
        QVERIFY(store.load(id).ok);

        QVERIFY(QFile::remove(crop_path));
        QVERIFY(!store.load(id).ok);
        QVERIFY(ts::overwrite(crop_path, "not a png"));
        QVERIFY(!store.load(id).ok);
        // A decodable crop that differs from the stored one is caught by its checksum.
        cv::Mat other = definition.references[0].crop.clone();
        cv::bitwise_not(other, other);
        QVERIFY(!ts::writePng(QFileInfo(crop_path).dir(), "crop.png", other).isEmpty());
        QVERIFY(!store.load(id).ok);
        QVERIFY(ts::overwrite(crop_path, crop_bytes));
        QVERIFY(store.load(id).ok);

        const QString source_path = folder.filePath(definition.references[1].source_file);
        const QByteArray source_bytes = ts::readAll(source_path);
        QVERIFY(ts::overwrite(source_path, "broken"));
        QVERIFY(!store.load(id).ok);
        QVERIFY(QFile::remove(source_path));
        QVERIFY(!store.load(id).ok);
        QVERIFY(ts::overwrite(source_path, source_bytes));
        QVERIFY(store.load(id).ok);

        // State example images.
        const StateExample& example = definition.states[0].examples[0];
        const QString state_crop = folder.filePath(example.crop_file);
        const QByteArray state_bytes = ts::readAll(state_crop);
        QVERIFY(QFile::remove(state_crop));
        QVERIFY(!store.load(id).ok);
        QVERIFY(ts::overwrite(state_crop, state_bytes));
        QVERIFY(store.load(id).ok);
        QVERIFY(store.loadImage(id, "../escape.png").empty());
        QString error;
        QVERIFY(store.loadImage(id, "references/missing/source.png", &error).empty());
        QVERIFY(!error.isEmpty());
    }

    void leftoverStagingFolderIsNotAnObject() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point p(120, 80);
        QVERIFY(store.createObject("CPA_Type_A", ts::makeDraft(ts::sceneWithObject(1, p), QRect(p.x, p.y, 96, 64))).ok);
        QVERIFY(QDir(store.rootDirectory()).mkpath(".staging-11111111-1111-1111-1111-111111111111"));
        const ObjectListing listing = store.list();
        QCOMPARE(listing.objects.size(), size_t(1));
        QVERIFY(listing.problems.isEmpty());
    }

    // ---- MVP 1 compatibility ------------------------------------------------------------------------

    void legacyMvp1ReferenceLoadsAndIsUpgradedOnFirstChange() {
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("refs");
        const QString id = "0dd7f2dc-768a-4b67-8a60-b5ecb21a05d8";
        const cv::Point p(120, 80);
        const cv::Mat scene = ts::sceneWithObject(1, p);
        ts::writeLegacyReference(root, id, "Serial_2", scene, cv::Rect(p.x, p.y, 96, 64), 0.9);

        const ReferenceStore store(root);
        const ObjectListing listing = store.list();
        QVERIFY2(listing.problems.isEmpty(), qPrintable(listing.problems.join("; ")));
        QCOMPARE(listing.objects.size(), size_t(1));
        ObjectDefinition definition = loadOk(store, id);
        QVERIFY(definition.loaded_from_legacy);
        QCOMPARE(definition.name, QString("Serial_2"));
        QCOMPARE(definition.recognition.match_threshold, 0.9);
        QCOMPARE(definition.references.size(), size_t(1));
        QCOMPARE(definition.references[0].label, QString("Reference_001"));
        QCOMPARE(definition.references[0].roi, cv::Rect(p.x, p.y, 96, 64));
        QVERIFY(isTeachingImage(definition, scene));
        const QString legacy_reference_id = definition.references[0].id;
        QCOMPARE(loadOk(store, id).references[0].id, legacy_reference_id);  // stable across loads

        // The old reference still recognises the object in a different image.
        const RecognitionResult legacy_use = recognizeTemplate(definition.references[0].crop, ts::sceneWithObject(2, {330, 250}), definition.recognition);
        QCOMPARE(legacy_use.status, RecognitionStatus::Match);
        QVERIFY(near(legacy_use.candidate, {330, 250}));

        // Nothing is rewritten by reading; the first change upgrades the metadata and keeps a backup.
        const QByteArray original_json = ts::readAll(QDir(store.directoryFor(id)).filePath("reference.json"));
        QVERIFY(!QFileInfo::exists(QDir(store.directoryFor(id)).filePath("reference.v1.json")));
        const cv::Point p2(300, 200);
        QVERIFY(store.addReference(id, ts::makeDraft(ts::sceneWithObject(2, p2), QRect(p2.x, p2.y, 96, 64), definition.recognition)).ok);
        QCOMPARE(ts::readAll(QDir(store.directoryFor(id)).filePath("reference.v1.json")), original_json);

        const ReferenceStore reopened(root);
        const ObjectDefinition upgraded = loadOk(reopened, id);
        QVERIFY(!upgraded.loaded_from_legacy);
        QCOMPARE(upgraded.schema_version, kReferenceSchemaVersion);
        QCOMPARE(upgraded.references.size(), size_t(2));
        QCOMPARE(upgraded.references[0].id, legacy_reference_id);
        QCOMPARE(upgraded.references[0].source_file, QString("source.png"));  // legacy files are not moved
        QCOMPARE(upgraded.references[1].label, QString("Reference_002"));
        QCOMPARE(upgraded.recognition.match_threshold, 0.9);
        // The legacy reference can later be deleted like any other, once another one exists.
        QVERIFY(reopened.removeReference(id, legacy_reference_id).ok);
        QVERIFY(!QFileInfo::exists(QDir(reopened.directoryFor(id)).filePath("source.png")));
        QCOMPARE(loadOk(reopened, id).references.size(), size_t(1));
    }

    void damagedLegacyReferencesAreStillRejected() {
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("refs");
        const cv::Point p(120, 80);
        const cv::Mat scene = ts::sceneWithObject(1, p);
        const QString id = "1e653422-5df2-4f74-9b2b-f06b3534e6a6";
        const QString folder = ts::writeLegacyReference(root, id, "Discipador", scene, cv::Rect(p.x, p.y, 96, 64));
        const ReferenceStore store(root);
        QVERIFY(store.load(id).ok);
        const QByteArray crop = ts::readAll(folder + "/crop.png");
        cv::Mat other = scene(cv::Rect(p.x, p.y, 96, 64)).clone();
        cv::bitwise_not(other, other);
        QVERIFY(!ts::writePng(QDir(folder), "crop.png", other).isEmpty());
        QVERIFY(!store.load(id).ok);  // crop no longer matches the source image ROI
        QVERIFY(ts::overwrite(folder + "/crop.png", crop));
        QVERIFY(QFile::remove(folder + "/source.png"));
        QVERIFY(!store.load(id).ok);
        QCOMPARE(store.list().problems.size(), 1);
    }

    void realInstallationDataLoadsAndMigratesOnACopy() {
        const QString source_root = qEnvironmentVariable("OVI_REAL_DATA_DIR");
        if (source_root.isEmpty()) {
            QSKIP("Set OVI_REAL_DATA_DIR to an existing object-references folder to run this check on a copy.");
        }
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("copy");
        QDir().mkpath(root);
        const QDir source(source_root);
        for (const QString& folder : source.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QDir().mkpath(QDir(root).filePath(folder));
            for (const QString& file : QDir(source.filePath(folder)).entryList(QDir::Files)) {
                QVERIFY(QFile::copy(source.filePath(folder + "/" + file), QDir(root).filePath(folder + "/" + file)));
            }
        }
        const ReferenceStore store(root);
        const ObjectListing listing = store.list();
        QVERIFY2(listing.problems.isEmpty(), qPrintable(listing.problems.join("; ")));
        QVERIFY(!listing.objects.empty());
        for (const ObjectSummary& summary : listing.objects) {
            const ObjectDefinition definition = loadOk(store, summary.id);
            const cv::Mat source_image = store.loadImage(summary.id, definition.references[0].source_file);
            QVERIFY(!source_image.empty());
            // An object is found where it was taught (this is not a generalisation test).
            const ObjectRecognitionResult found = recognizeObject(definition.references, source_image, definition.recognition);
            QVERIFY2(found.status == RecognitionStatus::Match || found.status == RecognitionStatus::Uncertain,
                     qPrintable(summary.name));
            QCOMPARE(found.candidate, definition.references[0].roi);
        }
        const ObjectSummary& first = listing.objects.front();
        const ObjectDefinition before = loadOk(store, first.id);
        QVERIFY(store.addState(first.id, "OPEN").ok);
        const ObjectDefinition after = loadOk(store, first.id);
        QCOMPARE(after.references.size(), before.references.size());
        QCOMPARE(after.references[0].roi, before.references[0].roi);
        QVERIFY(!after.loaded_from_legacy);
        QCOMPARE(after.states.size(), size_t(1));
    }

    // ---- single-template recognition (MVP 1 behaviour) -------------------------------------------------

    void translatedObjectIsLocated() {
        const cv::Mat crop = ts::makeDraft(ts::sceneWithObject(1, {120, 80}), QRect(120, 80, 96, 64)).crop;
        const cv::Point expected(310, 270);
        const RecognitionResult result =
            recognizeTemplate(crop, ts::sceneWithObject(2, expected, 12.0, 3.0), RecognitionConfig{});
        QCOMPARE(result.status, RecognitionStatus::Match);
        QVERIFY(near(result.candidate, expected));
        QVERIFY2(result.score > 0.9, qPrintable(QString::number(result.score)));
    }

    void unrelatedAndFlatImagesAreNotAccepted() {
        const cv::Mat crop = ts::makeDraft(ts::sceneWithObject(1, {120, 80}), QRect(120, 80, 96, 64)).crop;
        for (const cv::Mat& scene : {ts::unrelatedScene(), ts::backgroundScene(5), ts::backgroundScene(6)}) {
            const RecognitionResult result = recognizeTemplate(crop, scene, RecognitionConfig{});
            QCOMPARE(result.status, RecognitionStatus::NoMatch);
        }
        const RecognitionResult flat = recognizeTemplate(crop, cv::Mat(480, 640, CV_8UC3, cv::Scalar(100, 100, 100)), RecognitionConfig{});
        QCOMPARE(flat.status, RecognitionStatus::NoMatch);
        QVERIFY(!flat.has_candidate);
    }

    void recognitionReportsInvalidInput() {
        const cv::Mat scene = ts::sceneWithObject(2, {310, 270});
        const cv::Mat crop = ts::makeDraft(ts::sceneWithObject(1, {120, 80}), QRect(120, 80, 96, 64)).crop;
        QCOMPARE(recognizeTemplate(crop, cv::Mat(), {}).status, RecognitionStatus::Error);
        QCOMPARE(recognizeTemplate(cv::Mat(), scene, {}).status, RecognitionStatus::Error);
        QCOMPARE(recognizeTemplate(crop, scene(cv::Rect(0, 0, 50, 50)).clone(), {}).status, RecognitionStatus::Error);
        cv::Mat sixteen;
        scene.convertTo(sixteen, CV_16UC3);
        QCOMPARE(recognizeTemplate(crop, sixteen, {}).status, RecognitionStatus::Error);
        RecognitionConfig bad;
        bad.match_threshold = 0.0;
        QCOMPARE(recognizeTemplate(crop, scene, bad).status, RecognitionStatus::Error);
        bad = {};
        bad.method = "unknown";
        QCOMPARE(recognizeTemplate(crop, scene, bad).status, RecognitionStatus::Error);
    }

    // ---- multi-reference object recognition -----------------------------------------------------------

    void multipleReferencesLocateTheObjectAndNameTheResponsibleReference() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const ObjectDefinition definition = loadOk(store, taught.object_id);

        // Closed device at a new position on a new background: the closed references match best.
        const cv::Point expected(333, 222);
        const ObjectRecognitionResult closed =
            recognizeObject(definition.references, ts::sceneWithDevice(99, expected, true, 4.0, 2.0), definition.recognition);
        QCOMPARE(closed.status, RecognitionStatus::Match);
        QVERIFY2(near(closed.candidate, expected), qPrintable(QString("%1,%2").arg(closed.candidate.x).arg(closed.candidate.y)));
        QCOMPARE(closed.candidate.size(), ts::kDeviceSize);
        QVERIFY(closed.reference_label == "Reference_001" || closed.reference_label == "Reference_003");
        QVERIFY(!closed.reference_id.isEmpty());
        QCOMPARE(closed.per_reference.size(), size_t(3));
        QCOMPARE(closed.evaluated_references, 3);
        QVERIFY(closed.supporting_references >= 2);
        // One physical object, not one box per reference: any other peak is a weak background peak.
        QVERIFY(!closed.has_competitor || closed.competitor_score < definition.recognition.match_threshold);
        // The raw score of the responsible reference is reported unchanged, not averaged.
        double best = -2.0;
        for (const ReferenceScore& entry : closed.per_reference) {
            best = std::max(best, entry.score);
        }
        QCOMPARE(closed.score, best);

        // An open device is best explained by the open reference.
        const ObjectRecognitionResult open =
            recognizeObject(definition.references, ts::sceneWithDevice(98, {80, 120}, false, -4.0), definition.recognition);
        QCOMPARE(open.status, RecognitionStatus::Match);
        QCOMPARE(open.reference_label, QString("Reference_002"));
        QVERIFY(near(open.candidate, {80, 120}));
    }

    void overlappingCandidatesOfDifferentTemplateSizesAreConsolidated() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point p1(120, 80);
        const cv::Point p2(300, 200);
        // A tight reference and a loose one (a few extra border pixels) of the same object.
        const QString id = store.createObject("Dev", ts::makeDraft(ts::sceneWithDevice(1, p1, true), ts::deviceRoi(p1))).id;
        QVERIFY(store.addReference(id, ts::makeDraft(ts::sceneWithDevice(2, p2, true), ts::deviceRoi(p2).adjusted(-6, -4, 6, 4))).ok);
        const ObjectDefinition definition = loadOk(store, id);
        QVERIFY(definition.references[0].crop.size() != definition.references[1].crop.size());

        const cv::Point expected(250, 150);
        const ObjectRecognitionResult result =
            recognizeObject(definition.references, ts::sceneWithDevice(5, expected, true), definition.recognition);
        QCOMPARE(result.status, RecognitionStatus::Match);
        QVERIFY(!result.has_competitor || result.competitor_score < definition.recognition.match_threshold);
        QCOMPARE(result.supporting_references, 2);
        // Both references report the same object even though their windows differ in size and origin.
        QVERIFY(rectOverlap(result.per_reference[0].rect, result.per_reference[1].rect) >= kSameObjectOverlap);
        QVERIFY(rectOverlap(cv::Rect(1, 1, 10, 10), cv::Rect(1, 1, 10, 10)) == 1.0);
        QVERIFY(rectOverlap(cv::Rect(0, 0, 10, 10), cv::Rect(50, 50, 10, 10)) == 0.0);
    }

    void competingMatchesAtDistinctLocationsAreUncertain() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const ObjectDefinition definition = loadOk(store, taught.object_id);
        cv::Mat scene = ts::backgroundScene(3);
        ts::makeDevice(true).copyTo(scene(cv::Rect(60, 60, 160, 100)));
        ts::makeDevice(true).copyTo(scene(cv::Rect(400, 300, 160, 100)));
        const ObjectRecognitionResult result = recognizeObject(definition.references, scene, definition.recognition);
        QCOMPARE(result.status, RecognitionStatus::Uncertain);
        QVERIFY(result.has_competitor);
        QVERIFY(rectOverlap(result.candidate, result.competitor) < kSameObjectOverlap);
        QVERIFY(result.competitor_score >= definition.recognition.match_threshold);
        // No state is guessed when the object itself is ambiguous.
        const StateResult state = evaluateState(definition, result, scene);
        QCOMPARE(state.status, StateStatus::Unknown);
        QVERIFY(state.scores.empty());
        QVERIFY(!state.object_located);
    }

    void differentReferencesPointingAtDifferentPlacesAreAmbiguous() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point a(120, 80);
        const cv::Point b(300, 200);
        const cv::Mat scene_a = ts::sceneWithObject(1, a);
        cv::Mat scene_b = ts::backgroundScene(2);
        const cv::Mat other_object = ts::toBgr(ts::blurredNoise(ts::kObjectSize, 555, 1.5, 200.0));
        other_object.copyTo(scene_b(cv::Rect(b, ts::kObjectSize)));
        const QString id = store.createObject("Mixed", ts::makeDraft(scene_a, QRect(a.x, a.y, 96, 64))).id;
        QVERIFY(store.addReference(id, ts::makeDraft(scene_b, QRect(b.x, b.y, 96, 64))).ok);
        const ObjectDefinition definition = loadOk(store, id);

        cv::Mat scene = ts::backgroundScene(7);
        ts::makeObject().copyTo(scene(cv::Rect(40, 40, 96, 64)));
        other_object.copyTo(scene(cv::Rect(400, 300, 96, 64)));
        const ObjectRecognitionResult result = recognizeObject(definition.references, scene, definition.recognition);
        QCOMPARE(result.status, RecognitionStatus::Uncertain);
        QVERIFY(result.has_competitor);
        QVERIFY(result.reference_label != result.competitor_reference_label);
    }

    void objectRecognitionHandlesNoMatchAndErrors() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const ObjectDefinition definition = loadOk(store, taught.object_id);

        const ObjectRecognitionResult unrelated = recognizeObject(definition.references, ts::unrelatedScene(), definition.recognition);
        QCOMPARE(unrelated.status, RecognitionStatus::NoMatch);
        QVERIFY(unrelated.score < definition.recognition.match_threshold);
        QCOMPARE(recognizeObject({}, ts::unrelatedScene(), definition.recognition).status, RecognitionStatus::Error);
        QCOMPARE(recognizeObject(definition.references, cv::Mat(), definition.recognition).status, RecognitionStatus::Error);
        RecognitionConfig bad = definition.recognition;
        bad.match_threshold = 2.0;
        QCOMPARE(recognizeObject(definition.references, ts::unrelatedScene(), bad).status, RecognitionStatus::Error);

        // A reference larger than the search image is skipped, the others still work.
        std::vector<ReferenceExample> references = definition.references;
        ReferenceExample huge = references[0];
        huge.label = "Huge";
        huge.crop = ts::toBgr(ts::blurredNoise({700, 500}, 3, 3.0, 200.0));
        references.push_back(huge);
        const ObjectRecognitionResult mixed =
            recognizeObject(references, ts::sceneWithDevice(99, {333, 222}, true), definition.recognition);
        QCOMPARE(mixed.status, RecognitionStatus::Match);
        QCOMPARE(mixed.evaluated_references, 3);
        QVERIFY(!mixed.per_reference.back().evaluated);
        QVERIFY(!mixed.per_reference.back().note.empty());
        QCOMPARE(recognizeObject({huge}, ts::unrelatedScene(), definition.recognition).status, RecognitionStatus::Error);
    }

    // ---- state recognition ------------------------------------------------------------------------------

    void stateIsChosenFromControlledExamples() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const ObjectDefinition definition = loadOk(store, taught.object_id);

        // Different images, positions, lighting and background than any teaching image.
        const cv::Point closed_at(333, 222);
        const cv::Mat closed_scene = ts::sceneWithDevice(99, closed_at, true, 5.0, 2.0);
        const ObjectRecognitionResult closed_object = recognizeObject(definition.references, closed_scene, definition.recognition);
        const StateResult closed = evaluateState(definition, closed_object, closed_scene);
        QCOMPARE(closed.status, StateStatus::Recognized);
        QCOMPARE(closed.state_name, QString("CLOSED"));
        QCOMPARE(closed.state_id, taught.closed_state_id);
        QCOMPARE(closed.scores.size(), size_t(2));
        QCOMPARE(closed.scores.front().state_name, QString("CLOSED"));
        QVERIFY2(stateScore(closed, "CLOSED") > 0.9, qPrintable(QString::number(stateScore(closed, "CLOSED"))));
        QVERIFY2(stateScore(closed, "OPEN") < 0.7, qPrintable(QString::number(stateScore(closed, "OPEN"))));
        QVERIFY(closed.separation > 0.2);
        // The State ROI is the taught ROI mapped by translation to the detected object.
        QCOMPARE(closed.roi_in_scene, cv::Rect(closed_object.candidate.x + 100, closed_object.candidate.y + 30, 36, 28));
        QVERIFY(near(closed.roi_in_scene, {closed_at.x + 100, closed_at.y + 30}));
        QVERIFY(closed.search_window.area() > closed.roi_in_scene.area());
        qInfo() << "closed scores" << stateScore(closed, "CLOSED") << stateScore(closed, "OPEN");

        const cv::Point open_at(80, 300);
        const cv::Mat open_scene = ts::sceneWithDevice(98, open_at, false, -5.0, 2.0);
        const ObjectRecognitionResult open_object = recognizeObject(definition.references, open_scene, definition.recognition);
        const StateResult open = evaluateState(definition, open_object, open_scene);
        QCOMPARE(open.status, StateStatus::Recognized);
        QCOMPARE(open.state_name, QString("OPEN"));
        QVERIFY(stateScore(open, "OPEN") > 0.9);
        QVERIFY(stateScore(open, "CLOSED") < 0.7);
        qInfo() << "open scores" << stateScore(open, "OPEN") << stateScore(open, "CLOSED");
    }

    void smallManualFramingErrorsInStateExamplesAreTolerated() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point p(120, 80);
        // The reference was also drawn a few pixels off the device, so the located frame is shifted by (5, 4)
        // relative to the frame the State ROI was taught in; the alignment window absorbs it.
        const QString id = store.createObject("Dev", ts::makeDraft(ts::sceneWithDevice(1, p, true), ts::deviceRoi(p).translated(5, 4))).id;
        const QString closed = store.addState(id, "CLOSED").id;
        const QString open = store.addState(id, "OPEN").id;
        const auto teach = [&](const QString& state, bool is_closed, cv::Point at, cv::Point framing_error) {
            const ObjectDefinition definition = loadOk(store, id);
            // The engineer drew the object ROI a few pixels off; the State ROI follows that framing.
            const QRect object_roi = ts::deviceRoi(at).translated(framing_error.x, framing_error.y);
            const QRect state_roi = ts::latchRoi(at);
            const auto draft = makeStateExampleDraft(definition, ts::sceneWithDevice(40 + at.x, at, is_closed), object_roi, state_roi);
            QVERIFY2(draft.ok, qPrintable(draft.error));
            QVERIFY(store.addStateExample(id, state, draft.draft).ok);
        };
        teach(closed, true, {60, 60}, {0, 0});
        teach(closed, true, {350, 250}, {4, -3});
        teach(open, false, {200, 100}, {0, 0});
        teach(open, false, {100, 280}, {-3, 4});
        const ObjectDefinition definition = loadOk(store, id);
        const cv::Mat scene = ts::sceneWithDevice(99, {300, 200}, false);
        const ObjectRecognitionResult object = recognizeObject(definition.references, scene, definition.recognition);
        QCOMPARE(object.status, RecognitionStatus::Match);
        const StateResult state = evaluateState(definition, object, scene);
        QCOMPARE(state.status, StateStatus::Recognized);
        QCOMPARE(state.state_name, QString("OPEN"));
    }

    void stateIsUnknownWhenScoresAreTooSimilar() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        ObjectDefinition definition = loadOk(store, taught.object_id);

        // The latch region holds an equal mix of both state appearances.
        cv::Mat blend;
        cv::addWeighted(ts::latchTexture(true), 0.5, ts::latchTexture(false), 0.5, 0.0, blend);
        const cv::Mat scene = ts::sceneWithDevice(97, {250, 180}, true, 0.0, 0.0, &blend);
        const ObjectRecognitionResult object = recognizeObject(definition.references, scene, definition.recognition);
        QCOMPARE(object.status, RecognitionStatus::Match);

        definition.state.min_similarity = 0.3;  // isolate the separation rule
        definition.state.min_separation = 0.2;
        const StateResult ambiguous = evaluateState(definition, object, scene);
        QCOMPARE(ambiguous.status, StateStatus::Unknown);
        QVERIFY(ambiguous.state_name.isEmpty());
        QVERIFY2(QString::fromStdString(ambiguous.message).contains("too similar"), ambiguous.message.c_str());
        QVERIFY(ambiguous.separation < 0.2);
        QCOMPARE(ambiguous.scores.size(), size_t(2));  // both scores are still reported for diagnostics
        qInfo() << "blend scores" << ambiguous.scores[0].score << ambiguous.scores[1].score;

        // With the default (stricter) similarity floor the mixed region is rejected as well.
        const StateResult strict = evaluateState(loadOk(store, taught.object_id), object, scene);
        QCOMPARE(strict.status, StateStatus::Unknown);

        // Illustrative decision table: only a clear winner above the floor is reported.
        definition.state.min_similarity = 0.8;
        definition.state.min_separation = 0.05;
        const cv::Mat clear_scene = ts::sceneWithDevice(96, {250, 180}, true);
        const ObjectRecognitionResult clear_object = recognizeObject(definition.references, clear_scene, definition.recognition);
        QCOMPARE(evaluateState(definition, clear_object, clear_scene).status, StateStatus::Recognized);
        definition.state.min_separation = 0.95;  // an unreachable separation turns a clear winner into UNKNOWN
        QCOMPARE(evaluateState(definition, clear_object, clear_scene).status, StateStatus::Unknown);
    }

    void stateIsUnknownWhenSimilarityIsTooLow() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const ObjectDefinition definition = loadOk(store, taught.object_id);
        // The latch is covered by something that matches neither state (occlusion).
        const cv::Mat occluder = ts::toBgr(ts::blurredNoise(ts::kLatchInObject.size(), 31337, 1.2, 220.0));
        const cv::Mat scene = ts::sceneWithDevice(95, {250, 180}, true, 0.0, 0.0, &occluder);
        const ObjectRecognitionResult object = recognizeObject(definition.references, scene, definition.recognition);
        QCOMPARE(object.status, RecognitionStatus::Match);
        const StateResult state = evaluateState(definition, object, scene);
        QCOMPARE(state.status, StateStatus::Unknown);
        QVERIFY2(QString::fromStdString(state.message).contains("below"), state.message.c_str());
        QVERIFY(stateScore(state, "CLOSED") < definition.state.min_similarity);
    }

    void stateIsUnknownWhenTheObjectIsNotLocated() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const ObjectDefinition definition = loadOk(store, taught.object_id);
        const cv::Mat scene = ts::unrelatedScene();
        const ObjectRecognitionResult object = recognizeObject(definition.references, scene, definition.recognition);
        QCOMPARE(object.status, RecognitionStatus::NoMatch);
        const StateResult state = evaluateState(definition, object, scene);
        QCOMPARE(state.status, StateStatus::Unknown);
        QVERIFY(!state.object_located);
        QVERIFY(!state.has_roi);
        QVERIFY(state.scores.empty());  // nothing was compared
        QVERIFY(QString::fromStdString(state.message).contains("not located"));
        ObjectRecognitionResult failed;  // status ERROR
        QCOMPARE(evaluateState(definition, failed, scene).status, StateStatus::Unknown);
    }

    void stateRoiThatCannotBeAlignedIsNotCompared() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        ObjectDefinition definition = loadOk(store, taught.object_id);
        const cv::Mat scene = ts::sceneWithDevice(99, {333, 222}, true);
        ObjectRecognitionResult object = recognizeObject(definition.references, scene, definition.recognition);
        QCOMPARE(object.status, RecognitionStatus::Match);
        object.candidate = cv::Rect(560, 400, 160, 100);  // mapped State ROI would leave the image
        const StateResult outside = evaluateState(definition, object, scene);
        QCOMPARE(outside.status, StateStatus::Unknown);
        QVERIFY(outside.has_roi);
        QVERIFY(outside.scores.empty());
        QVERIFY(QString::fromStdString(outside.message).contains("outside the image"));
    }

    void stateRecognitionReportsConfigurationAndInputErrors() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point p(120, 80);
        const QString id = store.createObject("Dev", ts::makeDraft(ts::sceneWithDevice(1, p, true), ts::deviceRoi(p))).id;
        const QString closed = store.addState(id, "CLOSED").id;
        store.addState(id, "OPEN");
        const ObjectDefinition empty = loadOk(store, id);
        QVERIFY(!stateRecognitionConfigured(empty));
        const cv::Mat scene = ts::sceneWithDevice(99, {333, 222}, true);
        const ObjectRecognitionResult object = recognizeObject(empty.references, scene, empty.recognition);
        QCOMPARE(object.status, RecognitionStatus::Match);
        QCOMPARE(evaluateState(empty, object, scene).status, StateStatus::Error);  // no examples at all

        const auto draft = makeStateExampleDraft(empty, ts::sceneWithDevice(1, p, true), ts::deviceRoi(p), ts::latchRoi(p));
        QVERIFY(store.addStateExample(id, closed, draft.draft).ok);
        const ObjectDefinition one_state = loadOk(store, id);
        QVERIFY(!stateRecognitionConfigured(one_state));  // a single state cannot be distinguished
        QCOMPARE(evaluateState(one_state, object, scene).status, StateStatus::Error);

        const ts::TaughtDevice taught = ts::teachDevice(store, "Full");
        const ObjectDefinition full = loadOk(store, taught.object_id);
        const ObjectRecognitionResult full_object = recognizeObject(full.references, scene, full.recognition);
        QCOMPARE(evaluateState(full, full_object, cv::Mat()).status, StateStatus::Error);
        cv::Mat sixteen;
        scene.convertTo(sixteen, CV_16UC3);
        QCOMPARE(evaluateState(full, full_object, sixteen).status, StateStatus::Error);
    }
};

QTEST_GUILESS_MAIN(TeachingTests)
#include "teaching_tests.moc"

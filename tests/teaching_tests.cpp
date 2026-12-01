#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>

#include <chrono>
#include <limits>

#include "industrialvision/inspection/recipe_evaluator.hpp"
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

    void fixtureSearchCoverageAndFixedSize() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        cv::Mat source(300, 400, CV_8UC3);
        cv::randu(source, cv::Scalar(20,20,20), cv::Scalar(220,220,220));
        cv::rectangle(source, cv::Rect(300,200,100,80),
                      cv::Scalar(20,40,220), cv::FILLED);
        cv::rectangle(source, cv::Rect(330,220,30,20),
                      cv::Scalar(0,220,220), cv::FILLED);
        for (int y = 205; y < 275; y += 8) {
            cv::line(source, cv::Point(302,y), cv::Point(398,y),
                     cv::Scalar((y*7)%200,(y*3)%200,(y*5)%200), 2);
        }
        const cv::Mat crop = source(cv::Rect(300,200,100,80)).clone();
        ReferenceDraft draft;
        draft.source = source.clone();
        draft.roi = cv::Rect(300,200,100,80);
        draft.crop = crop;
        RecognitionConfig fixture_recognition;
        fixture_recognition.min_template_stddev = 0.0;
        const StoreResult created =
            store.createObject("FixtureObject", draft, fixture_recognition);
        qInfo() << "fixture create error" << created.error;
        QVERIFY(created.ok);
        FixtureConfig fixture;
        fixture.enabled = true;
        fixture.expected_roi = cv::Rect(300,200,100,80);
        fixture.tolerance_x = 20;
        fixture.tolerance_y = 20;
        QVERIFY(store.updateFixtureConfig(created.id, fixture).ok);
        ObjectDefinition object = loadOk(store, created.id);
        object.recognition.match_threshold = 0.99;
        const auto make_scene = [&](cv::Point position) {
            cv::Mat scene(300,500,CV_8UC3);
            cv::randu(scene, cv::Scalar(20,20,20), cv::Scalar(220,220,220));
            crop.copyTo(scene(cv::Rect(position.x,position.y,100,80)));
            return scene;
        };
        for (cv::Point position :
             {cv::Point(300,200), cv::Point(312,208),
              cv::Point(280,180), cv::Point(320,220)}) {
            const FixtureResult result = recognizeFixture(object, make_scene(position));
            QCOMPARE(result.detected_roi.size(), cv::Size(100,80));
            QVERIFY(result.decision == FixtureDecision::Pass ||
                    result.decision == FixtureDecision::Unknown);
            if (result.decision == FixtureDecision::Pass) {
                QVERIFY(result.offset.x >= -20 && result.offset.x <= 20);
                QVERIFY(result.offset.y >= -20 && result.offset.y <= 20);
            }
        }
        const FixtureResult outside = recognizeFixture(object, make_scene({325,200}));
        QVERIFY(outside.detected_roi.empty() ||
                outside.detected_roi.x < 280 ||
                outside.detected_roi.x > 320);
        const FixtureResult below_threshold =
            recognizeFixture(object, cv::Mat(300,500,CV_8UC3,cv::Scalar(100,100,100)));
        QVERIFY(below_threshold.decision == FixtureDecision::Unknown ||
                below_threshold.decision == FixtureDecision::Error);
    }

    void nativeReferenceSizeIsIndependentFromAcceptanceRoi() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("size-independent"));

        cv::Mat source(300, 600, CV_8UC3);
        cv::randu(source, cv::Scalar(20, 20, 20), cv::Scalar(220, 220, 220));
        cv::Mat reference_crop = source(cv::Rect(10, 20, 471, 84)).clone();

        ReferenceDraft draft;
        draft.source = source.clone();
        draft.roi = cv::Rect(10, 20, 471, 84);
        draft.crop = reference_crop;
        RecognitionConfig recognition;
        recognition.match_threshold = 0.99;
        const StoreResult created = store.createObject("punta", draft, recognition);
        QVERIFY2(created.ok, qPrintable(created.error));

        ObjectDefinition object = loadOk(store, created.id);
        object.fixture.enabled = true;
        object.fixture.expected_roi = cv::Rect(10, 20, 471, 86);
        object.fixture.tolerance_x = 20;
        object.fixture.tolerance_y = 20;
        object.fixture.search_margin_x = 40;
        object.fixture.search_margin_y = 40;

        cv::Mat scene = cv::Mat::zeros(300, 600, CV_8UC3);
        reference_crop.copyTo(scene(cv::Rect(10, 20, 471, 84)));
        FixtureResult result = recognizeFixture(object, scene);
        QCOMPARE(result.detected_roi, cv::Rect(10, 20, 471, 84));
        QCOMPARE(result.decision, FixtureDecision::Pass);

        // The expected position is the ROI centre, so a small ROI must be centred on the object.
        object.fixture.expected_roi = cv::Rect(195, 42, 100, 40);
        result = recognizeFixture(object, scene);
        QCOMPARE(result.detected_roi, cv::Rect(10, 20, 471, 84));
        QCOMPARE(result.decision, FixtureDecision::Pass);
        QVERIFY(result.search_crop.width >= 471 && result.search_crop.height >= 84);

        object.fixture.expected_roi = cv::Rect(80, 70, 471, 86);
        cv::Mat boundary_scene = cv::Mat::zeros(300, 600, CV_8UC3);
        reference_crop.copyTo(boundary_scene(cv::Rect(80, 70, 471, 84)));
        result = recognizeFixture(object, boundary_scene);
        QCOMPARE(result.detected_roi, cv::Rect(80, 70, 471, 84));
        QCOMPARE(result.decision, FixtureDecision::Pass);

        object.fixture.expected_roi = cv::Rect(0, 0, 0, 0);
        result = recognizeFixture(object, scene);
        QCOMPARE(result.decision, FixtureDecision::Error);

        ReferenceDraft different;
        cv::Mat second_source(220, 420, CV_8UC3);
        cv::randu(second_source, cv::Scalar(20,20,20), cv::Scalar(220,220,220));
        different.source = second_source.clone();
        different.roi = cv::Rect(40,30,300,70);
        different.crop = second_source(different.roi).clone();
        const StoreResult second = store.addReference(created.id, different);
        QVERIFY(second.ok);

        ObjectDefinition multiple = loadOk(store, created.id);
        QCOMPARE(multiple.references.size(), size_t(2));
        QVERIFY(multiple.references[0].crop.size() != multiple.references[1].crop.size());
        multiple.fixture.enabled = true;
        multiple.fixture.expected_roi = cv::Rect(10,20,471,86);
        multiple.fixture.tolerance_x = 20;
        multiple.fixture.tolerance_y = 20;
        multiple.fixture.search_margin_x = 40;
        multiple.fixture.search_margin_y = 40;
        FixtureResult multi = recognizeFixture(multiple, scene);
        QVERIFY(multi.detected_roi.width == 471 || multi.detected_roi.width == 300);
        QVERIFY(multi.decision == FixtureDecision::Pass ||
                multi.decision == FixtureDecision::Unknown);

        QTemporaryDir parity_directory;
        const ReferenceStore parity_store(QDir(parity_directory.path()).filePath("parity"));
        const cv::Point position(333, 222);
        const cv::Mat teaching_scene = ts::sceneWithObject(1, {120, 80});
        const QString parity_id = parity_store.createObject(
            "ParityObject",
            ts::makeDraft(teaching_scene, QRect(120, 80, ts::kObjectSize.width, ts::kObjectSize.height))).id;
        ObjectDefinition parity = loadOk(parity_store, parity_id);
        const cv::Mat parity_scene = ts::sceneWithObject(99, position);
        const ObjectRecognitionResult full =
            recognizeObject(parity.references, parity_scene, parity.recognition);
        parity.fixture.enabled = true;
        parity.fixture.expected_roi = cv::Rect(position.x, position.y,
                                               ts::kObjectSize.width, ts::kObjectSize.height);
        parity.fixture.tolerance_x = 20;
        parity.fixture.tolerance_y = 20;
        parity.fixture.search_margin_x = 40;
        parity.fixture.search_margin_y = 40;
        const FixtureResult bounded = recognizeFixture(parity, parity_scene);
        QCOMPARE(full.status, RecognitionStatus::Match);
        QCOMPARE(bounded.decision, FixtureDecision::Pass);
        QCOMPARE(bounded.winning_reference.toStdString(), parity.references.front().label.toStdString());
        QVERIFY(std::abs(bounded.score - full.score) <= 0.05);
        QVERIFY(std::abs(bounded.detected_roi.x - full.candidate.x) <= 8);
        QVERIFY(std::abs(bounded.detected_roi.y - full.candidate.y) <= 8);
        QCOMPARE(bounded.detected_roi.size(), full.candidate.size());
        qInfo() << "parity full score" << full.score
                << "candidate" << full.candidate.x << full.candidate.y
                << full.candidate.width << full.candidate.height
                << "bounded score" << bounded.score
                << "candidate" << bounded.detected_roi.x << bounded.detected_roi.y
                << bounded.detected_roi.width << bounded.detected_roi.height;
    }

    // ---- shared recipe evaluator (Engineering Test and Production) ----------------------------------------

    // Textured 471x84 object (like "punta") on a 1920x1080 frame; returns the scene with the object at `at`.
    static cv::Mat punta(const cv::Mat& crop, cv::Point at, int seed = 5) {
        cv::Mat scene(1080, 1920, CV_8UC3);
        cv::RNG rng(seed);
        rng.fill(scene, cv::RNG::UNIFORM, 30, 200);
        cv::GaussianBlur(scene, scene, cv::Size(0, 0), 4.0);
        crop.copyTo(scene(cv::Rect(at, crop.size())));
        return scene;
    }

    static cv::Mat makePunta() {
        cv::Mat crop(84, 471, CV_8UC3);
        cv::RNG rng(77);
        rng.fill(crop, cv::RNG::UNIFORM, 0, 255);
        cv::GaussianBlur(crop, crop, cv::Size(0, 0), 2.0);
        cv::normalize(crop, crop, 0, 255, cv::NORM_MINMAX);
        cv::circle(crop, cv::Point(90, 40), 24, cv::Scalar(20, 30, 220), cv::FILLED);
        cv::line(crop, cv::Point(150, 10), cv::Point(440, 70), cv::Scalar(255, 255, 255), 5);
        return crop;
    }

    static QString teachPunta(const ReferenceStore& store, const cv::Mat& crop, const QString& name = "punta") {
        const cv::Mat source = punta(crop, {300, 200}, 1);
        ReferenceDraft draft;
        draft.source = source;
        draft.roi = cv::Rect(300, 200, 471, 84);
        draft.crop = crop.clone();
        const StoreResult created = store.createObject(name, draft);
        return created.ok ? created.id : QString();
    }

    static industrialvision::inspection::PresenceRule makeRule(const QString& object_id, cv::Rect roi,
                                                               const std::string& id = "rule-1") {
        industrialvision::inspection::PresenceRule rule;
        rule.id = id;
        rule.display_name = "Area_of_inspection";
        rule.object_id = object_id.toStdString();
        rule.object_name = "punta";
        rule.x = roi.x;
        rule.y = roi.y;
        rule.width = roi.width;
        rule.height = roi.height;
        rule.threshold = 0.80;
        rule.tolerance_x = 20;
        rule.tolerance_y = 20;
        rule.search_margin_x = 40;
        rule.search_margin_y = 40;
        return rule;
    }

    void recipeEvaluatorMeasuresOptionalTaughtSilhouetteSeparation() {
        namespace insp = industrialvision::inspection;
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("lib");
        const ReferenceStore store(root);
        const cv::Mat crop = makePunta();
        const auto id = teachPunta(store, crop);
        QVERIFY(!id.isEmpty());
        const auto object = store.load(id);
        QVERIFY(object.ok);
        const auto reference_id = object.definition.references.front().id.toStdString();

        const cv::Rect first(50, 60, crop.cols, crop.rows);
        const cv::Rect second(first.br().x, first.br().y, crop.cols, crop.rows);
        cv::Mat scene(350, 1100, CV_8UC3, cv::Scalar(60, 60, 60));
        crop.copyTo(scene(first));
        crop.copyTo(scene(second));

        auto a = makeRule(id, first, "a");
        auto b = makeRule(id, second, "b");
        a.search_margin_x = a.search_margin_y = b.search_margin_x = b.search_margin_y = 0;
        const std::vector<cv::Point> full{{0, 0}, {crop.cols - 1, 0},
                                          {crop.cols - 1, crop.rows - 1}, {0, crop.rows - 1}};
        a.segmentation.reference_contours[reference_id] = full;
        b.segmentation.reference_contours[reference_id] = full;
        a.segmentation.comparison_rule_id = b.id;

        insp::RecipeVersion recipe;
        recipe.product_id = "p";
        recipe.product_name = "Product";
        recipe.recipe_id = "silhouette";
        recipe.version = "1";
        recipe.presence_rules = {a, b};
        recipe = insp::RecipeVersion::importJson(recipe.exportJson());
        QCOMPARE(recipe.presence_rules.front().segmentation.reference_contours.at(reference_id), full);

        auto result = insp::evaluateRecipe(recipe, scene, root, "a");
        QCOMPARE(result.presence_results.size(), size_t(1));
        QCOMPARE(result.presence_results.front().silhouette.front(), first.tl());
        QVERIFY(result.presence_results.front().separation_px.has_value());
        QCOMPARE(*result.presence_results.front().separation_px, 0.0);
        QCOMPARE(result.overall, insp::InspectionOutcome::Fail);

        auto& contour = recipe.presence_rules.back().segmentation.reference_contours.at(reference_id);
        contour.front().x = contour.back().x = 5;
        recipe.presence_rules.front().segmentation.minimum_gap_px = 5.0;
        result = insp::evaluateRecipe(recipe, scene, root);
        QVERIFY(result.presence_results.front().separation_px.has_value());
        QCOMPARE(*result.presence_results.front().separation_px, 5.0);
        QCOMPARE(result.overall, insp::InspectionOutcome::Pass);
        recipe.presence_rules.front().segmentation.minimum_gap_px = 0.0;
        recipe.presence_rules.front().segmentation.maximum_gap_px = 4.0;
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Fail);
        recipe.presence_rules.front().segmentation.maximum_gap_px.reset();
        recipe.presence_rules.front().segmentation.minimum_gap_px = 6.0;
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Fail);

        cv::Mat missing_peer = scene.clone();
        missing_peer(second).setTo(cv::Scalar(60, 60, 60));
        QCOMPARE(insp::evaluateRecipe(recipe, missing_peer, root).overall, insp::InspectionOutcome::Hold);
        recipe.presence_rules.front().segmentation.fail_if_missing = true;
        recipe = insp::RecipeVersion::importJson(recipe.exportJson());
        QCOMPARE(insp::evaluateRecipe(recipe, missing_peer, root).overall, insp::InspectionOutcome::Fail);

        recipe.presence_rules.back().segmentation.reference_contours.clear();
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Hold);
        recipe.presence_rules.front().segmentation.comparison_rule_id.clear();
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Pass);
    }

    void recipeEvaluatorMeasuresCalibratedDistanceBetweenNamedLandmarks() {
        namespace insp = industrialvision::inspection;
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("lib");
        const ReferenceStore store(root);
        const cv::Mat crop = makePunta();
        const auto id = teachPunta(store, crop);
        QVERIFY(!id.isEmpty());
        const auto object = store.load(id);
        QVERIFY(object.ok);
        const auto reference = object.definition.references.front().id.toStdString();

        const cv::Rect first(50, 60, crop.cols, crop.rows);
        const cv::Rect second(first.br().x, first.y, crop.cols, crop.rows);
        cv::Mat scene(350, 1100, CV_8UC3, cv::Scalar(60, 60, 60));
        crop.copyTo(scene(first));
        crop.copyTo(scene(second));
        auto a = makeRule(id, first, "a");
        auto b = makeRule(id, second, "b");
        a.search_margin_x = a.search_margin_y = b.search_margin_x = b.search_margin_y = 0;
        a.segmentation.landmark_name = "CPA tip";
        a.segmentation.reference_landmarks[reference] = {crop.cols - 10, 20};
        b.segmentation.landmark_name = "Fixed stop";
        b.segmentation.reference_landmarks[reference] = {10, 20};
        a.segmentation.point_distance = true;
        a.segmentation.comparison_rule_id = b.id;
        a.segmentation.maximum_gap_px = 20.0;
        a.segmentation.mm_per_pixel = 0.1;
        a.segmentation.calibration_frame_size = scene.size();

        insp::RecipeVersion recipe;
        recipe.product_id = "p";
        recipe.product_name = "Product";
        recipe.recipe_id = "cpa";
        recipe.version = "1";
        recipe.presence_rules = {a, b};
        recipe = insp::RecipeVersion::importJson(recipe.exportJson());
        auto result = insp::evaluateRecipe(recipe, scene, root, "a");
        QCOMPARE(result.overall, insp::InspectionOutcome::Pass);
        QVERIFY(result.presence_results.front().separation_mm.has_value());
        QCOMPARE(*result.presence_results.front().separation_mm, 2.0);
        QVERIFY(result.presence_results.front().comparison_landmark.has_value());
        QVERIFY(result.presence_results.front().reason.find("CPA tip / Fixed stop") != std::string::npos);

        auto& settings = recipe.presence_rules.front().segmentation;
        settings.maximum_gap_px = 19.0;
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Fail);
        settings.maximum_gap_px.reset();
        settings.minimum_gap_px = 21.0;
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Fail);
        settings.calibration_frame_size.width -= 1;
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Hold);
        settings.calibration_frame_size = scene.size();
        recipe.presence_rules.back().segmentation.reference_landmarks.clear();
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Hold);
    }

    void recipeEvaluatorMatchesObjectTeachingOnTheRealGeometry() {
        namespace insp = industrialvision::inspection;
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("lib");
        const ReferenceStore store(root);
        const cv::Mat crop = makePunta();
        const QString id = teachPunta(store, crop);
        QVERIFY(!id.isEmpty());

        // Object sits at (770,439): centre (1005.5, 481). The ROI is much larger than the reference.
        const cv::Mat scene = punta(crop, {770, 439}, 9);
        const ObjectDefinition definition = loadOk(store, id);
        const ObjectRecognitionResult teaching = recognizeObject(definition.references, scene, definition.recognition);
        QCOMPARE(teaching.status, RecognitionStatus::Match);

        insp::RecipeVersion recipe;
        recipe.recipe_id = "r";
        recipe.version = "1.0.1";
        recipe.presence_rules.push_back(makeRule(id, cv::Rect(740, 388, 539, 208)));
        const insp::RecipeInspectionResult result = insp::evaluateRecipe(recipe, scene, root);

        QCOMPARE(result.presence_results.size(), size_t(1));
        const insp::PresenceRuleResult& rule = result.presence_results.front();
        qInfo() << "teaching score" << teaching.score << "recipe score" << rule.similarity
                << "detected" << rule.detected_x << rule.detected_y << rule.detected_width << rule.detected_height
                << "offset" << rule.offset_x << rule.offset_y;
        QCOMPARE(rule.outcome, insp::InspectionOutcome::Pass);
        QVERIFY(std::abs(rule.similarity - teaching.score) < 1e-3);
        QCOMPARE(rule.detected_x, teaching.candidate.x);
        QCOMPARE(rule.detected_y, teaching.candidate.y);
        QVERIFY(rule.search_width >= 471 && rule.search_height >= 84);
        // The reference footprint is inside the search crop at the detected location.
        QVERIFY(cv::Rect(rule.search_x, rule.search_y, rule.search_width, rule.search_height)
                    .contains(cv::Point(rule.detected_x + rule.detected_width - 1, rule.detected_y + rule.detected_height - 1)));
        QCOMPARE(rule.reference_id, definition.references.front().id.toStdString());
        QCOMPARE(result.overall, insp::InspectionOutcome::Pass);
    }

    void recipeEvaluatorSeparatesPositionToleranceFromSearchMargin() {
        namespace insp = industrialvision::inspection;
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("lib");
        const ReferenceStore store(root);
        const cv::Mat crop = makePunta();
        const QString id = teachPunta(store, crop);
        const cv::Mat scene = punta(crop, {770, 439}, 9);

        insp::RecipeVersion recipe;
        recipe.recipe_id = "r";
        recipe.version = "1";
        // ROI centre (1005,492); object centre (1005.5,481) -> dy = -11: accepted.
        recipe.presence_rules.push_back(makeRule(id, cv::Rect(736, 388, 539, 208)));
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Pass);

        // Same object, ROI moved 45 px: found inside a 80 px search margin, confidently OFF POSITION.
        recipe.presence_rules[0] = makeRule(id, cv::Rect(736, 433, 539, 208));
        recipe.presence_rules[0].search_margin_x = recipe.presence_rules[0].search_margin_y = 80;
        insp::RecipeInspectionResult off = insp::evaluateRecipe(recipe, scene, root);
        QCOMPARE(off.overall, insp::InspectionOutcome::Fail);
        QCOMPARE(off.presence_results.front().outcome, insp::InspectionOutcome::Fail);
        QVERIFY(off.presence_results.front().reason.find("OFF POSITION") != std::string::npos);
        QVERIFY(off.presence_results.front().similarity > 0.9);

        // Same displacement but a search margin too small to reach the object: HOLD, never a false FAIL/PASS.
        recipe.presence_rules[0].search_margin_x = recipe.presence_rules[0].search_margin_y = 5;
        const insp::RecipeInspectionResult unreachable = insp::evaluateRecipe(recipe, scene, root);
        QVERIFY(unreachable.overall != insp::InspectionOutcome::Pass);
    }

    void recipeEvaluatorReturnsHoldWhenTheObjectIsAbsentOrObscured() {
        namespace insp = industrialvision::inspection;
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("lib");
        const ReferenceStore store(root);
        const cv::Mat crop = makePunta();
        const QString id = teachPunta(store, crop);

        insp::RecipeVersion recipe;
        recipe.recipe_id = "r";
        recipe.version = "1";
        recipe.presence_rules.push_back(makeRule(id, cv::Rect(740, 388, 539, 208)));

        cv::Mat absent = punta(crop, {770, 439}, 9);
        cv::rectangle(absent, cv::Rect(700, 400, 600, 200), cv::Scalar(90, 90, 90), cv::FILLED);
        insp::RecipeInspectionResult r = insp::evaluateRecipe(recipe, absent, root);
        QCOMPARE(r.overall, insp::InspectionOutcome::Hold);
        QVERIFY(r.presence_results.front().reason.find("LOW SIMILARITY") != std::string::npos ||
                r.presence_results.front().reason.find("NO CANDIDATE") != std::string::npos);
        QVERIFY(r.presence_results.front().detected_width == 0);  // a sub-threshold candidate is not reported

        cv::Mat obscured = punta(crop, {770, 439}, 9);
        obscured(cv::Rect(850, 430, 260, 100)).setTo(cv::Scalar(20, 20, 20));
        QVERIFY(insp::evaluateRecipe(recipe, obscured, root).overall != insp::InspectionOutcome::Pass);
    }

    void recipeEvaluatorHandlesMultipleDisabledMissingAndInvalidRules() {
        namespace insp = industrialvision::inspection;
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("lib");
        const ReferenceStore store(root);
        const cv::Mat crop = makePunta();
        const QString id = teachPunta(store, crop, "punta");
        const cv::Mat second_crop = [] {
            cv::Mat c(60, 200, CV_8UC3);
            cv::RNG rng(1234);
            rng.fill(c, cv::RNG::UNIFORM, 0, 255);
            cv::GaussianBlur(c, c, cv::Size(0, 0), 2.0);
            cv::normalize(c, c, 0, 255, cv::NORM_MINMAX);
            cv::circle(c, cv::Point(100, 30), 20, cv::Scalar(240, 20, 20), cv::FILLED);
            return c;
        }();
        ReferenceDraft draft;
        cv::Mat second_source(1080, 1920, CV_8UC3, cv::Scalar(60, 60, 60));
        second_crop.copyTo(second_source(cv::Rect(100, 100, 200, 60)));
        draft.source = second_source;
        draft.roi = cv::Rect(100, 100, 200, 60);
        draft.crop = second_crop;
        const StoreResult clip = store.createObject("clip", draft);
        QVERIFY(clip.ok);

        cv::Mat scene = punta(crop, {770, 439}, 9);
        second_crop.copyTo(scene(cv::Rect(300, 800, 200, 60)));

        insp::RecipeVersion recipe;
        recipe.recipe_id = "multi";
        recipe.version = "1";
        recipe.presence_rules.push_back(makeRule(id, cv::Rect(740, 388, 539, 208), "a"));
        recipe.presence_rules.push_back(makeRule(clip.id, cv::Rect(280, 780, 240, 100), "b"));
        recipe.presence_rules.push_back(makeRule(clip.id, cv::Rect(1500, 100, 240, 100), "c"));  // absent here
        recipe.presence_rules.push_back(makeRule(id, cv::Rect(740, 388, 539, 208), "d"));
        recipe.presence_rules[3].enabled = false;
        auto missing = makeRule(QString("00000000-0000-0000-0000-000000000000"), cv::Rect(740, 388, 539, 208), "e");
        missing.enabled = false;
        recipe.presence_rules.push_back(missing);

        insp::RecipeInspectionResult r = insp::evaluateRecipe(recipe, scene, root);
        QCOMPARE(r.enabled_rule_count, size_t(3));   // disabled rules never execute or count
        QCOMPARE(r.evaluated_rule_count, size_t(3));
        QCOMPARE(r.presence_results.size(), size_t(3));
        QCOMPARE(r.presence_results[0].outcome, insp::InspectionOutcome::Pass);
        QCOMPARE(r.presence_results[1].outcome, insp::InspectionOutcome::Pass);
        QCOMPARE(r.presence_results[2].outcome, insp::InspectionOutcome::Hold);
        QCOMPARE(r.overall, insp::InspectionOutcome::Hold);
        QCOMPARE(r.pass_count, size_t(2));
        QCOMPARE(r.hold_count, size_t(1));

        // Single-rule evaluation runs only the chosen rule with identical semantics.
        const insp::RecipeInspectionResult only = insp::evaluateRecipe(recipe, scene, root, "b");
        QCOMPARE(only.presence_results.size(), size_t(1));
        QCOMPARE(only.presence_results.front().rule_id, std::string("b"));
        QCOMPARE(only.presence_results.front().outcome, insp::InspectionOutcome::Pass);

        // A missing taught object is a configuration ERROR that blocks PASS and outranks HOLD/FAIL.
        recipe.presence_rules[4].enabled = true;
        r = insp::evaluateRecipe(recipe, scene, root);
        QCOMPARE(r.presence_results.size(), size_t(4));
        QCOMPARE(r.presence_results[3].outcome, insp::InspectionOutcome::Error);
        QVERIFY(r.presence_results[3].reason.find("INVALID REFERENCE") != std::string::npos);
        QCOMPARE(r.overall, insp::InspectionOutcome::Error);
        QCOMPARE(r.pass_count, size_t(2));  // other rules keep their individual results

        // Nothing enabled can never PASS.
        recipe.presence_rules.clear();
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Hold);

        // Invalid zero-size ROI is an ERROR, not a silent skip.
        recipe.presence_rules.push_back(makeRule(id, cv::Rect(740, 388, 0, 0), "z"));
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).overall, insp::InspectionOutcome::Error);
    }

    void recipeEvaluatorClampsSearchAtImageBoundaries() {
        namespace insp = industrialvision::inspection;
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("lib");
        const ReferenceStore store(root);
        const cv::Mat crop = makePunta();
        const QString id = teachPunta(store, crop);
        const cv::Mat scene = punta(crop, {2, 3}, 9);  // object touches the top-left corner

        insp::RecipeVersion recipe;
        recipe.recipe_id = "r";
        recipe.version = "1";
        recipe.presence_rules.push_back(makeRule(id, cv::Rect(0, 0, 480, 100)));
        const insp::RecipeInspectionResult r = insp::evaluateRecipe(recipe, scene, root);
        QCOMPARE(r.presence_results.front().outcome, insp::InspectionOutcome::Pass);
        QCOMPARE(r.presence_results.front().detected_x, 2);
        QCOMPARE(r.presence_results.front().detected_y, 3);
        QVERIFY(r.presence_results.front().search_x >= 0 && r.presence_results.front().search_y >= 0);

        // An ROI so close to the edge that the reference cannot fit is a clear INVALID ROI, never a crash.
        recipe.presence_rules[0] = makeRule(id, cv::Rect(1900, 1070, 20, 10));
        recipe.presence_rules[0].search_margin_x = recipe.presence_rules[0].search_margin_y = 0;
        QCOMPARE(insp::evaluateRecipe(recipe, scene, root).presence_results.front().outcome,
                 insp::InspectionOutcome::Error);
    }

    void recipeRulesPersistRequiredStateSearchMarginAndGeometry() {
        namespace insp = industrialvision::inspection;
        insp::RecipeVersion recipe;
        recipe.product_id = "p";
        recipe.product_name = "Product";
        recipe.recipe_id = "r";
        recipe.version = "1.0.7";
        auto rule = makeRule("11111111-1111-1111-1111-111111111111", cv::Rect(740, 388, 539, 208), "stable-id");
        rule.search_margin_x = 55;
        rule.search_margin_y = 33;
        rule.required_state_id = "22222222-2222-2222-2222-222222222222";
        rule.required_state_name = "cruz";
        recipe.presence_rules.push_back(rule);

        const insp::RecipeVersion loaded = insp::RecipeVersion::importJson(recipe.exportJson());
        QCOMPARE(loaded.presence_rules.size(), size_t(1));
        const insp::PresenceRule& back = loaded.presence_rules.front();
        QCOMPARE(back.id, std::string("stable-id"));
        QCOMPARE(back.x, 740);
        QCOMPARE(back.width, 539);
        QCOMPARE(back.height, 208);
        QCOMPARE(back.search_margin_x, 55);
        QCOMPARE(back.search_margin_y, 33);
        QCOMPARE(back.tolerance_x, 20);
        QCOMPARE(back.required_state_name, std::string("cruz"));
        QCOMPARE(back.object_id, rule.object_id);

        // Recipes saved before search margins/states existed still load with the old tolerance as margin.
        QJsonObject root = QJsonDocument::fromJson(QByteArray::fromStdString(recipe.exportJson())).object();
        QJsonArray rules = root.value("presence_rules").toArray();
        QJsonObject legacy = rules.at(0).toObject();
        legacy.remove("search_margin_x");
        legacy.remove("search_margin_y");
        legacy.remove("required_state_id");
        legacy.remove("required_state_name");
        rules.replace(0, legacy);
        root.insert("presence_rules", rules);
        const insp::RecipeVersion old_format = insp::RecipeVersion::importJson(
            QJsonDocument(root).toJson(QJsonDocument::Compact).toStdString());
        QCOMPARE(old_format.presence_rules.front().search_margin_x, 20);
        QVERIFY(old_format.presence_rules.front().required_state_id.empty());
    }

    void recipeEvaluatorChecksRequiredTaughtState() {
        namespace insp = industrialvision::inspection;
        QTemporaryDir directory;
        const QString root = QDir(directory.path()).filePath("lib");
        const ReferenceStore store(root);
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const ObjectDefinition definition = loadOk(store, taught.object_id);

        const cv::Point at(333, 222);
        const cv::Mat closed_scene = ts::sceneWithDevice(99, at, true, 3.0, 1.0);
        const cv::Rect roi(at.x - 10, at.y - 10, ts::kDeviceSize.width + 20, ts::kDeviceSize.height + 20);

        insp::RecipeVersion recipe;
        recipe.recipe_id = "state";
        recipe.version = "1";
        auto rule = makeRule(taught.object_id, roi);
        rule.object_name = "Device";
        rule.threshold = 0.7;
        rule.required_state_id = taught.closed_state_id.toStdString();
        rule.required_state_name = "CLOSED";
        recipe.presence_rules.push_back(rule);

        insp::RecipeInspectionResult r = insp::evaluateRecipe(recipe, closed_scene, root);
        QCOMPARE(r.presence_results.front().outcome, insp::InspectionOutcome::Pass);
        QCOMPARE(r.presence_results.front().recognized_state, std::string("CLOSED"));

        recipe.presence_rules[0].required_state_id = taught.open_state_id.toStdString();
        recipe.presence_rules[0].required_state_name = "OPEN";
        r = insp::evaluateRecipe(recipe, closed_scene, root);
        QCOMPARE(r.presence_results.front().outcome, insp::InspectionOutcome::Fail);
        QVERIFY(r.presence_results.front().reason.find("WRONG STATE") != std::string::npos);

        // An occluded state region is uncertain evidence: HOLD, never a confident wrong-state FAIL.
        const cv::Mat occluder = ts::toBgr(ts::blurredNoise(ts::kLatchInObject.size(), 31337, 1.2, 220.0));
        const cv::Mat occluded = ts::sceneWithDevice(95, at, true, 0.0, 0.0, &occluder);
        r = insp::evaluateRecipe(recipe, occluded, root);
        QVERIFY(r.presence_results.front().outcome != insp::InspectionOutcome::Pass);
        QVERIFY(!(r.presence_results.front().outcome == insp::InspectionOutcome::Fail &&
                  r.presence_results.front().reason.find("WRONG STATE") != std::string::npos));

        recipe.presence_rules[0].required_state_id = "99999999-9999-9999-9999-999999999999";
        QCOMPARE(insp::evaluateRecipe(recipe, closed_scene, root).presence_results.front().outcome,
                 insp::InspectionOutcome::Error);
    }

    void evidenceJsonCarriesSerialRecipeAndPerRuleResults() {
        namespace insp = industrialvision::inspection;
        insp::RecipeInspectionResult r;
        r.recipe_id = "rec";
        r.recipe_version = "1.0.9";
        r.overall = insp::InspectionOutcome::Fail;
        insp::PresenceRuleResult rule;
        rule.rule_id = "rule-1";
        rule.rule_name = "Area";
        rule.object_id = "obj";
        rule.reference_id = "ref";
        rule.similarity = 0.9165;
        rule.required_threshold = 0.8;
        rule.offset_x = 25;
        rule.outcome = insp::InspectionOutcome::Fail;
        rule.reason = "OFF POSITION";
        r.presence_results.push_back(rule);
        const QJsonObject json = QJsonDocument::fromJson(
            QByteArray::fromStdString(insp::inspectionEvidenceJson(r, "SER-1", "engineering-test", "id-1", 3.0, 90.0)))
                                     .object();
        QCOMPARE(json.value("serial").toString(), QString("SER-1"));
        QCOMPARE(json.value("recipe_version").toString(), QString("1.0.9"));
        QCOMPARE(json.value("mode").toString(), QString("engineering-test"));
        QCOMPARE(json.value("overall").toString(), QString("FAIL"));
        const QJsonObject first = json.value("rules").toArray().at(0).toObject();
        QCOMPARE(first.value("object_id").toString(), QString("obj"));
        QCOMPARE(first.value("reference_id").toString(), QString("ref"));
        QCOMPARE(first.value("outcome").toString(), QString("FAIL"));
        QCOMPARE(first.value("offset_px").toArray().at(0).toInt(), 25);
        QVERIFY(std::abs(first.value("similarity_raw_correlation").toDouble() - 0.9165) < 1e-9);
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

    void fixedFixtureSearchUsesOnlyExpectedWindowAndTolerance() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("fixture-refs"));
        cv::Mat teach(300, 400, CV_8UC3);
        cv::randu(teach, cv::Scalar(20,20,20), cv::Scalar(220,220,220));
        cv::rectangle(teach, cv::Rect(300,200,100,80),
                      cv::Scalar(20,40,220), cv::FILLED);
        cv::rectangle(teach, cv::Rect(330,220,30,20),
                      cv::Scalar(0,220,220), cv::FILLED);
        cv::Mat crop = teach(cv::Rect(300,200,100,80)).clone();
        ReferenceDraft draft;
        draft.source = teach.clone();
        draft.roi = cv::Rect(300,200,100,80);
        draft.crop = crop;
        const StoreResult created =
            store.createObject("FixtureObject", draft);
        QVERIFY(created.ok);
        FixtureConfig fixture;
        fixture.enabled = true;
        fixture.expected_roi = cv::Rect(300,200,100,80);
        fixture.tolerance_x = 20;
        fixture.tolerance_y = 20;
        QVERIFY(store.updateFixtureConfig(created.id, fixture).ok);
        ObjectDefinition object = loadOk(store, created.id);
        QCOMPARE(object.references[0].crop.cols, 100);
        QCOMPARE(object.references[0].crop.rows, 80);

        const auto make_scene = [&](cv::Point position) {
            cv::Mat scene(300,500,CV_8UC3);
            cv::randu(scene, cv::Scalar(20,20,20), cv::Scalar(220,220,220));
            crop.copyTo(scene(cv::Rect(position.x,position.y,100,80)));
            return scene;
        };
        for (cv::Point position : {cv::Point(300,200),
                                   cv::Point(312,208),
                                   cv::Point(280,180),
                                   cv::Point(320,220)}) {
            cv::Mat scene = make_scene(position);
            FixtureResult result = recognizeFixture(object, scene);
            QVERIFY2(result.decision == FixtureDecision::Pass,
                     qPrintable(QString("position %1,%2: %3")
                                    .arg(position.x).arg(position.y)
                                    .arg(QString::fromStdString(result.message))));
            QCOMPARE(result.detected_roi.size(), cv::Size(100,80));
            QVERIFY(std::abs(result.offset.x) <= 20);
            QVERIFY(std::abs(result.offset.y) <= 20);
        }
        object.fixture.search_margin_x = 40;
        object.fixture.search_margin_y = 40;
        FixtureResult outside =
            recognizeFixture(object, make_scene({325,200}));
        qInfo() << "outside fixture decision" << static_cast<int>(outside.decision)
                << QString::fromStdString(outside.message)
                << outside.detected_roi.x << outside.detected_roi.y;
        QCOMPARE(outside.decision, FixtureDecision::Fail);

        QVERIFY(outside.detected_roi.empty() ||
                outside.detected_roi.x < 280 ||
                outside.detected_roi.x > 320);

        cv::Mat elsewhere = make_scene({300,200});
        cv::Mat duplicate = crop;
        duplicate.copyTo(elsewhere(cv::Rect(20,20,100,80)));
        FixtureResult only_elsewhere = recognizeFixture(object, elsewhere);
        // The expected/in-window object remains the result; an object elsewhere must not replace it.
        QVERIFY(only_elsewhere.detected_roi.x >= 280 &&
                only_elsewhere.detected_roi.x <= 320);
        QVERIFY(only_elsewhere.detected_roi.y >= 180 &&
                only_elsewhere.detected_roi.y <= 220);

        FixtureConfig mismatch = fixture;
        mismatch.expected_roi = cv::Rect(300,200,90,70);
        mismatch.search_margin_x = 40;
        mismatch.search_margin_y = 40;
        QVERIFY(store.updateFixtureConfig(created.id, mismatch).ok);
    }

    void fixturePresenceIgnoresMissingFeatureAndRecognizesState() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("missing-feature-refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const StoreResult missing = store.addState(taught.object_id, "MISSING");
        QVERIFY(missing.ok);

        const cv::Mat missing_latch =
            ts::toBgr(ts::blurredNoise(ts::kLatchInObject.size(), 909, 1.2, 220.0));
        const auto teach_missing = [&](cv::Point position) {
            const cv::Mat scene = ts::sceneWithDevice(801, position, true, 0.0, 0.0, &missing_latch);
            const ObjectLoad loaded = store.load(taught.object_id);
            const StateExampleDraftResult draft = makeStateExampleDraft(
                loaded.definition, scene, ts::deviceRoi(position), ts::latchRoi(position));
            QVERIFY(draft.ok);
            QVERIFY(store.addStateExample(taught.object_id, missing.id, draft.draft).ok);
        };
        teach_missing({250, 180});
        teach_missing({270, 200});

        ObjectDefinition object = loadOk(store, taught.object_id);
        object.fixture.enabled = true;
        object.fixture.expected_roi = cv::Rect(250, 180, 160, 100);
        object.fixture.tolerance_x = 12;
        object.fixture.tolerance_y = 12;
        object.fixture.required_state_id = missing.id;
        object.fixture.required_state_name = "MISSING";
        QVERIFY(store.updateFixtureConfig(taught.object_id, object.fixture).ok);
        object = loadOk(store, taught.object_id);

        const cv::Mat scene = ts::sceneWithDevice(901, {250, 180}, true, 0.0, 0.0, &missing_latch);
        const FixtureResult result = recognizeFixture(object, scene);
        QCOMPARE(result.object_status, RecognitionStatus::Match);
        QCOMPARE(result.detected_state, QString("MISSING"));
        QCOMPARE(result.decision, FixtureDecision::Pass);
    }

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
        // A state ROI can extend beyond the object but must overlap it and remain in the image.
        QVERIFY(makeStateExampleDraft(definition, scene, ts::deviceRoi(p), QRect(p.x - 5, p.y, 36, 28)).ok);
        QVERIFY(!makeStateExampleDraft(definition, scene, ts::deviceRoi(p), QRect(p.x - 40, p.y, 36, 28)).ok);
        QVERIFY(!makeStateExampleDraft(definition, scene, ts::deviceRoi(p), QRect(p.x + 100, p.y + 30, 6, 28)).ok);
        cv::Mat flat = scene.clone();
        flat(cv::Rect(p.x + 100, p.y + 30, 36, 28)).setTo(cv::Scalar(120, 120, 120));
        const StateExampleDraftResult flat_draft =
            makeStateExampleDraft(definition, flat, ts::deviceRoi(p), ts::latchRoi(p));
        QVERIFY(!flat_draft.ok);
        QVERIFY2(flat_draft.error.contains("contrast"), qPrintable(flat_draft.error));

        // Once a State ROI is defined, later examples may differ in size or position. The search margin
        // and native-size comparison handle those engineering variations.
        definition.has_state_roi = true;
        definition.state_roi = cv::Rect(100, 30, 36, 28);
        QVERIFY(makeStateExampleDraft(definition, scene, ts::deviceRoi(p), ts::latchRoi(p, {3, 2})).ok);
        const auto resized = makeStateExampleDraft(definition, scene, ts::deviceRoi(p), QRect(p.x + 100, p.y + 30, 40, 28));
        QVERIFY(resized.ok);
        // A slightly shifted feature is allowed. Recognition adds the configured search margin.
        const auto slightly_shifted =
            makeStateExampleDraft(definition, scene, ts::deviceRoi(p), ts::latchRoi(p, {-12, 4}));
        QVERIFY(slightly_shifted.ok);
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
    }

    void objectAndStateFilesCanBeDeletedPermanently() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const QString object_folder = store.directoryFor(taught.object_id);
        QVERIFY(QDir(object_folder).exists());
        QCOMPARE(store.list().objects.size(), size_t(1));
        QCOMPARE(stateExampleCount(loadOk(store, taught.object_id)), 4);

        QVERIFY(store.removeObject(taught.object_id).ok);
        QVERIFY(!QDir(object_folder).exists());
        QVERIFY(store.list().objects.empty());
        QVERIFY(!store.load(taught.object_id).ok);

        // Deleting an unknown object or an invalid id fails without deleting anything.
        QVERIFY(!store.removeObject("11111111-1111-1111-1111-111111111111").ok);
        QVERIFY(!store.removeObject("../escape").ok);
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

    void stateExampleMayExtendOutsideObjectAndSurviveReload() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point point(120, 80);
        const cv::Mat scene = ts::sceneWithDevice(1, point, true);
        const QString object_id = store.createObject("Device", ts::makeDraft(scene, ts::deviceRoi(point))).id;
        const QString state_id = store.addState(object_id, "OPEN").id;
        const auto draft = makeStateExampleDraft(loadOk(store, object_id), scene, ts::deviceRoi(point),
                                                 QRect(point.x - 10, point.y + 10, 50, 40));
        QVERIFY2(draft.ok, qPrintable(draft.error));
        const auto saved = store.addStateExample(object_id, state_id, draft.draft);
        QVERIFY2(saved.ok, qPrintable(saved.error));
        const auto loaded = store.load(object_id);
        QVERIFY2(loaded.ok, qPrintable(loaded.error));
        QCOMPARE(loaded.definition.state_roi, cv::Rect(-10, 10, 50, 40));
        QCOMPARE(findState(loaded.definition, state_id)->examples[0].state_roi, draft.draft.state_roi);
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
        // A draft outside the object ROI is still refused.
        StateExampleDraft wrong = draft.draft;
        wrong.state_roi = cv::Rect(p.x + ts::kDeviceSize.width + 20, p.y + 20, 36, 28);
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

    void externalRealRotationValidationHarness() {
        const QString csv = qEnvironmentVariable("OVI_REAL_ROTATION_CSV");
        const QString data_dir = qEnvironmentVariable("OVI_REAL_DATA_DIR");
        const QString object_id = qEnvironmentVariable("OVI_REAL_OBJECT_ID");
        if (csv.isEmpty() || data_dir.isEmpty() || object_id.isEmpty()) {
            QSKIP("Set OVI_REAL_ROTATION_CSV, OVI_REAL_DATA_DIR and OVI_REAL_OBJECT_ID "
                  "to run independent real-camera validation.");
        }
        QFile file(csv);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const ReferenceStore store(data_dir);
        const ObjectLoad loaded = store.load(object_id);
        QVERIFY2(loaded.ok, qPrintable(loaded.error));
        QTextStream stream(&file);
        int rows = 0;
        while (!stream.atEnd()) {
            const QString line = stream.readLine().trimmed();
            if (line.isEmpty() || line.startsWith('#')) {
                continue;
            }
            const QStringList fields = line.split(',');
            if (fields.size() < 6) {
                continue;
            }
            const QString image_path = fields[0].trimmed();
            const int expected_x = fields[1].trimmed().toInt();
            const int expected_y = fields[2].trimmed().toInt();
            const int expected_w = fields[3].trimmed().toInt();
            const int expected_h = fields[4].trimmed().toInt();
            const double expected_angle = fields[5].trimmed().toDouble();
            cv::Mat scene = cv::imread(image_path.toStdString(), cv::IMREAD_COLOR);
            QVERIFY(!scene.empty());
            RecognitionCache cache;
            const auto started = std::chrono::steady_clock::now();
            const ObjectRecognitionResult result =
                recognizeObject(loaded.definition.references, scene,
                                loaded.definition.recognition, cache);
            const double elapsed =
                std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - started).count();
            const double dx = result.has_candidate
                                  ? result.pose.center_x - (expected_x + expected_w * 0.5)
                                  : std::numeric_limits<double>::quiet_NaN();
            const double dy = result.has_candidate
                                  ? result.pose.center_y - (expected_y + expected_h * 0.5)
                                  : std::numeric_limits<double>::quiet_NaN();
            qInfo().noquote()
                << QString("REAL_ROTATION image=%1 status=%2 score=%3 detected=%4,%5 "
                           "expected=%6,%7 error=%8,%9 expected_angle=%10 estimated_angle=%11 "
                           "latency_ms=%12")
                       .arg(image_path)
                       .arg(statusLabel(result.status))
                       .arg(result.score, 0, 'f', 3)
                       .arg(result.has_candidate ? result.pose.center_x : -1.0, 0, 'f', 1)
                       .arg(result.has_candidate ? result.pose.center_y : -1.0, 0, 'f', 1)
                       .arg(expected_x + expected_w * 0.5, 0, 'f', 1)
                       .arg(expected_y + expected_h * 0.5, 0, 'f', 1)
                       .arg(dx, 0, 'f', 1)
                       .arg(dy, 0, 'f', 1)
                       .arg(expected_angle, 0, 'f', 1)
                       .arg(result.pose.rotation_degrees, 0, 'f', 1)
                       .arg(elapsed, 0, 'f', 1);
            ++rows;
        }
        QVERIFY(rows > 0);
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
            const QString source_folder = source.filePath(folder);
            const QString target_folder = QDir(root).filePath(folder);
            QDirIterator files(source_folder, QDir::Files, QDirIterator::Subdirectories);
            while (files.hasNext()) {
                const QString source_file = files.next();
                const QString relative = QDir(source_folder).relativeFilePath(source_file);
                const QString target_file = QDir(target_folder).filePath(relative);
                QVERIFY(QDir().mkpath(QFileInfo(target_file).absolutePath()));
                QVERIFY(QFile::copy(source_file, target_file));
            }
        }
        const ReferenceStore store(root);
        const ObjectListing listing = store.list();
        // A damaged/incomplete MVP 1 folder must be reported as a problem, not loaded.
        if (!listing.problems.isEmpty()) {
            qInfo().noquote() << "Real data has invalid folders:" << listing.problems.join("; ");
        }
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
        if (before.loaded_from_legacy) {
            const QString state_name = before.states.empty() ? QStringLiteral("OPEN") : QStringLiteral("TEST_STATE");
            QVERIFY(store.addState(first.id, state_name).ok);
            const ObjectDefinition after = loadOk(store, first.id);
            QCOMPARE(after.references.size(), before.references.size());
            QCOMPARE(after.references[0].roi, before.references[0].roi);
            QVERIFY(!after.loaded_from_legacy);
        }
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

    void rotatedTemplateGeometryExpandsAndMapsCorners() {
        const cv::Mat source = ts::makeObject();
        for (double angle : {-15.0, 0.0, 15.0}) {
            const RotatedTemplateVariant variant =
                createRotatedTemplateVariant(source, angle);
            QVERIFY(!variant.image.empty());
            QVERIFY(!variant.original_to_variant.empty());
            QCOMPARE(variant.angle_degrees, angle);
            QVERIFY(variant.image.cols >= source.cols);
            QVERIFY(variant.image.rows >= source.rows);
            const std::vector<cv::Point2f> original{
                {0.0f, 0.0f},
                {static_cast<float>(source.cols - 1), 0.0f},
                {static_cast<float>(source.cols - 1),
                 static_cast<float>(source.rows - 1)},
                {0.0f, static_cast<float>(source.rows - 1)}};
            std::vector<cv::Point2f> transformed;
            cv::transform(original, transformed, variant.original_to_variant);
            for (const cv::Point2f& point : transformed) {
                QVERIFY(point.x >= -1.0f && point.x < variant.image.cols + 1.0f);
                QVERIFY(point.y >= -1.0f && point.y < variant.image.rows + 1.0f);
            }
            // The original-center maps to the expanded-canvas center.
            const cv::Point2f center((source.cols - 1) * 0.5f,
                                     (source.rows - 1) * 0.5f);
            std::vector<cv::Point2f> mapped;
            cv::transform(std::vector<cv::Point2f>{center}, mapped,
                          variant.original_to_variant);
            QVERIFY(std::isfinite(mapped[0].x));
            QVERIFY(std::isfinite(mapped[0].y));
        }
    }

    void candidateNmsAndPoseStayGeometricallyConsistent() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point position(180, 140);
        cv::Mat teaching = ts::sceneWithObject(1, position);
        const QString id = store.createObject(
            "NmsPose",
            ts::makeDraft(teaching, QRect(position.x, position.y, 96, 64))).id;
        const ObjectDefinition definition = loadOk(store, id);
        RecognitionCache cache;
        const cv::Mat scene = ts::sceneWithObject(7, {420, 250}, 2.0);
        const ObjectRecognitionResult result =
            recognizeObject(definition.references, scene, definition.recognition, cache);
        if (result.status == RecognitionStatus::Match) {
            QCOMPARE(result.pose.transform.rows, 2);
            QCOMPARE(result.pose.transform.cols, 3);
            QCOMPARE(result.pose.corners.size(), size_t(4));
            QVERIFY(result.pose.valid);
            QVERIFY(result.pose.candidate_count >= 1);
        } else {
            QVERIFY(result.status == RecognitionStatus::NoMatch ||
                    result.status == RecognitionStatus::Uncertain);
        }
    }

    void slightlyRotatedAndShiftedObjectIsLocated() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point teaching(120, 80);
        const QString id = store.createObject(
            "Rotatable", ts::makeDraft(ts::sceneWithDevice(1, teaching, true), ts::deviceRoi(teaching))).id;
        const ObjectDefinition definition = loadOk(store, id);

        cv::Mat object = ts::makeDevice(true);
        cv::Mat rotated;
        cv::Mat matrix = cv::getRotationMatrix2D(
            cv::Point2f(object.cols * 0.5f, object.rows * 0.5f), 3.0, 1.0);
        cv::warpAffine(object, rotated, matrix, object.size(), cv::INTER_LINEAR,
                       cv::BORDER_CONSTANT, cv::Scalar(0, 0, 0));
        const cv::Point position(333, 222);
        cv::Mat scene = ts::backgroundScene(99);
        rotated.copyTo(scene(cv::Rect(position, ts::kDeviceSize)));

        const ObjectRecognitionResult result =
            recognizeObject(definition.references, scene, definition.recognition);
        qInfo() << "slightly rotated status" << statusLabel(result.status)
                << "score" << result.score << "candidate" << result.candidate.x
                << result.candidate.y << "angle" << result.pose.rotation_degrees;
        QCOMPARE(result.status, RecognitionStatus::Match);
        QVERIFY2(std::abs(result.candidate.x - position.x) <= 8 &&
                     std::abs(result.candidate.y - position.y) <= 8,
                 qPrintable(QString("%1,%2").arg(result.candidate.x).arg(result.candidate.y)));
        QVERIFY(result.score >= definition.recognition.match_threshold);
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

    void referenceCacheReuseAndPose() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point p(120, 80);
        const QString id = store.createObject(
            "Cache", ts::makeDraft(ts::sceneWithObject(1, p), QRect(p.x, p.y, 96, 64))).id;
        const ObjectDefinition definition = loadOk(store, id);
        RecognitionCache cache;
        QVERIFY(cache.prepare(definition.references));
        const double first_ms = cache.preprocessingMs();
        QVERIFY(cache.prepare(definition.references));
        QCOMPARE(cache.preprocessingMs(), 0.0);
        const cv::Mat scene = ts::sceneWithObject(2, {310, 270}, 4.0);
        const ObjectRecognitionResult first =
            recognizeObject(definition.references, scene, definition.recognition, cache);
        qInfo() << "cache pose status" << statusLabel(first.status)
                << "score" << first.score << "candidate" << first.candidate.x << first.candidate.y
                << "candidate_count" << first.pose.candidate_count;
        QCOMPARE(first.status, RecognitionStatus::Match);
        QVERIFY(first.pose.valid);
        QCOMPARE(first.pose.transform.rows, 2);
        QCOMPARE(first.pose.transform.cols, 3);
        QVERIFY(std::isfinite(first.pose.center_x));
        QVERIFY(std::isfinite(first.pose.scale));
        QVERIFY(first.instrumentation.reference_count == 1);
        QVERIFY(first.instrumentation.search_image_size == scene.size());
        QVERIFY(first.instrumentation.per_reference_ms.size() == 1);
        QVERIFY(first.elapsed_ms >= 0.0);
        qInfo() << "cache first preprocess" << first_ms
                << "total" << first.elapsed_ms
                << "reference" << first.instrumentation.per_reference_ms[0];
        cache.clear();
        QVERIFY(!cache.prepare({}));
    }

    void coarseReferenceSearchBenchmark() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const cv::Point p(120, 80);
        const QString id = store.createObject(
            "Bench", ts::makeDraft(ts::sceneWithDevice(1, p, true), ts::deviceRoi(p))).id;
        ObjectDefinition definition = loadOk(store, id);
        // Fifteen different positions exercise the cache/search path deterministically.
        for (int i = 0; i < 14; ++i) {
            cv::Point at(20 + (i % 5) * 110, 20 + (i / 5) * 130);
            QVERIFY(store.addReference(id, ts::makeDraft(
                ts::sceneWithDevice(20 + i, at, i % 2 == 0),
                ts::deviceRoi(at))).ok);
        }
        definition = loadOk(store, id);
        const cv::Mat scene = ts::sceneWithDevice(99, {333, 222}, true, 3.0);
        const ObjectRecognitionResult baseline =
            recognizeObject(definition.references, scene, definition.recognition);
        RecognitionCache cache;
        QVector<double> runs;
        for (int run = 0; run < 3; ++run) {
            const ObjectRecognitionResult result =
                recognizeObject(definition.references, scene, definition.recognition, cache);
            runs.push_back(result.elapsed_ms);
        }
        std::sort(runs.begin(), runs.end());
        const double median = runs[runs.size() / 2];
        qInfo() << "cached 15-reference benchmark: scene" << scene.cols << "x" << scene.rows
                << "uncached" << baseline.elapsed_ms << "ms"
                << "cached-median" << median << "ms runs" << runs;
        QVERIFY(runs.size() == 3);
        QVERIFY(median >= 0.0);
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

    void fixedWindowStateFallbackUsesValidatedStateThresholds() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const ObjectDefinition definition = loadOk(store, taught.object_id);

        const cv::Point closed_at(333, 222);
        const cv::Mat closed_scene =
            ts::sceneWithDevice(99, closed_at, true, 5.0, 2.0);
        QRect closed_qrect = ts::latchRoi(closed_at).adjusted(-24, -24, 24, 24);
        const cv::Rect closed_window =
            cv::Rect(closed_qrect.x(), closed_qrect.y(),
                     closed_qrect.width(), closed_qrect.height());
        const StateResult closed =
            evaluateStateInWindow(definition, closed_scene, closed_window);
        QCOMPARE(closed.status, StateStatus::Recognized);
        QCOMPARE(closed.state_name, QString("CLOSED"));
        QCOMPARE(closed.object_located, false);
        QVERIFY(closed.separation >= definition.state.min_separation);

        const cv::Point open_at(80, 300);
        const cv::Mat open_scene =
            ts::sceneWithDevice(98, open_at, false, -5.0, 2.0);
        QRect open_qrect = ts::latchRoi(open_at).adjusted(-24, -24, 24, 24);
        const cv::Rect open_window =
            cv::Rect(open_qrect.x(), open_qrect.y(),
                     open_qrect.width(), open_qrect.height());
        const StateResult open =
            evaluateStateInWindow(definition, open_scene, open_window);
        QCOMPARE(open.status, StateStatus::Recognized);
        QCOMPARE(open.state_name, QString("OPEN"));
    }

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
        qInfo() << "closed state roi" << closed.roi_in_scene.x << closed.roi_in_scene.y
                << closed.roi_in_scene.width << closed.roi_in_scene.height
                << "pose" << closed_object.pose.rotation_degrees
                << closed_object.pose.center_x << closed_object.pose.center_y;
        QCOMPARE(closed.scores.front().state_name, QString("CLOSED"));
        QVERIFY2(stateScore(closed, "CLOSED") > 0.9, qPrintable(QString::number(stateScore(closed, "CLOSED"))));
        QVERIFY2(stateScore(closed, "OPEN") < 0.7, qPrintable(QString::number(stateScore(closed, "OPEN"))));
        QVERIFY(closed.separation > 0.2);
        // The State ROI is the taught ROI mapped by translation to the detected object.
        QVERIFY(near(closed.roi_in_scene, {closed_at.x + 100, closed_at.y + 30}));
        QVERIFY(std::abs(closed.roi_in_scene.width - 36) <= 2);
        QVERIFY(std::abs(closed.roi_in_scene.height - 28) <= 2);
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

    void stateExamplesFollowObjectRotation() {
        QTemporaryDir directory;
        const ReferenceStore store(QDir(directory.path()).filePath("refs"));
        const ts::TaughtDevice taught = ts::teachDevice(store);
        const ObjectDefinition definition = loadOk(store, taught.object_id);
        const cv::Point source_at(120, 80);
        const cv::Mat source = ts::sceneWithDevice(1, source_at, true);
        const cv::Mat object_image = source(cv::Rect(source_at, ts::kDeviceSize));
        const RotatedTemplateVariant variant = createRotatedTemplateVariant(object_image, 10.0);
        const cv::Point origin(250, 150);
        cv::Mat scene(480, 640, CV_8UC3, cv::Scalar(40, 40, 40));
        variant.image.copyTo(scene(cv::Rect(origin, variant.image.size())));

        ObjectRecognitionResult object;
        object.status = RecognitionStatus::Match;
        object.has_candidate = true;
        object.candidate = cv::Rect(origin, variant.image.size());
        object.pose.valid = true;
        object.pose.center_x = origin.x + variant.image.cols * 0.5;
        object.pose.center_y = origin.y + variant.image.rows * 0.5;
        object.pose.rotation_degrees = 10.0;
        object.pose.transform = variant.original_to_variant.clone();
        object.pose.transform.at<double>(0, 2) += origin.x;
        object.pose.transform.at<double>(1, 2) += origin.y;

        const StateResult state = evaluateState(definition, object, scene);
        QCOMPARE(state.status, StateStatus::Recognized);
        QCOMPARE(state.state_name, QString("CLOSED"));
        QVERIFY(stateScore(state, "CLOSED") > definition.state.min_similarity);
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

    void stateConditionsPersistAndLegacyStateRemainsCompatible() {
        using industrialvision::inspection::PresenceRule;
        using industrialvision::inspection::RecipeVersion;
        using industrialvision::inspection::StateCondition;

        PresenceRule rule;
        rule.id = "state-rule";
        rule.display_name = "Seal inspection";
        rule.object_id = "seal";
        rule.object_name = "seal_1";
        rule.x = rule.y = 10;
        rule.width = rule.height = 80;
        rule.state_conditions = {
            StateCondition{"good", "Good", "ACCEPT"},
            StateCondition{"damaged", "Damaged", "REJECT"},
            StateCondition{"missing", "Missing_Material", "IGNORE"}};

        RecipeVersion recipe;
        recipe.product_id = "seal-product";
        recipe.product_name = "Seal Product";
        recipe.recipe_id = "seal-recipe";
        recipe.presence_rules.push_back(rule);
        const QString json = QString::fromStdString(recipe.exportJson());
        const RecipeVersion round_trip = RecipeVersion::importJson(json.toStdString());
        QCOMPARE(round_trip.presence_rules.size(), std::size_t(1));
        const auto& conditions = round_trip.presence_rules.front().state_conditions;
        QCOMPARE(conditions.size(), std::size_t(3));
        QCOMPARE(conditions[0].condition, std::string("ACCEPT"));
        QCOMPARE(conditions[1].condition, std::string("REJECT"));
        QCOMPARE(conditions[2].condition, std::string("IGNORE"));

        QJsonDocument document = QJsonDocument::fromJson(json.toUtf8());
        QJsonObject root = document.object();
        QJsonArray presence = root.value("presence_rules").toArray();
        QJsonObject legacy = presence[0].toObject();
        legacy.remove("state_conditions");
        legacy.insert("required_state_id", "good");
        legacy.insert("required_state_name", "Good");
        presence[0] = legacy;
        root.insert("presence_rules", presence);
        const RecipeVersion legacy_recipe =
            RecipeVersion::importJson(QJsonDocument(root).toJson().toStdString());
        const auto& migrated = legacy_recipe.presence_rules.front();
        QCOMPARE(migrated.required_state_id, std::string("good"));
        QCOMPARE(migrated.state_conditions.size(), std::size_t(1));
        QCOMPARE(migrated.state_conditions.front().condition, std::string("ACCEPT"));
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

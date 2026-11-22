#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include "industrialvision/teaching/roi_geometry.hpp"
#include "industrialvision/ui/image_selection_canvas.hpp"
#include "industrialvision/ui/teaching_page.hpp"
#include "teaching_test_support.hpp"

using namespace industrialvision;
using namespace industrialvision::teaching;

namespace {

bool near(const cv::Rect& rect, cv::Point expected, int tolerance = 1) {
    return std::abs(rect.x - expected.x) <= tolerance && std::abs(rect.y - expected.y) <= tolerance;
}

// Starts recognition through the button and waits for the worker to deliver its result.
void runRecognition(ui::TeachingPage& page, QPushButton* button) {
    button->click();
    QTRY_VERIFY_WITH_TIMEOUT(!page.isBusy(), 60000);
}

// Answers the confirmation dialog the next time the page opens it; returns whether it appeared.
struct DialogAnswer {
    DialogAnswer(ui::TeachingPage& page, QMessageBox::StandardButton answer) {
        QTimer::singleShot(0, &page, [this, &page, answer] {
            if (auto* box = page.findChild<QMessageBox*>("teachConfirmDialog")) {
                seen = true;
                box->button(answer)->click();
            }
        });
    }
    bool seen = false;
};

struct Widgets {
    explicit Widgets(ui::TeachingPage& page)
        : canvas(page.findChild<ui::ImageSelectionCanvas*>("teachCanvas")),
          teach(page.findChild<QPushButton*>("teachModeButton")),
          name(page.findChild<QLineEdit*>("teachObjectName")),
          objects(page.findChild<QComboBox*>("teachReferenceSelector")),
          states(page.findChild<QComboBox*>("teachStateSelector")),
          summary(page.findChild<QLabel*>("teachObjectSummary")),
          reference_status(page.findChild<QLabel*>("teachReferenceStatus")),
          state_status(page.findChild<QLabel*>("teachStateStatus")),
          recognition(page.findChild<QLabel*>("teachRecognitionStatus")),
          detail(page.findChild<QLabel*>("teachRecognitionDetail")),
          state_result(page.findChild<QLabel*>("teachStateResult")),
          state_roi(page.findChild<QLabel*>("teachStateRoiLabel")),
          test(page.findChild<QPushButton*>("teachTestButton")),
          reference_list(page.findChild<QListWidget*>("teachReferenceList")),
          state_list(page.findChild<QListWidget*>("teachStateExampleList")),
          diagnostics(page.findChild<QCheckBox*>("teachShowDiagnostics")) {}

    bool valid() const {
        return canvas && teach && name && objects && states && summary && reference_status && state_status &&
               recognition && detail && state_result && state_roi && test && reference_list && state_list && diagnostics;
    }
    void draw(const QRect& roi) {
        if (!teach->isChecked()) {
            teach->click();
        }
        canvas->setSelectionRect(roi);
    }

    ui::ImageSelectionCanvas* canvas;
    QPushButton* teach;
    QLineEdit* name;
    QComboBox* objects;
    QComboBox* states;
    QLabel* summary;
    QLabel* reference_status;
    QLabel* state_status;
    QLabel* recognition;
    QLabel* detail;
    QLabel* state_result;
    QLabel* state_roi;
    QPushButton* test;
    QListWidget* reference_list;
    QListWidget* state_list;
    QCheckBox* diagnostics;
};

}  // namespace

class TeachingUiTests : public QObject {
    Q_OBJECT

private slots:
    void teachingWorkflowSplitterFillsPageAtSupportedWidths() {
        ui::TeachingPage page;
        page.resize(1200, 700);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        page.layout()->activate();
        QCoreApplication::processEvents();

        auto* splitter = page.findChild<QSplitter*>("teachWorkflowSplitter");
        auto* canvas = page.findChild<ui::ImageSelectionCanvas*>("teachCanvas");
        auto* controls = page.findChild<QScrollArea*>("teachControlsScroll");
        QVERIFY(splitter);
        QVERIFY(canvas);
        QVERIFY(controls);
        QVERIFY(page.layout());
        QCOMPARE(page.layout()->geometry(), page.rect());
        QVERIFY(splitter->geometry().width() >= page.width() - 2);
        QVERIFY(canvas->isVisible());
        QVERIFY(controls->isVisible());
        QVERIFY(canvas->width() >= 360);

        page.resize(700, 600);
        page.layout()->activate();
        QCoreApplication::processEvents();
        QCOMPARE(page.width(), 700);
        QCOMPARE(splitter->orientation(), Qt::Vertical);
        QVERIFY(splitter->geometry().width() >= page.width() - 2);
    }

    void canvasMapsMouseDragToOriginalPixels() {
        ui::ImageSelectionCanvas canvas;
        const QImage image = ts::toQImage(ts::sceneWithObject(1, {120, 80}));
        const QImage pristine = image.copy();
        canvas.resize(800, 300);
        canvas.setImage(image);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));

        const ImageViewTransform transform = canvas.viewTransform();
        QVERIFY(transform.isValid());
        const auto widgetPoint = [&](double x, double y) { return transform.toWidgetPoint(QPointF(x, y)).toPoint(); };
        // Selection is ignored until teach mode is on.
        QTest::mousePress(&canvas, Qt::LeftButton, {}, widgetPoint(100, 60));
        QTest::mouseMove(&canvas, widgetPoint(220, 160));
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, widgetPoint(220, 160));
        QVERIFY(canvas.selection().isEmpty());

        canvas.setTeachMode(true);
        QTest::mousePress(&canvas, Qt::LeftButton, {}, widgetPoint(100, 60));
        QTest::mouseMove(&canvas, widgetPoint(220, 160));
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, widgetPoint(220, 160));
        const QRect drawn = canvas.selection();
        QVERIFY2(std::abs(drawn.x() - 100) <= 2 && std::abs(drawn.y() - 60) <= 2 &&
                     std::abs(drawn.width() - 120) <= 3 && std::abs(drawn.height() - 100) <= 3,
                 qPrintable(QString("%1,%2 %3x%4").arg(drawn.x()).arg(drawn.y()).arg(drawn.width()).arg(drawn.height())));

        // Dragging beyond the displayed image clamps to the image rectangle.
        canvas.clearSelection();
        QTest::mousePress(&canvas, Qt::LeftButton, {}, widgetPoint(500, 300));
        const QPoint beyond(canvas.width() + 200, canvas.height() + 200);
        QTest::mouseMove(&canvas, beyond);
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, beyond);
        QVERIFY(QRect(QPoint(0, 0), image.size()).contains(canvas.selection()));
        QCOMPARE(canvas.selection().right() + 1, image.width());
        QCOMPARE(canvas.selection().bottom() + 1, image.height());

        // Pressing in the letterbox margin does not start a selection.
        canvas.clearSelection();
        QTest::mousePress(&canvas, Qt::LeftButton, {}, QPoint(2, 150));
        QTest::mouseMove(&canvas, widgetPoint(300, 200));
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, widgetPoint(300, 200));
        QVERIFY(canvas.selection().isEmpty());

        // Resize, move and cancel.
        QTest::mousePress(&canvas, Qt::LeftButton, {}, widgetPoint(100, 100));
        QTest::mouseMove(&canvas, widgetPoint(200, 180));
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, widgetPoint(200, 180));
        const QRect first = canvas.selection();
        QTest::mousePress(&canvas, Qt::LeftButton, {},
                          transform.toWidgetPoint(QPointF(first.right() + 1, first.bottom() + 1)).toPoint());
        QTest::mouseMove(&canvas, widgetPoint(260, 220));
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, widgetPoint(260, 220));
        QCOMPARE(canvas.selection().topLeft(), first.topLeft());
        QVERIFY(canvas.selection().width() > first.width() + 40);
        const QRect resized = canvas.selection();
        QTest::mousePress(&canvas, Qt::LeftButton, {}, widgetPoint(resized.center().x(), resized.center().y()));
        QTest::mouseMove(&canvas, widgetPoint(resized.center().x() + 50, resized.center().y() + 20));
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, widgetPoint(resized.center().x() + 50, resized.center().y() + 20));
        QCOMPARE(canvas.selection().size(), resized.size());
        QVERIFY(canvas.selection().x() > resized.x() + 40);
        QTest::keyClick(&canvas, Qt::Key_Escape);
        QVERIFY(canvas.selection().isEmpty());

        // Programmatic selections are clamped to the image too.
        canvas.setSelectionRect(QRect(-50, -50, 100000, 100000));
        QCOMPARE(canvas.selection(), QRect(QPoint(0, 0), image.size()));
        // The frozen image is never modified by drawing.
        QCOMPARE(canvas.image(), pristine);
    }

    void teachingWorkflowSurvivesRestart() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QDir dir(directory.path());
        const QString teach_path = ts::writePng(dir, "teach.png", ts::sceneWithObject(1, {120, 80}));
        const QString test_path = ts::writePng(dir, "different.png", ts::sceneWithObject(2, {330, 250}, 8.0, 2.0));
        const QString unrelated_path = ts::writePng(dir, "unrelated.png", ts::unrelatedScene());
        QVERIFY(!teach_path.isEmpty() && !test_path.isEmpty() && !unrelated_path.isEmpty());
        const QString root = dir.filePath("object-references");

        {
            ui::TeachingPage page;  // no camera frame provider: image files only
            page.setStorageRoot(root);
            page.resize(1200, 750);
            page.show();
            QVERIFY(QTest::qWaitForWindowExposed(&page));
            QVERIFY(page.loadImageFile(teach_path));
            Widgets w(page);
            QVERIFY(w.valid());
            auto* save = page.findChild<QPushButton*>("teachSaveButton");

            // Saving before a valid selection exists must fail.
            w.teach->click();
            w.name->setText("CPA_Type_A");
            save->click();
            QVERIFY2(w.reference_status->text().contains("NOT SAVED"), qPrintable(w.reference_status->text()));

            const ImageViewTransform transform = w.canvas->viewTransform();
            const QPoint start = transform.toWidgetPoint(QPointF(118, 78)).toPoint();
            const QPoint end = transform.toWidgetPoint(QPointF(120 + 96 + 2, 80 + 64 + 2)).toPoint();
            QTest::mousePress(w.canvas, Qt::LeftButton, {}, start);
            QTest::mouseMove(w.canvas, end);
            QTest::mouseRelease(w.canvas, Qt::LeftButton, {}, end);
            QVERIFY(!w.canvas->selection().isEmpty());
            save->click();
            QVERIFY2(w.reference_status->text().startsWith("REFERENCE SAVED"), qPrintable(w.reference_status->text()));
            QVERIFY(w.reference_status->text().contains("NOT been verified"));
            QCOMPARE(w.objects->count(), 1);
            QCOMPARE(w.objects->currentText(), QString("CPA_Type_A"));
            QCOMPARE(w.summary->text(), QString("CPA_Type_A — 1 reference example"));

            // Saving the same name again must not overwrite.
            w.teach->click();
            w.name->setText("CPA_Type_A");
            QTest::mousePress(w.canvas, Qt::LeftButton, {}, start);
            QTest::mouseMove(w.canvas, end);
            QTest::mouseRelease(w.canvas, Qt::LeftButton, {}, end);
            save->click();
            QVERIFY2(w.reference_status->text().contains("already exists"), qPrintable(w.reference_status->text()));
            QCOMPARE(w.objects->count(), 1);
        }

        // New page and store instance: the "restart".
        ui::TeachingPage restarted;
        restarted.setStorageRoot(root);
        restarted.resize(1200, 750);
        restarted.show();
        QVERIFY(QTest::qWaitForWindowExposed(&restarted));
        Widgets w(restarted);
        QCOMPARE(w.objects->count(), 1);
        QCOMPARE(w.objects->currentText(), QString("CPA_Type_A"));

        // The teaching image itself is not a valid verification image.
        QVERIFY(restarted.loadImageFile(teach_path));
        runRecognition(restarted, w.test);
        QVERIFY2(w.recognition->text().contains("NOT TESTED"), qPrintable(w.recognition->text()));

        QVERIFY(restarted.loadImageFile(test_path));
        runRecognition(restarted, w.test);
        QVERIFY2(w.recognition->text().contains("RECOGNITION TESTED"), qPrintable(w.recognition->text()));
        const ObjectRecognitionResult& match = restarted.lastResult();
        QCOMPARE(match.status, RecognitionStatus::Match);
        // The drawn ROI started 2 px up and left of the object, so the template origin is offset likewise.
        QVERIFY2(near(match.candidate, {328, 248}), qPrintable(QString("found %1,%2").arg(match.candidate.x).arg(match.candidate.y)));
        QVERIFY(std::abs(match.candidate.width - 100) <= 3 && std::abs(match.candidate.height - 68) <= 3);
        QVERIFY(w.recognition->text().contains("MATCH"));
        QVERIFY(w.detail->text().contains("PROVISIONAL"));
        QVERIFY(w.state_result->text().contains("not configured"));  // no states taught: only identity

        QVERIFY(restarted.loadImageFile(unrelated_path));
        runRecognition(restarted, w.test);
        QCOMPARE(restarted.lastResult().status, RecognitionStatus::NoMatch);
        QVERIFY(w.recognition->text().contains("NO MATCH"));
        QVERIFY(!restarted.loadImageFile(dir.filePath("missing.png")));
    }

    void recognitionWithoutObjectReportsError() {
        QTemporaryDir directory;
        ui::TeachingPage page;
        page.setStorageRoot(QDir(directory.path()).filePath("refs"));
        page.setImage(ts::toQImage(ts::sceneWithObject(2, {310, 270})), "memory");
        page.testRecognition();
        QCOMPARE(page.lastResult().status, RecognitionStatus::Error);
        QVERIFY(page.findChild<QLabel*>("teachRecognitionStatus")->text().contains("ERROR"));
        // No camera, no frame provider: freezing reports it instead of failing.
        page.findChild<QPushButton*>("teachFreezeButton")->click();
        QVERIFY(page.findChild<QLabel*>("teachImageLabel")->text().contains("No camera frame"));
    }

    void multiReferenceAndStateWorkflowSurvivesRestart() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QDir dir(directory.path());
        const QString root = dir.filePath("object-references");
        const cv::Point p1(120, 80);
        const cv::Point p2(300, 200);
        const cv::Point p3(40, 300);
        const QString teach1 = ts::writePng(dir, "teach1.png", ts::sceneWithDevice(1, p1, true));
        const QString teach2 = ts::writePng(dir, "teach2.png", ts::sceneWithDevice(2, p2, false, 6.0));
        const QString teach3 = ts::writePng(dir, "teach3.png", ts::sceneWithDevice(3, p3, true, -6.0));
        const QString closed1 = ts::writePng(dir, "closed1.png", ts::sceneWithDevice(11, {60, 60}, true));
        const QString closed2 = ts::writePng(dir, "closed2.png", ts::sceneWithDevice(12, {350, 250}, true, 10.0));
        const QString open1 = ts::writePng(dir, "open1.png", ts::sceneWithDevice(13, {200, 100}, false));
        const QString open2 = ts::writePng(dir, "open2.png", ts::sceneWithDevice(14, {100, 280}, false, -10.0));
        cv::Mat blend;
        cv::addWeighted(ts::latchTexture(true), 0.5, ts::latchTexture(false), 0.5, 0.0, blend);
        const QString new_closed = ts::writePng(dir, "new_closed.png", ts::sceneWithDevice(99, {333, 222}, true, 5.0, 2.0));
        const QString new_open = ts::writePng(dir, "new_open.png", ts::sceneWithDevice(98, {80, 300}, false, -5.0, 2.0));
        const QString ambiguous = ts::writePng(dir, "ambiguous.png", ts::sceneWithDevice(97, {250, 180}, true, 0.0, 0.0, &blend));
        const QString unrelated = ts::writePng(dir, "unrelated.png", ts::unrelatedScene());

        {
            ui::TeachingPage page;
            page.setStorageRoot(root);
            page.resize(1200, 750);
            page.show();
            QVERIFY(QTest::qWaitForWindowExposed(&page));
            Widgets w(page);
            QVERIFY(w.valid());

            // Reference examples require an object first, and never create new object identities.
            QVERIFY(page.loadImageFile(teach1));
            w.draw(ts::deviceRoi(p1));
            QVERIFY(!page.addReferenceExample());
            QVERIFY(w.reference_status->text().contains("NOT SAVED"));
            w.name->setText("CPA_Type_A");
            QVERIFY(page.saveReference());
            QCOMPARE(w.summary->text(), QString("CPA_Type_A — 1 reference example"));

            QVERIFY(page.loadImageFile(teach2));
            w.draw(ts::deviceRoi(p2));
            QVERIFY(page.addReferenceExample());
            QVERIFY2(w.reference_status->text().startsWith("REFERENCE SAVED"), qPrintable(w.reference_status->text()));
            QVERIFY(w.reference_status->text().contains("Reference_002"));
            QCOMPARE(w.summary->text(), QString("CPA_Type_A — 2 reference examples"));
            QVERIFY(page.loadImageFile(teach3));
            w.draw(ts::deviceRoi(p3));
            QVERIFY(page.addReferenceExample());
            QCOMPARE(w.summary->text(), QString("CPA_Type_A — 3 reference examples"));
            QCOMPARE(w.objects->count(), 1);
            QCOMPARE(w.reference_list->count(), 3);

            // States: any names, no duplicates.
            QVERIFY(page.addState("CLOSED"));
            QVERIFY(page.addState("OPEN"));
            QVERIFY(!page.addState("closed"));
            QVERIFY(w.state_status->text().contains("already exists"));
            QVERIFY(w.summary->text().contains("2 states"));
            QVERIFY(w.state_roi->text().contains("not defined yet"));

            const auto teach_state = [&](const QString& state, const QString& image, cv::Point at) {
                w.states->setCurrentIndex(w.states->findText(state));
                QVERIFY(page.loadImageFile(image));
                w.draw(ts::deviceRoi(at));
                QVERIFY2(page.setObjectRoiFromSelection(), qPrintable(w.state_status->text()));
                if (page.currentObject()->has_state_roi) {
                    // The State ROI is proposed where the taught region lies inside this object.
                    QCOMPARE(w.canvas->selection(), ts::latchRoi(at));
                }
                w.canvas->setSelectionRect(ts::latchRoi(at));
                QVERIFY2(page.addStateExample(), qPrintable(w.state_status->text()));
                QVERIFY(w.state_status->text().startsWith("STATE EXAMPLE SAVED"));
            };
            // An example cannot be saved before the object ROI step, and the label is chosen by the engineer.
            QVERIFY(page.loadImageFile(closed1));
            w.draw(ts::deviceRoi({60, 60}));
            w.states->setCurrentIndex(w.states->findText("CLOSED"));
            QVERIFY(!page.addStateExample());
            QVERIFY(w.state_status->text().contains("Set Object ROI"));
            teach_state("CLOSED", closed1, {60, 60});
            QVERIFY2(w.state_roi->text().contains("36×28"), qPrintable(w.state_roi->text()));
            teach_state("CLOSED", closed2, {350, 250});
            teach_state("OPEN", open1, {200, 100});
            teach_state("OPEN", open2, {100, 280});
            w.states->setCurrentIndex(w.states->findText("CLOSED"));
            QCOMPARE(w.state_list->count(), 2);
            w.states->setCurrentIndex(w.states->findText("OPEN"));
            QCOMPARE(w.state_list->count(), 2);
            QVERIFY(w.summary->text().contains("4 state examples"));

            // A State ROI may extend beyond the object (e.g. an opened part) but must overlap it.
            // A selection with no overlap is rejected and nothing is stored.
            QVERIFY(page.loadImageFile(open1));
            w.draw(ts::deviceRoi({200, 100}));
            QVERIFY(page.setObjectRoiFromSelection());
            w.canvas->setSelectionRect(QRect(20, 20, 50, 28));
            QVERIFY(!page.addStateExample());
            QVERIFY2(w.state_status->text().contains("overlap the object"), qPrintable(w.state_status->text()));
            QCOMPARE(w.state_list->count(), 2);

            // Deleting asks for confirmation; "No" keeps the example, "Yes" removes only that one.
            const QString example_id = w.state_list->item(0)->data(Qt::UserRole).toString();
            DialogAnswer decline(page, QMessageBox::No);
            QVERIFY(!page.removeStateExample(example_id));
            QVERIFY(decline.seen);
            QCOMPARE(w.state_list->count(), 2);
            DialogAnswer accept(page, QMessageBox::Yes);
            QVERIFY(page.removeStateExample(example_id));
            QVERIFY(accept.seen);
            QCOMPARE(w.state_list->count(), 1);
            QVERIFY(w.summary->text().contains("3 state examples"));
            teach_state("OPEN", open1, {200, 100});  // restore the second OPEN example
            QCOMPARE(w.state_list->count(), 2);

            // Reference examples: the parent object survives deleting examples.
            const QString reference_id = w.reference_list->item(2)->data(Qt::UserRole).toString();
            DialogAnswer decline_reference(page, QMessageBox::No);
            QVERIFY(!page.removeReferenceExample(reference_id));
            QVERIFY(decline_reference.seen);
            QCOMPARE(w.reference_list->count(), 3);
            QVERIFY(page.removeReferenceExample(reference_id, true));
            QVERIFY2(w.summary->text().startsWith("CPA_Type_A — 2 reference examples"), qPrintable(w.summary->text()));
            QCOMPARE(w.objects->count(), 1);
            QVERIFY(page.loadImageFile(teach3));  // add it back as a new example
            w.draw(ts::deviceRoi(p3));
            QVERIFY(page.addReferenceExample());
            QVERIFY(w.reference_status->text().contains("Reference_004"));
            QCOMPARE(w.reference_list->count(), 3);
        }

        // ---- restart: a new page and a new store instance ----------------------------------------------
        ui::TeachingPage restarted;
        restarted.setStorageRoot(root);
        restarted.resize(1200, 750);
        restarted.show();
        QVERIFY(QTest::qWaitForWindowExposed(&restarted));
        Widgets w(restarted);
        QVERIFY(w.valid());
        QCOMPARE(w.objects->count(), 1);
        QCOMPARE(w.objects->currentText(), QString("CPA_Type_A"));
        QVERIFY2(w.summary->text().startsWith("CPA_Type_A — 3 reference examples"), qPrintable(w.summary->text()));
        QVERIFY(w.summary->text().contains("2 states (CLOSED, OPEN)"));
        QVERIFY(w.summary->text().contains("4 state examples"));
        QCOMPARE(w.reference_list->count(), 3);
        w.states->setCurrentIndex(w.states->findText("CLOSED"));
        QCOMPARE(w.state_list->count(), 2);
        QVERIFY(w.state_roi->text().contains("36×28"));

        // A teaching image is not accepted as verification.
        QVERIFY(restarted.loadImageFile(closed2));
        runRecognition(restarted, w.test);
        QVERIFY2(w.recognition->text().contains("NOT TESTED"), qPrintable(w.recognition->text()));

        QVERIFY(restarted.loadImageFile(new_closed));
        w.test->click();
        // Matching runs on a worker: the page reports it is busy and blocks a second start meanwhile.
        QVERIFY(restarted.isBusy());
        QVERIFY(!w.test->isEnabled());
        QCOMPARE(w.test->text(), QString("Testing…"));
        QVERIFY(w.recognition->text().contains("RUNNING"));
        restarted.testRecognition();
        QTRY_VERIFY_WITH_TIMEOUT(!restarted.isBusy(), 60000);
        QVERIFY(w.test->isEnabled());
        QCOMPARE(w.test->text(), QString("Test Recognition"));
        QCOMPARE(restarted.lastResult().status, RecognitionStatus::Match);
        QVERIFY(near(restarted.lastResult().candidate, {333, 222}));
        QCOMPARE(restarted.lastStateResult().status, StateStatus::Recognized);
        QCOMPARE(restarted.lastStateResult().state_name, QString("CLOSED"));
        QVERIFY2(w.recognition->text().contains("RECOGNITION TESTED — MATCH"), qPrintable(w.recognition->text()));
        const QString closed_text = w.state_result->text();
        QVERIFY2(closed_text.contains("Object: CPA_Type_A"), qPrintable(closed_text));
        QVERIFY(closed_text.contains("Object recognition: MATCH"));
        QVERIFY(closed_text.contains("Detected reference: Reference_"));
        QVERIFY(closed_text.contains("Predicted state: CLOSED"));
        QVERIFY(closed_text.contains("State scores: CLOSED: 0.9"));
        QVERIFY(closed_text.contains("OPEN: "));
        QVERIFY(closed_text.contains("State result: CLOSED"));
        QVERIFY(!w.detail->text().contains("Per-reference"));  // diagnostics are optional
        w.diagnostics->setChecked(true);
        QVERIFY(w.detail->text().contains("Per-reference best scores"));
        QVERIFY(w.state_result->text().contains("alignment window"));
        w.diagnostics->setChecked(false);

        QVERIFY(restarted.loadImageFile(new_open));
        runRecognition(restarted, w.test);
        QCOMPARE(restarted.lastResult().status, RecognitionStatus::Match);
        QCOMPARE(restarted.lastStateResult().state_name, QString("OPEN"));
        QVERIFY(w.state_result->text().contains("State result: OPEN"));

        // Ambiguous state: the object is found but the state is not invented.
        QVERIFY(restarted.loadImageFile(ambiguous));
        runRecognition(restarted, w.test);
        QCOMPARE(restarted.lastResult().status, RecognitionStatus::Match);
        QCOMPARE(restarted.lastStateResult().status, StateStatus::Unknown);
        QVERIFY2(w.state_result->text().contains("State result: UNKNOWN"), qPrintable(w.state_result->text()));
        QVERIFY(w.state_result->text().contains("Predicted state: UNKNOWN"));

        // Unrelated image: no object, no state comparison.
        QVERIFY(restarted.loadImageFile(unrelated));
        runRecognition(restarted, w.test);
        QCOMPARE(restarted.lastResult().status, RecognitionStatus::NoMatch);
        QCOMPARE(restarted.lastStateResult().status, StateStatus::Unknown);
        QVERIFY(restarted.lastStateResult().scores.empty());
        QVERIFY(w.recognition->text().contains("NO MATCH"));
        QVERIFY(w.state_result->text().contains("State result: UNKNOWN"));

        // Provisional criteria are editable, stored with the object and survive another restart.
        auto* separation = restarted.findChild<QDoubleSpinBox*>("teachStateMinSeparation");
        QVERIFY(separation);
        separation->setValue(0.15);
        QVERIFY(restarted.applyCriteria());
        ui::TeachingPage third;
        third.setStorageRoot(root);
        QCOMPARE(third.currentObject()->state.min_separation, 0.15);
    }

    void legacyMvp1ObjectsWorkThroughThePage() {
        QTemporaryDir directory;
        const QDir dir(directory.path());
        const QString root = dir.filePath("object-references");
        const cv::Point p(120, 80);
        ts::writeLegacyReference(root, "0dd7f2dc-768a-4b67-8a60-b5ecb21a05d8", "Serial_2",
                                 ts::sceneWithObject(1, p), cv::Rect(p.x, p.y, 96, 64), 0.9);
        const QString different = ts::writePng(dir, "different.png", ts::sceneWithObject(2, {330, 250}, 8.0, 2.0));

        ui::TeachingPage page;
        page.setStorageRoot(root);
        page.resize(1200, 750);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        Widgets w(page);
        QCOMPARE(w.objects->count(), 1);
        QCOMPARE(w.summary->text(), QString("Serial_2 — 1 reference example"));
        QVERIFY(page.loadImageFile(different));
        runRecognition(page, w.test);
        QCOMPARE(page.lastResult().status, RecognitionStatus::Match);
        QVERIFY(near(page.lastResult().candidate, {330, 250}));
        QVERIFY(w.detail->text().contains("threshold 0.90"));

        // Extending the old object upgrades it without losing the original reference.
        QVERIFY(page.addState("OPEN"));
        QVERIFY(QFileInfo::exists(QDir(root).filePath("0dd7f2dc-768a-4b67-8a60-b5ecb21a05d8/reference.v1.json")));
        QCOMPARE(w.reference_list->count(), 1);
        QVERIFY(w.reference_list->item(0)->text().startsWith("Reference_001"));
        // The last remaining reference cannot be deleted; the object stays.
        QVERIFY(!page.removeReferenceExample(w.reference_list->item(0)->data(Qt::UserRole).toString(), true));
        QVERIFY(w.reference_status->text().contains("at least one"));
        QCOMPARE(w.objects->count(), 1);
        QVERIFY(page.removeObject(true));
        QCOMPARE(w.objects->count(), 0);
        QVERIFY(w.summary->text().contains("No object selected"));
    }

    void staleRecognitionResultIsDiscarded() {
        QTemporaryDir directory;
        const QDir dir(directory.path());
        const QString root = dir.filePath("object-references");
        const ReferenceStore store(root);
        ts::teachDevice(store);
        const QString scene = ts::writePng(dir, "scene.png", ts::sceneWithDevice(99, {333, 222}, true));
        const QString other = ts::writePng(dir, "other.png", ts::unrelatedScene());

        ui::TeachingPage page;
        page.setStorageRoot(root);
        page.resize(1200, 750);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        Widgets w(page);
        QVERIFY(page.loadImageFile(scene));
        w.test->click();
        QVERIFY(page.isBusy());
        // The engineer opens another image before the worker finishes: the old outcome must not be shown.
        QVERIFY(page.loadImageFile(other));
        QTRY_VERIFY_WITH_TIMEOUT(!page.isBusy(), 60000);
        QVERIFY2(w.recognition->text().contains("NOT TESTED"), qPrintable(w.recognition->text()));
        QVERIFY(w.state_result->text().isEmpty());
        QVERIFY(w.test->isEnabled());
        runRecognition(page, w.test);
        QCOMPARE(page.lastResult().status, RecognitionStatus::NoMatch);
        QVERIFY(w.recognition->text().contains("NO MATCH"));
    }

    void examplesCanBeInspected() {
        QTemporaryDir directory;
        const QDir dir(directory.path());
        const QString root = dir.filePath("object-references");
        const ReferenceStore store(root);
        const ts::TaughtDevice taught = ts::teachDevice(store);

        ui::TeachingPage page;
        page.setStorageRoot(root);
        page.resize(1200, 750);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        Widgets w(page);
        QCOMPARE(w.reference_list->count(), 3);
        w.states->setCurrentIndex(w.states->findText("CLOSED"));
        QCOMPARE(w.state_list->count(), 2);

        bool reference_viewer_seen = false;
        bool state_viewer_seen = false;
        w.reference_list->setCurrentRow(1);
        QTimer::singleShot(0, &page, [&] {
            if (auto* viewer = page.findChild<QDialog*>("teachExampleViewer")) {
                auto* canvas = viewer->findChild<ui::ImageSelectionCanvas*>("teachExampleViewerCanvas");
                reference_viewer_seen = canvas && canvas->image().width() == ts::kSceneWidth;
                viewer->reject();
            }
        });
        page.findChild<QPushButton*>("teachViewReferenceButton")->click();
        QVERIFY(reference_viewer_seen);

        w.state_list->setCurrentRow(0);
        QTimer::singleShot(0, &page, [&] {
            if (auto* viewer = page.findChild<QDialog*>("teachExampleViewer")) {
                state_viewer_seen = viewer->findChild<ui::ImageSelectionCanvas*>("teachExampleViewerCanvas") != nullptr;
                viewer->reject();
            }
        });
        page.findChild<QPushButton*>("teachViewStateExampleButton")->click();
        QVERIFY(state_viewer_seen);
        // Without a selection the viewer explains instead of opening.
        w.state_list->setCurrentRow(-1);
        page.findChild<QPushButton*>("teachViewStateExampleButton")->click();
        QVERIFY(w.state_status->text().contains("CANNOT VIEW"));
    }
};

QTEST_MAIN(TeachingUiTests)
#include "teaching_ui_tests.moc"

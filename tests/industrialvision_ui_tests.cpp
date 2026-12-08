#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QDoubleSpinBox>
#include <QDial>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QImage>
#include <QInputDialog>
#include <QPainter>
#include <QSpinBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSplitter>
#include <QTableWidget>
#include <QTabWidget>
#include <QTest>
#include <QTimer>
#include <QTemporaryDir>
#include <QDir>
#include <QWheelEvent>
#include <QSettings>
#include <QScopeGuard>

#include <algorithm>
#include <array>

#include "industrialvision/camera/camera_manager.hpp"
#include "industrialvision/ui/main_window.hpp"
#include "industrialvision/ui/i18n.hpp"
#include "industrialvision/ui/image_selection_canvas.hpp"
#include "industrialvision/teaching/reference_store.hpp"
#include "industrialvision/teaching/roi_geometry.hpp"
#include "industrialvision/inspection/recipe_evaluator.hpp"
#include <QStandardPaths>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include "industrialvision/database/repositories.hpp"

class IndustrialVisionUiTests : public QObject {
    Q_OBJECT

private slots:
    void init() {
        QSettings().setValue("production/scan_linkage_enabled", false);
        industrialvision::i18n::setLanguage(industrialvision::i18n::Language::English);
        static bool i18n_installed = false;
        if (!i18n_installed) {
            industrialvision::i18n::install(*qApp);
            i18n_installed = true;
        }
    }

    void cleanup() {
        QSettings().setValue("production/scan_linkage_enabled", false);
        industrialvision::i18n::setLanguage(industrialvision::i18n::Language::English);
    }

    void cameraProfilePersistsAcrossWindows() {
        QSettings settings;
        const QStringList keys{"profile", "resolution", "fps", "preview_fps", "threads", "buffers", "device",
                               "devices/defaults/resolution"};
        QList<QVariant> previous;
        settings.beginGroup("camera");
        for (const auto& key : keys) {
            previous.append(settings.value(key));
        }
        const int previous_threads = cv::getNumThreads();
        const auto restore = qScopeGuard([&] {
            for (qsizetype i = 0; i < keys.size(); ++i) {
                if (previous[i].isValid()) {
                    settings.setValue(keys[i], previous[i]);
                } else {
                    settings.remove(keys[i]);
                }
            }
            settings.sync();
            cv::setNumThreads(previous_threads);
        });

        for (bool apply : {true, false}) {
            industrialvision::ui::MainWindow window(nullptr, false);
            window.findChild<QPushButton*>("navDiagnostics")->click();
            auto* open = window.findChild<QPushButton*>("cameraSettingsButton");
            QVERIFY(open);
            QTimer watchdog;
            watchdog.setSingleShot(true);
            QObject::connect(&watchdog, &QTimer::timeout, [] {
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    dialog->reject();
                }
                QFAIL("Camera settings dialog timed out");
            });
            watchdog.start(3000);
            QTimer::singleShot(0, [apply] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                auto* profile = dialog->findChild<QComboBox*>("cameraPerformanceProfile");
                auto* resolution = dialog->findChild<QComboBox*>("cameraCaptureResolution");
                QVERIFY(profile);
                QVERIFY(resolution);
                auto* rotate = dialog->findChild<QPushButton*>("cameraRotateButton");
                QVERIFY(rotate);
                for (int angle : {90, 180, 270, 0}) {
                    rotate->click();
                    QVERIFY(rotate->text().endsWith(QString("(%1°)").arg(angle)));
                }
                if (apply) {
                    profile->setCurrentIndex(1);
                    dialog->findChild<QPushButton*>("restoreCameraProfileDefaults")->click();
                    dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
                } else {
                    QCOMPARE(profile->currentIndex(), 1);
                    QCOMPARE(resolution->currentText(), QString("1280×720"));
                    dialog->reject();
                }
            });
            open->click();
        }
        settings.sync();
        QCOMPARE(settings.value("fps").toInt(), 15);
        QCOMPARE(settings.value("preview_fps").toInt(), 15);
        QCOMPARE(settings.value("threads").toInt(), 3);
        QCOMPARE(settings.value("buffers").toInt(), 4);
    }

    void storageFoldersPersistAndDatabaseRelocationKeepsHistory() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QSettings settings;
        const QStringList keys{"storage/database_folder", "storage/pass_folder", "storage/reject_folder",
                               "storage/evidence_scale_percent"};
        QList<QVariant> old_values;
        for (const QString& key : keys) {
            old_values.append(settings.value(key));
        }
        const auto restore_settings = qScopeGuard([&] {
            for (qsizetype i = 0; i < keys.size(); ++i) {
                if (old_values[i].isValid()) {
                    settings.setValue(keys[i], old_values[i]);
                } else {
                    settings.remove(keys[i]);
                }
            }
            settings.sync();
        });
        const QString source = directory.filePath("industrialvision.sqlite3");
        industrialvision::database::DatabaseManager original(source.toStdString());
        QVERIFY(original.initializeSchema());
        industrialvision::database::ResultRepository results(original);
        QVERIFY(results.createResult("storage-test", "recipe", "product", "Product", true, 100, "TEST_PASS", ""));
        settings.setValue(keys[0], directory.path());
        settings.remove(keys[1]);
        settings.remove(keys[2]);
        settings.sync();
        for (const QString& folder : {"passed", "rejected", "new-db"}) {
            QVERIFY(QDir(directory.path()).mkdir(folder));
        }

        const QString destination = directory.filePath("new-db/industrialvision.sqlite3");
        {
            industrialvision::ui::MainWindow window(nullptr, false);
            window.findChild<QPushButton*>("navAdministration")->click();
            const auto choose = [&](const char* button, const char* folder, bool confirm_database) {
                QTimer watchdog;
                watchdog.setSingleShot(true);
                QObject::connect(&watchdog, &QTimer::timeout, [] {
                    if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                        const auto* message = qobject_cast<QMessageBox*>(modal);
                        const QString detail = message ? message->text() : modal->windowTitle();
                        modal->reject();
                        QFAIL(qPrintable(QString("Storage folder dialog did not close: %1").arg(detail)));
                    }
                    QFAIL("Storage folder dialog did not close");
                });
                watchdog.start(3000);
                QTimer::singleShot(0, [&directory, folder, confirm_database] {
                    auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dialog);
                    auto* filename = dialog->findChild<QLineEdit*>("fileNameEdit");
                    QVERIFY(filename);
                    filename->setText(directory.filePath(folder));
                    QCOMPARE(dialog->selectedFiles(), QStringList{directory.filePath(folder)});
                    if (confirm_database) {
                        QTimer::singleShot(0, [] {
                            auto* question = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                            QVERIFY(question);
                            question->button(QMessageBox::Yes)->click();
                        });
                    }
                    QVERIFY(QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection));
                });
                window.findChild<QPushButton*>(button)->click();
            };
            choose("passStoragePathChoose", "passed", false);
            choose("rejectStoragePathChoose", "rejected", false);
            choose("databaseStoragePathChoose", "new-db", true);
            QCOMPARE(window.findChild<QLineEdit*>("databaseStoragePath")->text(), destination);
            window.findChild<QComboBox*>("evidenceImageScale")->setCurrentIndex(
                window.findChild<QComboBox*>("evidenceImageScale")->findData(50));
            QTimer::singleShot(0, [] {
                if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    message->accept();
                }
            });
            window.findChild<QPushButton*>("applyEvidenceImageScale")->click();
            QCOMPARE(settings.value(keys[3]).toInt(), 50);
            window.findChild<QPushButton*>("navHistory")->click();
            QCOMPARE(window.findChild<QTableWidget*>("inspectionHistoryTable")->rowCount(), 1);
        }

        industrialvision::ui::MainWindow reopened(nullptr, false);
        QCOMPARE(reopened.findChild<QLineEdit*>("databaseStoragePath")->text(), destination);
        QCOMPARE(reopened.findChild<QLineEdit*>("passStoragePath")->text(), directory.filePath("passed"));
        QCOMPARE(reopened.findChild<QLineEdit*>("rejectStoragePath")->text(), directory.filePath("rejected"));
        auto* evidence_scale = reopened.findChild<QComboBox*>("evidenceImageScale");
        QVERIFY(evidence_scale);
        QCOMPARE(evidence_scale->currentData().toInt(), 50);
        reopened.findChild<QPushButton*>("navHistory")->click();
        QCOMPARE(reopened.findChild<QTableWidget*>("inspectionHistoryTable")->rowCount(), 1);
        QCOMPARE(original.queryCount("SELECT COUNT(*) FROM inspection_results"), 1);
    }

    void temporaryHandToolRestoresPreviousMode_data() {
        QTest::addColumn<bool>("recipe_rules");
        QTest::newRow("Object Teaching") << false;
        QTest::newRow("Recipe Rules") << true;
    }

    void temporaryHandToolRestoresPreviousMode() {
        QFETCH(bool, recipe_rules);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        industrialvision::ui::MainWindow window(nullptr, false, directory.filePath("pan.sqlite3"));
        window.show();
        window.findChild<QPushButton*>("navEngineer")->click();
        auto* tabs = window.findChild<QTabWidget*>("engineerTabs");
        if (recipe_rules) {
            tabs->setCurrentIndex(tabs->count() - 1);
        }
        auto* canvas = window.findChild<industrialvision::ui::ImageSelectionCanvas*>(
            recipe_rules ? "recipeRulesCanvas" : "teachCanvas");
        auto* hand = window.findChild<QPushButton*>(recipe_rules ? "recipePanButton" : "teachPanButton");
        QVERIFY(canvas && hand && canvas->isVisible() && hand->isVisible());
        QImage image(1000, 800, QImage::Format_RGB32);
        image.fill(Qt::black);
        canvas->setImage(image);
        canvas->setTeachMode(true);
        canvas->zoomIn();
        canvas->zoomIn();
        const QRect selection(210, 180, 60, 60);
        canvas->setSelectionRect(selection);

        for (const bool hand_selected : {false, true}) {
            QCOMPARE(hand->isChecked(), hand_selected);
            const auto view_before = canvas->viewTransform().viewRect();
            const QPoint start = canvas->viewTransform().displayRect().center().toPoint();
            const QPoint end = start + QPoint(30, 25);
            QTest::mousePress(canvas, Qt::MiddleButton, {}, start);
            QCOMPARE(canvas->cursor().shape(), Qt::ClosedHandCursor);
            QTest::mouseMove(canvas, end);
            QTest::mouseRelease(canvas, Qt::MiddleButton, {}, end);
            QVERIFY(canvas->viewTransform().viewRect().topLeft() != view_before.topLeft());
            QCOMPARE(canvas->selection(), selection);
            QCOMPARE(hand->isChecked(), hand_selected);
            QCOMPARE(canvas->cursor().shape(), hand_selected ? Qt::OpenHandCursor : Qt::CrossCursor);
            QTest::mouseClick(hand, Qt::LeftButton);
        }
        QVERIFY(!hand->isChecked());
        const QPoint start = canvas->viewTransform().displayRect().center().toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, start);
        QTest::mouseMove(canvas, start + QPoint(35, 25));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, start + QPoint(35, 25));
        QVERIFY(canvas->selection() != selection);
        QVERIFY(!canvas->selection().isEmpty());
    }

    void recipeRulesWorkspaceSupportsZoomPanAndSideControls() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        industrialvision::ui::MainWindow window(nullptr, false,
                                                QDir(directory.path()).filePath("workspace.sqlite3"));
        window.resize(1400, 900);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.findChild<QPushButton*>("navEngineer")->click();
        auto* tabs = window.findChild<QTabWidget*>("engineerTabs");
        QVERIFY(tabs);
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->tabText(i) == "Recipe Rules") tabs->setCurrentIndex(i);
        }
        QApplication::processEvents();
        auto* workspace = window.findChild<QSplitter*>("recipeRulesWorkspaceSplitter");
        auto* canvas = window.findChild<industrialvision::ui::ImageSelectionCanvas*>("recipeRulesCanvas");
        auto* scroll = window.findChild<QScrollArea*>("recipeRulesControlsScroll");
        auto* inspections = window.findChild<QTableWidget*>("presenceRulesTable");
        auto* results = window.findChild<QTableWidget*>("completeRecipeResultsTable");
        auto* advanced = window.findChild<QTableWidget*>("inspectionRulesTable");
        auto* save = window.findChild<QPushButton*>("presenceSaveRuleButton");
        auto* add = window.findChild<QPushButton*>("presenceAddInspectionButton");
        auto* test = window.findChild<QPushButton*>("presenceTestRuleButton");
        QVERIFY(workspace && canvas && scroll && inspections && results && advanced && save && add && test);
        QVERIFY(scroll->isAncestorOf(inspections));
        QVERIFY(scroll->isAncestorOf(results));
        QVERIFY(scroll->isAncestorOf(advanced));
        QVERIFY(canvas->height() > workspace->height() * 3 / 4);
        QVERIFY(inspections->viewport()->height() >= 8 * inspections->verticalHeader()->defaultSectionSize());
        QVERIFY(scroll->verticalScrollBar()->maximum() > 0);
        auto* form = save->parentWidget()->findChild<QFormLayout*>();
        QVERIFY(form);
        int save_row, add_row, test_row;
        QFormLayout::ItemRole role;
        form->getWidgetPosition(save, &save_row, &role);
        form->getWidgetPosition(add, &add_row, &role);
        form->getWidgetPosition(test, &test_row, &role);
        QVERIFY(save_row + 1 == add_row && add_row + 1 == test_row);

        QImage image(800, 600, QImage::Format_RGB32);
        image.fill(Qt::black);
        canvas->setImage(image);
        canvas->setTeachMode(true);
        canvas->setSelectionRect(QRect(300, 250, 80, 60));
        const QRect original_selection = canvas->selection();
        window.findChild<QPushButton*>("recipeZoomInButton")->click();
        QVERIFY(canvas->viewTransform().viewRect().width() < image.width());
        const QRectF after_button = canvas->viewTransform().viewRect();
        const QPointF center = canvas->rect().center();
        QWheelEvent wheel(center, canvas->mapToGlobal(center.toPoint()), QPoint(), QPoint(0, 120),
                          Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &wheel);
        QVERIFY(canvas->viewTransform().viewRect().width() < after_button.width());
        QWheelEvent wheel_down(center, canvas->mapToGlobal(center.toPoint()), QPoint(), QPoint(0, -120),
                               Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &wheel_down);
        QVERIFY(std::abs(canvas->viewTransform().viewRect().width() - after_button.width()) < 0.01);
        QApplication::sendEvent(canvas, &wheel);
        const QRectF before_pan = canvas->viewTransform().viewRect();
        window.findChild<QPushButton*>("recipePanButton")->click();
        const QPoint start = canvas->viewTransform().displayRect().center().toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, start);
        QTest::mouseMove(canvas, start + QPoint(40, 30));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, start + QPoint(40, 30));
        QVERIFY(canvas->viewTransform().viewRect().x() < before_pan.x());
        QVERIFY(canvas->viewTransform().viewRect().y() < before_pan.y());
        QCOMPARE(canvas->selection(), original_selection);
        window.findChild<QPushButton*>("recipePanButton")->click();
        const auto transform = canvas->viewTransform();
        const QPointF first = transform.viewRect().topLeft() + QPointF(20, 20);
        const QPointF last = first + QPointF(60, 50);
        QTest::mousePress(canvas, Qt::LeftButton, {}, transform.toWidgetPoint(first).toPoint());
        QTest::mouseMove(canvas, transform.toWidgetPoint(last).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, transform.toWidgetPoint(last).toPoint());
        QVERIFY(std::abs(canvas->selection().x() - first.x()) <= 2);
        QVERIFY(std::abs(canvas->selection().y() - first.y()) <= 2);
        QVERIFY(std::abs(canvas->selection().width() - 60) <= 3);
        const QRect zoomed_selection = canvas->selection();
        window.findChild<QPushButton*>("recipeZoomOutButton")->click();
        QVERIFY(canvas->viewTransform().viewRect().width() > before_pan.width());
        window.findChild<QPushButton*>("recipeZoomFitButton")->click();
        QCOMPARE(canvas->viewTransform().viewRect(), QRectF(0, 0, image.width(), image.height()));
        QCOMPARE(canvas->selection(), zoomed_selection);
        inspections->setRowCount(12);
        QApplication::processEvents();
        QVERIFY(inspections->verticalScrollBar()->maximum() > 0);
    }

    void visualRecipeRulesEditorIsAvailableWithoutCamera() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        industrialvision::ui::MainWindow window(nullptr, false,
                                                QDir(directory.path()).filePath("recipe-editor.sqlite3"));
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        auto* tabs = window.findChild<QTabWidget*>("engineerTabs");
        QVERIFY(tabs);
        int recipe_rules_index = -1;
        for (int index = 0; index < tabs->count(); ++index) {
            if (tabs->tabText(index) == "Recipe Rules") {
                recipe_rules_index = index;
                break;
            }
        }
        QVERIFY(recipe_rules_index >= 0);
        tabs->setCurrentIndex(recipe_rules_index);
        QVERIFY(window.findChild<QWidget*>("recipeRulesCanvas"));
        QVERIFY(window.findChild<QLineEdit*>("presenceVisualName"));
        QVERIFY(window.findChild<QComboBox*>("presenceVisualObject"));
        QVERIFY(window.findChild<QDoubleSpinBox*>("presenceVisualThreshold"));
        QVERIFY(window.findChild<QSpinBox*>("presenceVisualToleranceX"));
        QVERIFY(window.findChild<QSpinBox*>("presenceVisualToleranceY"));
        QVERIFY(window.findChild<QSpinBox*>("presenceVisualSearchMarginX"));
        QVERIFY(window.findChild<QSpinBox*>("presenceVisualSearchMarginY"));
        QVERIFY(window.findChild<QPushButton*>("presencePlaceObjectButton"));
        QVERIFY(window.findChild<QPushButton*>("presenceDrawRoiButton"));
        QVERIFY(window.findChild<QPushButton*>("testCompleteRecipeButton"));
        QVERIFY(window.findChild<QTableWidget*>("completeRecipeResultsTable"));
        QVERIFY(window.findChild<QPushButton*>("presenceSaveRuleButton"));
        QVERIFY(window.findChild<QPushButton*>("presenceTestRuleButton"));
        QVERIFY(window.findChild<QTableWidget*>("presenceRulesTable"));
        QVERIFY(window.findChild<QTableWidget*>("inspectionRulesTable"));
    }

    void engineerLabOpensObjectTeaching_data() {
        QTest::addColumn<bool>("spanish");
        QTest::addColumn<QString>("tab_title");
        QTest::newRow("English") << false << QStringLiteral("Object Teaching");
        QTest::newRow("Spanish") << true << QStringLiteral("Enseñanza de objetos");
    }

    void engineerLabOpensObjectTeaching() {
        QFETCH(bool, spanish);
        QFETCH(QString, tab_title);
        using industrialvision::i18n::Language;
        industrialvision::i18n::setLanguage(spanish ? Language::Spanish : Language::English);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        industrialvision::ui::MainWindow window(nullptr, false,
                                                QDir(directory.path()).filePath("teach.sqlite3"));
        window.show();
        auto* engineer = window.findChild<QPushButton*>("navEngineer");
        auto* tabs = window.findChild<QTabWidget*>("engineerTabs");
        auto* teaching = window.findChild<QWidget*>("teachingPage");
        QVERIFY(engineer && tabs && teaching);
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(engineer, Qt::LeftButton);
        QCOMPARE(tabs->currentWidget(), teaching);
        QCOMPARE(tabs->tabText(tabs->currentIndex()), tab_title);
        auto* canvas = window.findChild<QWidget*>("teachCanvas");
        QVERIFY(canvas && canvas->isVisible());
        tabs->setCurrentIndex(tabs->count() - 1);
        QVERIFY(tabs->currentWidget() != teaching);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        QTest::mouseClick(engineer, Qt::LeftButton);
        QCOMPARE(tabs->currentWidget(), teaching);
        QVERIFY(canvas->isVisible());
        auto* freeze = window.findChild<QPushButton*>("teachFreezeButton");
        QVERIFY(freeze);
        freeze->click();  // No camera running: must report, not crash.
        QTRY_COMPARE(window.findChild<QLabel*>("teachImageLabel")->text(),
                     industrialvision::i18n::translate(
                         "No camera frame available. Open an image file instead."));
    }

    void administratorOverlaySettingsApplyAndPersist() {
        const QString label_key = "ui/overlay_label_px";
        const QString box_key = "ui/overlay_box_px";
        QSettings settings;
        const QVariant old_label = settings.value(label_key);
        const QVariant old_box = settings.value(box_key);
        const auto restore = qScopeGuard([&] {
            settings.remove(label_key);
            settings.remove(box_key);
            if (old_label.isValid()) {
                settings.setValue(label_key, old_label);
            }
            if (old_box.isValid()) {
                settings.setValue(box_key, old_box);
            }
        });
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto database_path = directory.filePath("overlays.sqlite3");
        {
            industrialvision::ui::MainWindow window(nullptr, false, database_path);
            auto* label_size = window.findChild<QSpinBox*>("overlayLabelSize");
            auto* box_width = window.findChild<QSpinBox*>("overlayBoxWidth");
            QVERIFY(label_size && box_width);
            label_size->setValue(24);
            box_width->setValue(5);
            for (const char* name : {"teachCanvas", "recipeRulesCanvas"}) {
                auto* canvas = window.findChild<industrialvision::ui::ImageSelectionCanvas*>(name);
                QVERIFY(canvas);
                QCOMPARE(canvas->markerAppearance().label_pixels, 24);
                QCOMPARE(canvas->markerAppearance().stroke_pixels, 5);
            }
        }
        industrialvision::ui::MainWindow reopened(nullptr, false, database_path);
        QCOMPARE(reopened.findChild<QSpinBox*>("overlayLabelSize")->value(), 24);
        QCOMPARE(reopened.findChild<QSpinBox*>("overlayBoxWidth")->value(), 5);
        for (const char* name : {"teachCanvas", "recipeRulesCanvas"}) {
            auto* canvas = reopened.findChild<industrialvision::ui::ImageSelectionCanvas*>(name);
            QVERIFY(canvas);
            QCOMPARE(canvas->markerAppearance().label_pixels, 24);
            QCOMPARE(canvas->markerAppearance().stroke_pixels, 5);
        }
    }

    void navigationChangesPages() {
        industrialvision::ui::MainWindow window(nullptr, false);
        window.show();
        auto* scale = window.findChild<QComboBox*>("uiScaleSelector");
        QVERIFY(scale);
        auto* camera_selector = window.findChild<QComboBox*>("cameraDeviceSelector");
        QVERIFY(camera_selector);
        QCOMPARE(camera_selector->currentText(), QString("No video input available"));
        QVERIFY(window.findChild<QPushButton*>("refreshCameraDevicesButton"));
        QTest::mouseClick(window.findChild<QPushButton*>("refreshCameraDevicesButton"), Qt::LeftButton);
        QVERIFY(camera_selector->isEnabled());
        QCOMPARE(window.currentPageIndex(), 0);
        QCOMPARE(scale->count(), 3);
        scale->setCurrentIndex(2);
        QCOMPARE(scale->currentData().toDouble(), 0.8);
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        auto* recipes_button = window.findChild<QPushButton*>("navRecipes");
        QVERIFY(recipes_button);

        QTest::mouseClick(recipes_button, Qt::LeftButton);
        QCOMPARE(window.currentPageIndex(), 1);
        QVERIFY(recipes_button->isChecked());
        QTest::mouseClick(window.findChild<QPushButton*>("navProduction"), Qt::LeftButton);
        QTRY_VERIFY(window.findChild<QLineEdit*>("barcodeInput")->hasFocus());
        QTest::mouseClick(camera_selector, Qt::LeftButton);
        QTRY_VERIFY(camera_selector->view()->isVisible());
        camera_selector->hidePopup();
    }

    void cameraDropdownCanSelectAnInput_data() {
        QTest::addColumn<bool>("spanish");
        QTest::newRow("English") << false;
        QTest::newRow("Spanish") << true;
    }

    void cameraDropdownCanSelectAnInput() {
        QFETCH(bool, spanish);
        using industrialvision::i18n::Language;
        industrialvision::i18n::setLanguage(spanish ? Language::English : Language::Spanish);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        industrialvision::ui::MainWindow window(nullptr, false, directory.filePath("camera.sqlite3"));
        window.showMaximized();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navAdministration"), Qt::LeftButton);
        QCOMPARE(window.currentPageIndex(), 5);
        auto* language_toggle = window.findChild<QCheckBox*>("languageToggle");
        QVERIFY(language_toggle);
        language_toggle->setChecked(spanish);
        QCOMPARE(industrialvision::i18n::language(), spanish ? Language::Spanish : Language::English);
        QTest::mouseClick(window.findChild<QPushButton*>("navProduction"), Qt::LeftButton);
        QCOMPARE(window.currentPageIndex(), 0);
        auto* selector = window.findChild<QComboBox*>("cameraDeviceSelector");
        QVERIFY(selector);
        selector->addItem("IMX477", "imx477");
        const QString device_id = "v4l2:/dev/industrialvision-test-device";
        selector->addItem("USB microscope", device_id);
        QCoreApplication::processEvents();

        QTest::mouseClick(selector, Qt::LeftButton);
        auto* view = selector->view();
        QVERIFY(view->isVisible());
        const QSize popup_size = view->window()->size();
        QCoreApplication::processEvents();
        QCOMPARE(view->window()->size(), popup_size);
        const int device_index = selector->findData(device_id);
        const QPoint target = view->visualRect(selector->model()->index(device_index, 0)).center();
        QVERIFY(view->viewport()->rect().contains(target));
        QTest::qWait(QApplication::doubleClickInterval() + 1);
        QTest::mouseMove(view->viewport(), target);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, target);
        QCOMPARE(selector->currentData().toString(), device_id);
        QVERIFY(!view->isVisible());
    }

    void raspberryPiCameraAppearsInProductionSelector() {
        industrialvision::camera::CameraManager discovery;
        const auto devices = discovery.enumerate();
        const auto sensor = std::find_if(devices.begin(), devices.end(), [](const auto& device) {
            return device.id.find("/imx477@") != std::string::npos;
        });
        if (sensor == devices.end()) {
            QSKIP("No IMX477 camera accessible to this session.");
        }
        industrialvision::i18n::setLanguage(industrialvision::i18n::Language::Spanish);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        industrialvision::ui::MainWindow window(nullptr, true, directory.filePath("camera.sqlite3"));
        window.show();

        auto* selector = window.findChild<QComboBox*>("cameraDeviceSelector");
        auto* status = window.findChild<QLabel*>("cameraStatus");
        QVERIFY(selector);
        QVERIFY(status);
        const auto sensor_id = QString::fromStdString(sensor->id);
        QTRY_VERIFY(selector->findData(sensor_id) >= 0);
        for (int i = 0; i < selector->count(); ++i) {
            QVERIFY(!selector->itemText(i).startsWith("rp1-cfe"));
            QVERIFY(!selector->itemText(i).startsWith("pispbe"));
        }
        QTest::mouseClick(selector, Qt::LeftButton);
        QTRY_VERIFY(selector->view()->isVisible());
        selector->hidePopup();
        selector->setCurrentIndex(selector->findData(sensor_id));
        QTRY_VERIFY_WITH_TIMEOUT(status->property("ready").toBool(), 5000);
    }

    void applyingObjectAsRoiKeepsLiveCameraSource() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("live-vision.sqlite3");
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("live-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("Live Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("live-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.setVisionLabVisible(true);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);

        auto* camera = window.findChild<industrialvision::camera::CameraManager*>();
        QVERIFY(camera);
        QImage first_frame(120, 100, QImage::Format_RGB32);
        first_frame.fill(Qt::black);
        {
            QPainter painter(&first_frame);
            painter.fillRect(QRect(20, 20, 30, 30), Qt::red);
        }
        QVERIFY(QMetaObject::invokeMethod(
            camera, "frameReady", Qt::DirectConnection,
            Q_ARG(QImage, first_frame), Q_ARG(quint64, 1), Q_ARG(qint64, 1)));
        auto* vision_result = window.findChild<QLabel*>("visionResult");
        QTRY_VERIFY(vision_result->text().contains("1 raw contours"));

        auto* objects = window.findChild<QTableWidget*>("detectedObjectsTable");
        QCOMPARE(objects->rowCount(), 1);
        objects->selectRow(0);
        QTest::mouseClick(window.findChild<QPushButton*>("useObjectRoiButton"), Qt::LeftButton);
        QVERIFY(window.findChild<QCheckBox*>("visionRoiEnabled")->isChecked());

        QImage next_frame(120, 100, QImage::Format_RGB32);
        next_frame.fill(Qt::black);
        QVERIFY(QMetaObject::invokeMethod(
            camera, "frameReady", Qt::DirectConnection,
            Q_ARG(QImage, next_frame), Q_ARG(quint64, 2), Q_ARG(qint64, 2)));
        QTRY_VERIFY(vision_result->text().contains("0 raw contours"));
    }

    // Teach -> assign to ROI -> save rule -> activate -> scan -> evaluate three objects -> evidence.
    void serialScanEvaluatesAllConfiguredObjectRulesAndSavesEvidence() {
        namespace teaching = industrialvision::teaching;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());

        const QString library_root = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                         .filePath("object-references");
        QDir(library_root).removeRecursively();
        const teaching::ReferenceStore store(library_root);

        const auto make_crop = [](cv::Size size, int seed, cv::Scalar mark) {
            cv::Mat crop(size, CV_8UC3);
            cv::RNG rng(seed);
            rng.fill(crop, cv::RNG::UNIFORM, 0, 255);
            cv::GaussianBlur(crop, crop, cv::Size(0, 0), 2.0);
            cv::normalize(crop, crop, 0, 255, cv::NORM_MINMAX);
            cv::circle(crop, cv::Point(size.width / 3, size.height / 2), size.height / 4, mark, cv::FILLED);
            return crop;
        };
        const std::array<cv::Size, 3> sizes{{{150, 60}, {120, 80}, {180, 50}}};
        const std::array<cv::Point, 3> places{{{80, 70}, {300, 200}, {120, 340}}};
        std::array<QString, 3> ids;
        std::array<cv::Mat, 3> crops;
        for (int i = 0; i < 3; ++i) {
            crops[i] = make_crop(sizes[i], 100 + i, cv::Scalar(30 * i, 40, 220 - 50 * i));
            cv::Mat teach(480, 640, CV_8UC3, cv::Scalar(70, 70, 70));
            crops[i].copyTo(teach(cv::Rect(10, 10, sizes[i].width, sizes[i].height)));
            teaching::ReferenceDraft draft;
            draft.source = teach;
            draft.roi = cv::Rect(10, 10, sizes[i].width, sizes[i].height);
            draft.crop = crops[i];
            const auto created = store.createObject(QString("obj%1").arg(i), draft);
            QVERIFY2(created.ok, qPrintable(created.error));
            ids[i] = created.id;
            if (i < 2) {
                const auto state = store.addState(ids[i], QString("state-%1").arg(i));
                QVERIFY2(state.ok, qPrintable(state.error));
            }
        }

        cv::Mat frame(480, 640, CV_8UC3, cv::Scalar(70, 70, 70));
        cv::RNG rng(5);
        cv::Mat noise(frame.size(), CV_8UC3);
        rng.fill(noise, cv::RNG::UNIFORM, 0, 40);
        frame += noise;
        for (int i = 0; i < 3; ++i) {
            crops[i].copyTo(frame(cv::Rect(places[i], sizes[i])));
        }
        cv::Mat rgb;
        cv::cvtColor(frame, rgb, cv::COLOR_BGR2RGB);
        const QImage frame_image(rgb.data, rgb.cols, rgb.rows, static_cast<int>(rgb.step), QImage::Format_RGB888);
        const QImage owned_frame = frame_image.copy();

        const QString database_path = QDir(directory.path()).filePath("serial.sqlite3");
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("serial-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("Serial Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("serial-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);

        auto* camera = window.findChild<industrialvision::camera::CameraManager*>();
        QVERIFY(camera);
        QVERIFY(QMetaObject::invokeMethod(camera, "frameReady", Qt::DirectConnection,
                                          Q_ARG(QImage, owned_frame), Q_ARG(quint64, 1), Q_ARG(qint64, 1)));

        auto* tabs = window.findChild<QTabWidget*>("engineerTabs");
        QVERIFY(tabs);
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->tabText(i) == "Recipe Rules") {
                tabs->setCurrentIndex(i);
            }
        }
        const int recipe_rules_index = tabs->currentIndex();
        auto* canvas = window.findChild<industrialvision::ui::ImageSelectionCanvas*>("recipeRulesCanvas");
        auto* name = window.findChild<QLineEdit*>("presenceVisualName");
        auto* object = window.findChild<QComboBox*>("presenceVisualObject");
        auto* save = window.findChild<QPushButton*>("presenceSaveRuleButton");
        auto* add = window.findChild<QPushButton*>("presenceAddInspectionButton");
        auto* table = window.findChild<QTableWidget*>("presenceRulesTable");
        auto* states = window.findChild<QTableWidget*>("presenceStateConditionsTable");
        QVERIFY(canvas && name && object && save && add && table && states);
        QCOMPARE(object->count(), 3);

        // Approximate ROIs, deliberately not the reference size; the expected centre is the object centre.
        for (int i = 0; i < 3; ++i) {
            QTest::mouseClick(add, Qt::LeftButton);
            canvas->setImage(owned_frame);
            canvas->setTeachMode(true);
            const QPoint centre(places[i].x + sizes[i].width / 2, places[i].y + sizes[i].height / 2);
            QCOMPARE(table->currentRow(), -1);
            const QRect roi(centre.x() - sizes[i].width / 2 - 25,
                            centre.y() - sizes[i].height / 2 - 18,
                            sizes[i].width + 50, sizes[i].height + 36);
            canvas->setSelectionRect(roi);
            name->setText(QString("inspection-%1").arg(i));
            const int combo_index = object->findData(ids[i]);
            QVERIFY2(combo_index >= 0, "taught object missing from the library selector");
            object->setCurrentIndex(combo_index);
            QCOMPARE(table->currentRow(), -1);
            QCOMPARE(canvas->selection(), roi);
            QCOMPARE(states->rowCount(), i < 2 ? 1 : 0);
            if (i < 2) {
                QCOMPARE(states->item(0, 0)->text(), QString("state-%1").arg(i));
                auto* condition = qobject_cast<QComboBox*>(states->cellWidget(0, 1));
                QVERIFY(condition);
                condition->setCurrentIndex(condition->findData("ACCEPT"));
            }
            QTest::mouseClick(save, Qt::LeftButton);
            QCOMPARE(table->rowCount(), i + 1);
            QCOMPARE(table->currentRow(), i);
            QCOMPARE(table->item(i, 0)->text(), QString("inspection-%1").arg(i));
            QCOMPARE(table->item(i, 1)->text(), QString("obj%1").arg(i));
            if (i < 2) {
                auto* condition = qobject_cast<QComboBox*>(states->cellWidget(0, 1));
                QVERIFY(condition);
                QCOMPARE(condition->currentData().toString(), QString("ACCEPT"));
                // The geometry and evidence checks below exercise presence-only decisions.
                condition->setCurrentIndex(condition->findData("IGNORE"));
                QTest::mouseClick(save, Qt::LeftButton);
                QCOMPARE(table->currentRow(), i);
                QCOMPARE(table->rowCount(), i + 1);
            }
        }

        auto* segmentation = window.findChild<QPushButton*>("presenceSegmentationButton");
        QVERIFY(segmentation && segmentation->isVisible());
        for (int row : {1, 0}) {
            table->selectRow(row);
            QTimer::singleShot(0, [&window, &sizes, row] {
                auto* dialog = window.findChild<QDialog*>("presenceSegmentationDialog");
                QVERIFY(dialog);
                auto* mask_canvas = dialog->findChild<industrialvision::ui::ImageSelectionCanvas*>(
                    "segmentationReferenceCanvas");
                QVERIFY(mask_canvas);
                const auto transform = mask_canvas->viewTransform();
                const int right = sizes[row].width - 8;
                const int bottom = sizes[row].height - 8;
                for (const QPoint& point : {QPoint(8, 8), QPoint(right, 8),
                                            QPoint(right, bottom), QPoint(8, bottom)}) {
                    QTest::mouseClick(mask_canvas, Qt::LeftButton, Qt::NoModifier,
                                      transform.toWidgetPoint(point).toPoint());
                }
                if (row == 0) {
                    auto* peer = dialog->findChild<QComboBox*>("segmentationComparisonRule");
                    const int index = peer->findText("inspection-1");
                    QVERIFY(index > 0);
                    peer->setCurrentIndex(index);
                    dialog->findChild<QDoubleSpinBox*>("segmentationMinimumGap")->setValue(25.0);
                    auto* teach_maximum = dialog->findChild<QPushButton*>("useFrameAsMaximumButton");
                    QVERIFY(teach_maximum && teach_maximum->isEnabled());
                    teach_maximum->click();
                    QVERIFY(dialog->findChild<QCheckBox*>("segmentationMaximumEnabled")->isChecked());
                    QVERIFY(dialog->findChild<QDoubleSpinBox*>("segmentationMaximumGap")->value() > 25.0);
                }
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
            });
            segmentation->click();
            save->click();
            QCOMPARE(table->rowCount(), 3);
        }

        // Saved rules must show on the Administration overview as one inspection with its own checks/objects.
        QTest::mouseClick(window.findChild<QPushButton*>("navAdministration"), Qt::LeftButton);
        auto* overview = window.findChild<QTableWidget*>("inspectionsTable");
        QVERIFY(overview);
        QCOMPARE(overview->rowCount(), 1);
        QCOMPARE(overview->item(0, 0)->text(), QString("serial-recipe"));
        QCOMPARE(window.findChild<QListWidget*>("inspectionChecksList")->count(), 3);
        auto* overview_objects = window.findChild<QListWidget*>("inspectionObjectsList");
        QCOMPARE(overview_objects->count(), 3);
        QVERIFY(!overview_objects->item(0)->icon().isNull());
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        tabs->setCurrentIndex(recipe_rules_index);

        // Saved-rule selection restores geometry; the saved rule tests without drawing again.
        table->selectRow(1);
        QCOMPARE(canvas->selection().width(), sizes[1].width + 50);
        auto* test_selected = window.findChild<QPushButton*>("presenceTestRuleButton");
        canvas->clearSelection();
        QTest::mouseClick(test_selected, Qt::LeftButton);
        auto* test_result = window.findChild<QLabel*>("presenceVisualTestResult");
        QVERIFY2(test_result->text().contains("Result: PASS"), qPrintable(test_result->text()));
        QVERIFY(test_result->text().contains("Search area"));

        auto* complete_results = window.findChild<QTableWidget*>("completeRecipeResultsTable");
        QTest::mouseClick(window.findChild<QPushButton*>("testCompleteRecipeButton"), Qt::LeftButton);
        QCOMPARE(complete_results->rowCount(), 3);

        QTest::mouseClick(window.findChild<QPushButton*>("navProduction"), Qt::LeftButton);
        auto* summary = window.findChild<QLabel*>("productionRecipeSummary");
        QVERIFY2(summary->text().contains("3 object inspection(s) enabled"), qPrintable(summary->text()));

        window.findChild<QLineEdit*>("barcodeInput")->setText("SN-0042");
        QTest::mouseClick(window.findChild<QPushButton*>("runProductionInspectionButton"), Qt::LeftButton);
        const QString result_text = window.findChild<QLabel*>("productionResult")->text();
        QVERIFY2(result_text.startsWith("TEST PASS"), qPrintable(result_text));
        QVERIFY(result_text.contains("3 enabled / 3 evaluated — 3 PASS"));

        auto* production_table = window.findChild<QTableWidget*>("productionRulesTable");
        QCOMPARE(production_table->rowCount(), 3);
        for (int row = 0; row < 3; ++row) {
            QCOMPARE(production_table->item(row, 6)->text(), QString("PASS"));
        }

        const QString marker = "Image saved: ";
        const QString annotated_path = result_text.mid(result_text.indexOf(marker) + marker.size()).trimmed();
        QVERIFY(QFileInfo(annotated_path).isFile());
        QCOMPARE(QFileInfo(annotated_path).absolutePath(), directory.filePath("inspection-images/PASS"));
        const QString stem = annotated_path.left(annotated_path.size() - 4);
        QVERIFY(QFileInfo(stem + "_original.png").isFile());
        QFile json_file(stem + ".json");
        QVERIFY(json_file.open(QIODevice::ReadOnly));
        const QJsonObject evidence = QJsonDocument::fromJson(json_file.readAll()).object();
        QCOMPARE(evidence.value("serial").toString(), QString("SN-0042"));
        QCOMPARE(evidence.value("overall").toString(), QString("PASS"));
        QCOMPARE(evidence.value("recipe_id").toString(), QString("serial-recipe"));
        QCOMPARE(evidence.value("rules").toArray().size(), 3);
        QCOMPARE(evidence.value("rules").toArray().at(2).toObject().value("object_id").toString(), ids[2]);
        QVERIFY(!evidence.value("rules").toArray().at(0).toObject().value("reference_id").toString().isEmpty());

        const auto rule_evidence = evidence.value("rules").toArray();
        QVERIFY(rule_evidence.at(0).toObject().value("separation_px").toDouble() >= 25.0);
        QCOMPARE(rule_evidence.at(0).toObject().value("silhouette").toArray().size(), 4);
        QVERIFY(!rule_evidence.at(2).toObject().contains("silhouette"));

        // The overlay shows configured inspections, not legacy contour boxes: the background stays untouched.
        const QImage annotated(annotated_path);
        QVERIFY(!annotated.isNull());

        QTest::mouseClick(window.findChild<QPushButton*>("navHistory"), Qt::LeftButton);
        auto* history = window.findChild<QTableWidget*>("inspectionHistoryTable");
        QCOMPARE(history->rowCount(), 1);
        QCOMPARE(history->item(0, 1)->text(), QString("SN-0042"));
        QCOMPARE(history->item(0, 4)->text(), QString("TEST_PASS"));
        QVERIFY(history->item(0, 6)->text().contains("evidence_json="));
        history->setCurrentCell(0, 0);
        QVERIFY(window.findChild<QPushButton*>("openSelectedEvidenceFolderButton")->isEnabled());

        // Second scan with one object removed: that inspection is HOLD, the other two keep their own results.
        QTest::mouseClick(window.findChild<QPushButton*>("navProduction"), Qt::LeftButton);
        cv::Mat broken = frame.clone();
        broken(cv::Rect(places[2], sizes[2])).setTo(cv::Scalar(90, 90, 90));
        cv::Mat broken_rgb;
        cv::cvtColor(broken, broken_rgb, cv::COLOR_BGR2RGB);
        const QImage broken_image = QImage(broken_rgb.data, broken_rgb.cols, broken_rgb.rows,
                                           static_cast<int>(broken_rgb.step), QImage::Format_RGB888).copy();
        QVERIFY(QMetaObject::invokeMethod(camera, "frameReady", Qt::DirectConnection,
                                          Q_ARG(QImage, broken_image), Q_ARG(quint64, 2), Q_ARG(qint64, 2)));
        window.findChild<QPushButton*>("resumeLiveButton")->click();
        window.findChild<QLineEdit*>("barcodeInput")->setText("SN-0043");
        QTest::mouseClick(window.findChild<QPushButton*>("runProductionInspectionButton"), Qt::LeftButton);
        const QString held = window.findChild<QLabel*>("productionResult")->text();
        QVERIFY2(held.startsWith("UNKNOWN/HOLD"), qPrintable(held));
        const QString held_path = held.mid(held.indexOf(marker) + marker.size()).trimmed();
        QVERIFY(QFileInfo(held_path).isFile());
        QCOMPARE(QFileInfo(held_path).absolutePath(), directory.filePath("inspection-images/REJECT"));
        QCOMPARE(production_table->item(0, 6)->text(), QString("PASS"));
        QCOMPARE(production_table->item(1, 6)->text(), QString("PASS"));
        QCOMPARE(production_table->item(2, 6)->text(), QString("HOLD"));
        QVERIFY(held.contains("2 PASS"));

        // One tray frame contains a passing first slot and a held second slot.
        QImage tray(owned_frame.width() * 2, owned_frame.height(), QImage::Format_RGB888);
        {
            QPainter painter(&tray);
            painter.drawImage(0, 0, owned_frame);
            painter.drawImage(owned_frame.width(), 0, broken_image);
        }
        QVERIFY(QMetaObject::invokeMethod(camera, "frameReady", Qt::DirectConnection,
                                          Q_ARG(QImage, tray), Q_ARG(quint64, 3), Q_ARG(qint64, 3)));
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("trayLayoutDialog");
            QVERIFY(dialog);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            QTimer::singleShot(0, [&window] {
                auto* scan = window.findChild<QDialog*>("trayScanDialog");
                QVERIFY(scan);
                auto* first = scan->findChild<QLineEdit*>("traySerial1");
                auto* second = scan->findChild<QLineEdit*>("traySerial2");
                auto* capture = scan->findChild<QPushButton*>("captureTrayButton");
                QVERIFY(first && second && capture);
                first->setFocus();
                first->setText("TRAY-1");
                QTest::keyClick(first, Qt::Key_Return);
                QCOMPARE(scan->focusWidget(), second);
                second->setText("TRAY-1");
                capture->click();
                QVERIFY(scan->isVisible());
                second->setText("TRAY-2");
                capture->click();
                if (scan->isVisible()) {
                    scan->reject();
                    QFAIL("Valid serials did not start the tray test");
                }
            });
        });
        window.findChild<QPushButton*>("runTrayInspectionButton")->click();
        const QString tray_result = window.findChild<QLabel*>("productionResult")->text();
        QVERIFY2(tray_result.contains("2 inspections recorded"), qPrintable(tray_result));
        QCOMPARE(history->rowCount(), 4);
        QString shared_original;
        QSet<QString> tray_serials;
        for (int row = 0; row < history->rowCount(); ++row) {
            const QString serial = history->item(row, 1)->text();
            if (!serial.startsWith("TRAY-")) {
                continue;
            }
            tray_serials.insert(serial);
            QCOMPARE(history->item(row, 4)->text(), serial == "TRAY-1" ? "TEST_PASS" : "UNKNOWN_HOLD");
            const QString path = history->item(row, 6)->text()
                                     .section("; original_image=", 1).section("; ", 0, 0);
            QCOMPARE(QImage(path).size(), tray.size());
            if (shared_original.isEmpty()) {
                shared_original = path;
            }
            QCOMPARE(path, shared_original);
        }
        QCOMPARE(tray_serials.size(), 2);

        QDir(library_root).removeRecursively();
    }

    void productionRequiresAScanBeforeTesting() {
        industrialvision::ui::MainWindow window(nullptr, false);
        auto* run_button = window.findChild<QPushButton*>("runProductionInspectionButton");
        auto* barcode_input = window.findChild<QLineEdit*>("barcodeInput");
        QVERIFY(run_button);
        QVERIFY(barcode_input);
        auto* production_recipe = window.findChild<QComboBox*>("productionRecipeSelector");
        QVERIFY(production_recipe);
        QVERIFY(!production_recipe->isVisible());
        QVERIFY(!production_recipe->isEnabled());
        auto* preview = window.findChild<QLabel*>("cameraPreview");
        QVERIFY(preview);
        QVERIFY(preview->minimumHeight() >= 360);
        QVERIFY(window.findChild<QPushButton*>("productionRetestButton"));
        QVERIFY(window.findChild<QScrollArea*>("productionResultsScroll"));
        auto* details_toggle = window.findChild<QCheckBox*>("productionDetailsToggle");
        auto* info_panel = window.findChild<QWidget*>("productionInfoPanel");
        QVERIFY(details_toggle);
        QVERIFY(info_panel);
        QVERIFY(info_panel->isHidden());
        QTest::mouseClick(details_toggle, Qt::LeftButton);
        QVERIFY(!info_panel->isHidden());
        QTest::mouseClick(details_toggle, Qt::LeftButton);
        QVERIFY(info_panel->isHidden());
        QTest::mouseClick(run_button, Qt::LeftButton);
        QVERIFY(window.findChild<QLabel*>("productionResult")->text().startsWith("SCAN REQUIRED"));
    }

    void visionFocusSurvivesBriefMissesAndZoomClicksMapToImage() {
        industrialvision::ui::MainWindow window(nullptr, false);
        window.setVisionLabVisible(true);
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);
        auto* camera = window.findChild<industrialvision::camera::CameraManager*>();
        auto* objects = window.findChild<QTableWidget*>("detectedObjectsTable");
        auto* preview = window.findChild<QLabel*>("visionPreview");
        auto* run_button = window.findChild<QPushButton*>("runVisionButton");
        QVERIFY(camera);
        QVERIFY(objects);
        QVERIFY(preview);
        QVERIFY(run_button);
        QVERIFY(window.findChild<QCheckBox*>("holdSelectedObjectCheckBox")->isChecked());

        const auto make_frame = [](int x) {
            QImage frame(160, 120, QImage::Format_RGB32);
            frame.fill(Qt::black);
            QPainter painter(&frame);
            painter.fillRect(QRect(x, 25, 30, 30), Qt::red);
            return frame;
        };
        auto send_frame = [camera, run_button](const QImage& frame, quint64 sequence) {
            QVERIFY(QMetaObject::invokeMethod(
                camera, "frameReady", Qt::DirectConnection,
                Q_ARG(QImage, frame), Q_ARG(quint64, sequence),
                Q_ARG(qint64, static_cast<qint64>(sequence))));
            QTest::mouseClick(run_button, Qt::LeftButton);
        };

        send_frame(make_frame(25), 1);
        QCOMPARE(objects->rowCount(), 1);
        objects->selectRow(0);
        const int first_x = objects->item(0, 1)->text().toInt();
        QTest::mouseClick(window.findChild<QPushButton*>("zoomSelectedObjectButton"), Qt::LeftButton);

        send_frame(make_frame(45), 2);
        QCOMPARE(objects->rowCount(), 1);
        QVERIFY(objects->selectionModel()->hasSelection());
        const int smoothed_x = objects->item(0, 1)->text().toInt();
        QVERIFY(smoothed_x > first_x);
        QVERIFY(smoothed_x < first_x + 20);

        QImage empty_frame(160, 120, QImage::Format_RGB32);
        empty_frame.fill(Qt::black);
        send_frame(empty_frame, 3);
        QCOMPARE(objects->rowCount(), 0);
        send_frame(make_frame(45), 4);
        QCOMPARE(objects->rowCount(), 1);
        QVERIFY(objects->selectionModel()->hasSelection());

        objects->clearSelection();
        QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier,
                          QPoint(preview->width() / 2, preview->height() / 2));
        QVERIFY(objects->selectionModel()->hasSelection());
    }

    void liveFramesCanBePinnedAndBackgroundSampled() {
        industrialvision::ui::MainWindow window(nullptr, false);
        window.setVisionLabVisible(true);
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);
        auto* camera = window.findChild<industrialvision::camera::CameraManager*>();
        auto* preview = window.findChild<QLabel*>("visionPreview");
        auto* objects = window.findChild<QTableWidget*>("detectedObjectsTable");
        auto* algorithm = window.findChild<QComboBox*>("visionAlgorithm");
        QVERIFY(camera);
        QVERIFY(preview);
        QVERIFY(objects);
        QVERIFY(algorithm);
        QVERIFY(window.findChild<QComboBox*>("visionBoxColor"));
        QVERIFY(window.findChild<QSpinBox*>("visionBoxFillOpacity"));
        auto* hue_dial = window.findChild<QDial*>("visionDial_Hue_min");
        auto* hue_minimum = window.findChild<QSpinBox*>("visionHueMin");
        QVERIFY(hue_dial);
        QVERIFY(hue_minimum);
        QCOMPARE(hue_dial->minimum(), 0);
        QCOMPARE(hue_dial->maximum(), 179);
        hue_dial->setValue(37);
        QCOMPARE(hue_minimum->value(), 37);

        QImage first_frame(120, 100, QImage::Format_RGB32);
        first_frame.fill(QColor(100, 100, 100));
        {
            QPainter painter(&first_frame);
            painter.fillRect(QRect(15, 25, 30, 30), Qt::red);
        }
        QVERIFY(QMetaObject::invokeMethod(
            camera, "frameReady", Qt::DirectConnection,
            Q_ARG(QImage, first_frame), Q_ARG(quint64, 1), Q_ARG(qint64, 1)));
        QTest::mouseClick(window.findChild<QPushButton*>("captureVisionFrameButton"), Qt::LeftButton);
        QCOMPARE(objects->rowCount(), 1);

        QImage next_frame(120, 100, QImage::Format_RGB32);
        next_frame.fill(QColor(100, 100, 100));
        QVERIFY(QMetaObject::invokeMethod(
            camera, "frameReady", Qt::DirectConnection,
            Q_ARG(QImage, next_frame), Q_ARG(quint64, 2), Q_ARG(qint64, 2)));
        QTest::mouseClick(window.findChild<QPushButton*>("runVisionButton"), Qt::LeftButton);
        QCOMPARE(objects->rowCount(), 1);

        QTest::mouseClick(window.findChild<QPushButton*>("sampleBackgroundButton"), Qt::LeftButton);
        QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier,
                          QPoint(preview->width() / 2, preview->height() / 2));
        QCOMPARE(algorithm->currentData().toString(),
                 QString("background_color_segmentation"));
        QCOMPARE(objects->rowCount(), 1);
        QVERIFY(window.findChild<QLabel*>("visionLiveSettings")->text().contains("background sample ready"));
    }

    void smartSuggestionUsesTargetAndBackgroundSamplesWithoutSaving() {
        industrialvision::ui::MainWindow window(nullptr, false);
        window.setVisionLabVisible(true);
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);
        auto* camera = window.findChild<industrialvision::camera::CameraManager*>();
        auto* preview = window.findChild<QLabel*>("visionPreview");
        auto* algorithm = window.findChild<QComboBox*>("visionAlgorithm");
        auto* minimum_area = window.findChild<QDoubleSpinBox*>("visionContourArea");
        auto* background_tolerance = window.findChild<QSpinBox*>("visionBackgroundTolerance");
        QVERIFY(camera);
        QVERIFY(preview);
        QVERIFY(algorithm);
        QVERIFY(minimum_area);
        QVERIFY(background_tolerance);

        QImage frame(120, 100, QImage::Format_RGB32);
        frame.fill(QColor(100, 100, 100));
        {
            QPainter painter(&frame);
            painter.fillRect(QRect(40, 30, 40, 40), Qt::red);
        }
        QVERIFY(QMetaObject::invokeMethod(
            camera, "frameReady", Qt::DirectConnection,
            Q_ARG(QImage, frame), Q_ARG(quint64, 1), Q_ARG(qint64, 1)));

        auto* suggest = window.findChild<QPushButton*>("suggestVisionSettingsButton");
        auto* assist_status = window.findChild<QLabel*>("visionAssistStatus");
        QVERIFY(suggest);
        QVERIFY(assist_status);
        QTest::mouseClick(suggest, Qt::LeftButton);
        QVERIFY(assist_status->text().contains("Step 1 of 2"));
        auto click_image_point = [preview](int x, int y) {
            const QRect content = preview->contentsRect();
            const double scale = std::min(static_cast<double>(content.width()) / 120.0,
                                          static_cast<double>(content.height()) / 100.0);
            const QSize display_size(static_cast<int>(std::lround(120.0 * scale)),
                                     static_cast<int>(std::lround(100.0 * scale)));
            const QPoint top_left(content.x() + (content.width() - display_size.width()) / 2,
                                  content.y() + (content.height() - display_size.height()) / 2);
            const QPoint widget_point(
                top_left.x() + static_cast<int>(std::lround(x * scale)),
                top_left.y() + static_cast<int>(std::lround(y * scale)));
            QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier, widget_point);
        };
        click_image_point(60, 50);
        QVERIFY(assist_status->text().contains("Step 2 of 2"));
        click_image_point(105, 50);

        const QString selected_algorithm = algorithm->currentData().toString();
        QVERIFY(selected_algorithm == "background_color_segmentation" ||
                selected_algorithm == "hsv_color_segmentation" ||
                selected_algorithm == "binary_threshold");
        QVERIFY(minimum_area->value() >= 10.0);
        QVERIFY(window.findChild<QLabel*>("visionResult")->text().contains("Suggested"));
        QVERIFY(assist_status->text().contains("save them to the recipe"));
        QVERIFY(suggest->text().contains("Suggest Settings"));
        background_tolerance->setValue(48);
        QCOMPARE(background_tolerance->value(), 48);
        QVERIFY(window.findChild<QLabel*>("visionLiveSettings")->text().contains("Lab tolerance 48"));
    }

    void productionPreviewShowsConfiguredRoiAndDiagnosticsRefresh() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("diagnostics.sqlite3");
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("roi-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("ROI Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("roi-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.setVisionLabVisible(true);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);
        auto* enabled = window.findChild<QCheckBox*>("visionRoiEnabled");
        QVERIFY(enabled);
        enabled->setChecked(true);
        window.findChild<QSpinBox*>("visionRoiX")->setValue(20);
        window.findChild<QSpinBox*>("visionRoiY")->setValue(20);
        window.findChild<QSpinBox*>("visionRoiWidth")->setValue(40);
        window.findChild<QSpinBox*>("visionRoiHeight")->setValue(40);
        QTest::mouseClick(window.findChild<QPushButton*>("saveVisionSettingsButton"), Qt::LeftButton);

        auto* recipe_selector = window.findChild<QComboBox*>("productionRecipeSelector");
        QVERIFY(recipe_selector);
        recipe_selector->setCurrentIndex(recipe_selector->count() - 1);
        auto* camera = window.findChild<industrialvision::camera::CameraManager*>();
        QImage frame(120, 100, QImage::Format_RGB32);
        frame.fill(Qt::black);
        QVERIFY(QMetaObject::invokeMethod(
            camera, "frameReady", Qt::DirectConnection,
            Q_ARG(QImage, frame), Q_ARG(quint64, 42), Q_ARG(qint64, 42000000)));
        auto* preview = window.findChild<QLabel*>("cameraPreview");
        QVERIFY(preview);
        const QImage rendered = preview->grab().toImage();
        const QSize pixmap_size = preview->pixmap(Qt::ReturnByValue).size();
        const double scale = static_cast<double>(pixmap_size.width()) / frame.width();
        const int pixmap_left = (preview->contentsRect().width() - pixmap_size.width()) / 2;
        const int pixmap_top = (preview->contentsRect().height() - pixmap_size.height()) / 2;
        const QColor roi_pixel = rendered.pixelColor(
            pixmap_left + static_cast<int>(40 * scale),
            pixmap_top + static_cast<int>(40 * scale));
        const QColor outside_pixel = rendered.pixelColor(
            pixmap_left + static_cast<int>(90 * scale),
            pixmap_top + static_cast<int>(40 * scale));
        QVERIFY(roi_pixel != outside_pixel);

        QTest::mouseClick(window.findChild<QPushButton*>("navDiagnostics"), Qt::LeftButton);
        QVERIFY(window.findChild<QLabel*>("diagnosticsCameraStatus")->text().contains("NOT RUNNING"));
        QVERIFY(window.findChild<QLabel*>("diagnosticsFrameStatus")->text().contains("sequence 42"));
        QVERIFY(window.findChild<QLabel*>("diagnosticsStorageStatus")->text().contains("OPEN"));
        QTest::mouseClick(window.findChild<QPushButton*>("refreshDiagnosticsButton"), Qt::LeftButton);
        QVERIFY(window.findChild<QLabel*>("diagnosticsRuntimeStatus")->text().contains("OpenCV"));
    }

    void createsVersionedRecipeInLibrary() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("recipes.sqlite3");
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        auto* create_button = window.findChild<QPushButton*>("createRecipeButton");
        auto* table = window.findChild<QTableWidget*>("recipesTable");
        QVERIFY(create_button);
        QVERIFY(table);

        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("test-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("Test Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("test-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(create_button, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 0)->text(), QString("test-recipe"));
        QCOMPARE(table->item(0, 3)->text(), QString("1.0.0"));
    }

    void recipeLibraryLoadsPersistedVersions() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("recipes.sqlite3");
        {
            industrialvision::ui::MainWindow window(nullptr, false, database_path);
            QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
            QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
            auto* create_button = window.findChild<QPushButton*>("createRecipeButton");
            QVERIFY(create_button);

            QTimer::singleShot(0, [&window] {
                auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
                QVERIFY(dialog);
                dialog->findChild<QLineEdit*>("recipeProductId")->setText("persisted-product");
                dialog->findChild<QLineEdit*>("recipeProductName")->setText("Persisted Product");
                dialog->findChild<QLineEdit*>("recipeId")->setText("persisted-recipe");
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            });
            QTest::mouseClick(create_button, Qt::LeftButton);
            QCOMPARE(window.findChild<QTableWidget*>("recipesTable")->rowCount(), 1);
        }

        industrialvision::ui::MainWindow restarted_window(nullptr, false, database_path);
        auto* table = restarted_window.findChild<QTableWidget*>("recipesTable");
        QVERIFY(table);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 0)->text(), QString("persisted-recipe"));
        QCOMPARE(table->item(0, 3)->text(), QString("1.0.0"));
    }

    void deletingRecipeHidesVersionsButRetainsHistory() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("recipes.sqlite3");
        {
            industrialvision::ui::MainWindow window(nullptr, false, database_path);
            QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
            QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
            QTimer::singleShot(0, [&window] {
                auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
                QVERIFY(dialog);
                dialog->findChild<QLineEdit*>("recipeProductId")->setText("archive-product");
                dialog->findChild<QLineEdit*>("recipeProductName")->setText("Archive Product");
                dialog->findChild<QLineEdit*>("recipeId")->setText("archive-recipe");
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            });
            QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);
            auto* table = window.findChild<QTableWidget*>("recipesTable");
            QCOMPARE(table->rowCount(), 1);
            table->selectRow(0);
            QTimer::singleShot(0, [&window] {
                auto* confirmation = window.findChild<QMessageBox*>("archiveRecipeConfirmation");
                QVERIFY(confirmation);
                confirmation->button(QMessageBox::Yes)->click();
            });
            QTest::mouseClick(window.findChild<QPushButton*>("archiveRecipeButton"), Qt::LeftButton);
            QCOMPARE(table->rowCount(), 0);
            QCOMPARE(window.findChild<QComboBox*>("productionRecipeSelector")->count(), 0);
        }

        industrialvision::database::DatabaseManager database(database_path.toStdString());
        QVERIFY(database.open());
        QVERIFY(database.initializeSchema());
        industrialvision::database::RecipeRepository repository(database);
        std::vector<industrialvision::database::RecipeRecord> versions;
        QVERIFY(repository.listVersions(versions, true));
        QCOMPARE(versions.size(), std::size_t(0));
    }

    void deletingCheckedRecipesKeepsOtherRecipes() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("recipes.sqlite3");
        const auto create = [](industrialvision::ui::MainWindow& window, const QString& id) {
            QTimer::singleShot(0, [&window, id] {
                auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
                QVERIFY(dialog);
                dialog->findChild<QLineEdit*>("recipeProductId")->setText("product-" + id);
                dialog->findChild<QLineEdit*>("recipeProductName")->setText("Product " + id);
                dialog->findChild<QLineEdit*>("recipeId")->setText(id);
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            });
            QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);
        };
        const auto confirmDelete = [](industrialvision::ui::MainWindow& window) {
            QTimer::singleShot(0, [&window] {
                auto* confirmation = window.findChild<QMessageBox*>("archiveRecipeConfirmation");
                QVERIFY(confirmation);
                confirmation->button(QMessageBox::Yes)->click();
            });
            QTest::mouseClick(window.findChild<QPushButton*>("archiveRecipeButton"), Qt::LeftButton);
        };

        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        create(window, "recipe-a");
        create(window, "recipe-b");
        create(window, "recipe-c");
        auto* table = window.findChild<QTableWidget*>("recipesTable");
        QCOMPARE(table->rowCount(), 3);

        table->item(1, 0)->setCheckState(Qt::Checked);
        confirmDelete(window);
        QCOMPARE(table->rowCount(), 2);
        QCOMPARE(table->item(0, 0)->text(), QString("recipe-a"));
        QCOMPARE(table->item(1, 0)->text(), QString("recipe-c"));

        table->item(0, 0)->setCheckState(Qt::Checked);
        table->item(1, 0)->setCheckState(Qt::Checked);
        confirmDelete(window);
        QCOMPARE(table->rowCount(), 0);
    }

    void secondPartNumberMappingKeepsExistingMappingAndDuplicateRecipeIdIsRejected() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("mappings.sqlite3");
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.show();

        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        const auto createRecipe = [&window] {
            QTimer::singleShot(0, [&window] {
                auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
                QVERIFY(dialog);
                dialog->findChild<QLineEdit*>("recipeProductId")->setText("map-product");
                dialog->findChild<QLineEdit*>("recipeProductName")->setText("Map Product");
                dialog->findChild<QLineEdit*>("recipeId")->setText("map-recipe");
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            });
            QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);
        };
        createRecipe();
        auto* recipes_table = window.findChild<QTableWidget*>("recipesTable");
        QCOMPARE(recipes_table->rowCount(), 1);

        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("other-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("Other Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("map-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            QTimer::singleShot(0, [] {
                auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(warning);
                warning->button(QMessageBox::Ok)->click();
            });
        });
        QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);
        QCOMPARE(recipes_table->rowCount(), 1);

        QTest::mouseClick(window.findChild<QPushButton*>("navAdministration"), Qt::LeftButton);
        auto* linkage_table = window.findChild<QTableWidget*>("scanLinkageTable");
        auto* add_button = window.findChild<QPushButton*>("addScanLinkageButton");
        QVERIFY(linkage_table);
        QVERIFY(add_button);
        for (const QString part : {QStringLiteral("AAA1"), QStringLiteral("BBB2")}) {
            QTimer::singleShot(0, [part] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                dialog->findChildren<QLineEdit*>().first()->setText(part);
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            });
            QTest::mouseClick(add_button, Qt::LeftButton);
        }
        QCOMPARE(linkage_table->rowCount(), 2);
        QCOMPARE(linkage_table->item(0, 1)->text(), QString("AAA1"));
        QCOMPARE(linkage_table->item(1, 1)->text(), QString("BBB2"));
    }

    void clonedInspectionGetsItsOwnPartNumberAndProductionSelectsIt() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("clone.sqlite3");
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.show();

        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("source-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("Source Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("source-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);

        QTest::mouseClick(window.findChild<QPushButton*>("navAdministration"), Qt::LeftButton);
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChildren<QLineEdit*>().first()->setText("SRC1");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("addScanLinkageButton"), Qt::LeftButton);

        auto* inspections = window.findChild<QTableWidget*>("inspectionsTable");
        auto* linkage_table = window.findChild<QTableWidget*>("scanLinkageTable");
        QVERIFY(inspections);
        QCOMPARE(inspections->rowCount(), 1);
        QCOMPARE(inspections->item(0, 0)->text(), QString("source-recipe"));
        QVERIFY(inspections->item(0, 3)->text().contains("SRC1"));

        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->findChild<QLineEdit*>("cloneRecipeId")->text(), QString("source-recipe-copy"));
            dialog->findChild<QLineEdit*>("cloneProductId")->setText("clone-product");
            dialog->findChild<QLineEdit*>("cloneProductName")->setText("Clone Product");
            dialog->findChild<QLineEdit*>("clonePartPattern")->setText("CLN2");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("cloneInspectionButton"), Qt::LeftButton);

        QCOMPARE(inspections->rowCount(), 2);
        QCOMPARE(linkage_table->rowCount(), 2);
        QCOMPARE(inspections->item(0, 3)->text(), QString("SRC1 (0)"));
        QCOMPARE(inspections->item(1, 0)->text(), QString("source-recipe-copy"));
        QCOMPARE(inspections->item(1, 3)->text(), QString("CLN2 (0)"));
        QCOMPARE(inspections->item(1, 4)->text(), inspections->item(0, 4)->text());

        window.findChild<QCheckBox*>("scanLinkageEnabled")->setChecked(true);
        QTest::mouseClick(window.findChild<QPushButton*>("navProduction"), Qt::LeftButton);
        auto* barcode_input = window.findChild<QLineEdit*>("barcodeInput");
        auto* summary = window.findChild<QLabel*>("productionRecipeSummary");
        QVERIFY(summary->text().contains("scan a part number"));
        barcode_input->setText("CLN2");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(window.findChild<QLabel*>("productionResult")->text().contains("source-recipe-copy"));
        QVERIFY(summary->text().contains("source-recipe-copy"));
        QVERIFY(!summary->text().contains("source-recipe v"));

        QTest::mouseClick(window.findChild<QPushButton*>("navAdministration"), Qt::LeftButton);
        linkage_table->selectRow(1);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("editScanLinkageDialog");
            QVERIFY(dialog);
            auto* recipe = dialog->findChild<QComboBox*>("mappingDestinationRecipe");
            recipe->setCurrentIndex(recipe->findText("source-recipe ", Qt::MatchStartsWith));
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        window.findChild<QPushButton*>("editScanLinkageButton")->click();
        QCOMPARE(linkage_table->rowCount(), 2);
        QVERIFY(linkage_table->item(1, 0)->text().startsWith("source-recipe "));

        for (int row = 0; row < inspections->rowCount(); ++row) {
            if (inspections->item(row, 0)->text() == "source-recipe") {
                inspections->selectRow(row);
                break;
            }
        }
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("changeInspectionRecipeDialog");
            QVERIFY(dialog);
            QCOMPARE(dialog->findChild<QComboBox*>("inspectionDestinationRecipe")->count(), 1);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        window.findChild<QPushButton*>("changeInspectionRecipeButton")->click();
        QCOMPARE(inspections->rowCount(), 1);
        QCOMPARE(inspections->item(0, 0)->text(), QString("source-recipe-copy"));
        QCOMPARE(linkage_table->rowCount(), 2);
        QVERIFY(linkage_table->item(0, 0)->text().startsWith("source-recipe-copy "));

        QTest::mouseClick(window.findChild<QPushButton*>("navProduction"), Qt::LeftButton);
        barcode_input->setText("SRC1");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(window.findChild<QLabel*>("productionResult")->text().contains("source-recipe-copy"));
        QTest::mouseClick(window.findChild<QPushButton*>("navAdministration"), Qt::LeftButton);
        QTimer::singleShot(0, [&window] {
            auto* confirmation = window.findChild<QMessageBox*>("removeInspectionConfirmation");
            QVERIFY(confirmation);
            confirmation->button(QMessageBox::Yes)->click();
        });
        window.findChild<QPushButton*>("removeInspectionButton")->click();
        QCOMPARE(inspections->rowCount(), 0);
        QCOMPARE(linkage_table->rowCount(), 0);
        window.findChild<QCheckBox*>("scanLinkageEnabled")->setChecked(false);
        QCOMPARE(summary->text(), QString("No active inspection recipe"));

        industrialvision::ui::MainWindow reloaded(nullptr, false, database_path);
        QCOMPARE(reloaded.findChild<QTableWidget*>("inspectionsTable")->rowCount(), 0);
        industrialvision::database::DatabaseManager database(database_path.toStdString());
        QVERIFY(database.open());
        industrialvision::database::RecipeRepository repository(database);
        QVERIFY(repository.findByRecipeId("source-recipe").has_value());
        QVERIFY(repository.findByRecipeId("source-recipe-copy").has_value());
    }

    void scannedEngineeringTestIsSavedAndShownInHistory() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("recipes.sqlite3");
        const QString image_path = QDir(directory.path()).filePath("target.png");
        QImage target(120, 100, QImage::Format_RGB32);
        target.fill(Qt::black);
        {
            QPainter painter(&target);
            painter.fillRect(QRect(20, 20, 30, 30), Qt::red);
        }
        QVERIFY(target.save(image_path));

        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.setVisionLabVisible(true);
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("scan-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("Scan Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("scan-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);

        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);
        QTimer::singleShot(0, [&window, image_path] {
            auto* dialog = window.findChild<QFileDialog*>("visionImageFileDialog");
            QVERIFY(dialog);
            dialog->selectFile(image_path);
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
        });
        QTest::mouseClick(window.findChild<QPushButton*>("loadVisionImageButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("runVisionButton"), Qt::LeftButton);
        auto* objects = window.findChild<QTableWidget*>("detectedObjectsTable");
        QCOMPARE(objects->rowCount(), 1);
        objects->selectRow(0);
        QTest::mouseClick(window.findChild<QPushButton*>("useObjectRoiButton"), Qt::LeftButton);
        QVERIFY(window.findChild<QCheckBox*>("visionRoiEnabled")->isChecked());
        QCOMPARE(objects->rowCount(), 1);
        QVERIFY2(window.findChild<QComboBox*>("productionRecipeSelector")->currentText().contains("v1.0.1"),
                 qPrintable(window.findChild<QComboBox*>("productionRecipeSelector")->currentText()));
        QVERIFY(window.findChild<QComboBox*>("productionRecipeSelector")->currentText().contains("v1.0.1"));

        QTest::mouseClick(window.findChild<QPushButton*>("navProduction"), Qt::LeftButton);
        auto* barcode = window.findChild<QLineEdit*>("barcodeInput");
        barcode->setText("SERIAL-001");
        QTest::mouseClick(window.findChild<QPushButton*>("runProductionInspectionButton"), Qt::LeftButton);
        QVERIFY2(window.findChild<QLabel*>("productionResult")->text().contains("TEST FAIL") ||
                 window.findChild<QLabel*>("productionResult")->text().contains("UNKNOWN/HOLD"),
                 qPrintable(window.findChild<QLabel*>("productionResult")->text()));
        const QString result_text = window.findChild<QLabel*>("productionResult")->text();
        const QString image_marker = "Image saved: ";
        const int image_path_start = result_text.indexOf(image_marker);
        QVERIFY(image_path_start >= 0);
        const QString inspection_image_path =
            result_text.mid(image_path_start + image_marker.size()).trimmed();
        QVERIFY(QFileInfo(inspection_image_path).isFile());
        const QImage saved_image(inspection_image_path);
        QVERIFY(!saved_image.isNull());
        const QColor roi_edge = saved_image.pixelColor(21, 35);
        QVERIFY(roi_edge.blue() > 200 && roi_edge.green() > 150 && roi_edge.red() < 50);
        const QColor roi_fill = saved_image.pixelColor(25, 35);
        QVERIFY(roi_fill.blue() > 0 && roi_fill.green() > 0 && roi_fill.red() < 255);

        QTest::mouseClick(window.findChild<QPushButton*>("navHistory"), Qt::LeftButton);
        auto* history = window.findChild<QTableWidget*>("inspectionHistoryTable");
        QVERIFY(history);
        QCOMPARE(history->rowCount(), 1);
        QCOMPARE(history->item(0, 1)->text(), QString("SERIAL-001"));
        QCOMPARE(history->item(0, 3)->text(), QString("1.0.1"));
        QVERIFY(history->item(0, 4)->text() == "TEST_FAIL" ||
                history->item(0, 4)->text() == "UNKNOWN_HOLD");
    }

    void namedObjectRegionAndRuleAreSavedTogether() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("named-recipes.sqlite3");
        const QString image_path = QDir(directory.path()).filePath("named-part.png");
        QImage target(120, 100, QImage::Format_RGB32);
        target.fill(Qt::black);
        {
            QPainter painter(&target);
            painter.fillRect(QRect(20, 20, 30, 30), Qt::red);
            painter.fillRect(QRect(70, 10, 40, 50), Qt::blue);
        }
        QVERIFY(target.save(image_path));

        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.setVisionLabVisible(true);
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("named-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("Named Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("named-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);

        QTimer::singleShot(0, [&window, image_path] {
            auto* dialog = window.findChild<QFileDialog*>("visionImageFileDialog");
            QVERIFY(dialog);
            dialog->selectFile(image_path);
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
        });
        QTest::mouseClick(window.findChild<QPushButton*>("loadVisionImageButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("runVisionButton"), Qt::LeftButton);
        auto* vision_result = window.findChild<QLabel*>("visionResult");
        auto* minimum_area = window.findChild<QDoubleSpinBox*>("visionContourArea");
        QVERIFY(minimum_area);
        minimum_area->setValue(100000.0);
        QTRY_VERIFY(vision_result->text().contains("0 raw contours"));
        minimum_area->setValue(50.0);
        QTRY_VERIFY(vision_result->text().contains("1 raw contours"));
        auto* detected = window.findChild<QTableWidget*>("detectedObjectsTable");
        QCOMPARE(detected->rowCount(), 1);
        auto* preview = window.findChild<QLabel*>("visionPreview");
        const QRect content = preview->contentsRect();
        const double image_scale = std::min(static_cast<double>(content.width()) / 120.0,
                                            static_cast<double>(content.height()) / 100.0);
        const QPoint object_center(
            content.x() + static_cast<int>((content.width() - 120.0 * image_scale) / 2.0 +
                                           35.0 * image_scale),
            content.y() + static_cast<int>((content.height() - 100.0 * image_scale) / 2.0 +
                                           35.0 * image_scale));
        QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier, object_center);
        QCOMPARE(detected->currentRow(), 0);
        window.findChild<QSpinBox*>("visionHueMax")->setValue(130);
        QTRY_COMPARE(detected->rowCount(), 2);
        QTRY_COMPARE(detected->currentRow(), 1);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("saveNamedObjectDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("namedObjectName")->setText("Part A");
            dialog->findChild<QDoubleSpinBox*>("objectMinArea")->setValue(100.0);
            dialog->findChild<QDoubleSpinBox*>("objectMaxArea")->setValue(2000.0);
            dialog->findChild<QSpinBox*>("objectMinConfidence")->setValue(30);
            dialog->findChild<QSpinBox*>("objectHueMin")->setValue(170);
            dialog->findChild<QSpinBox*>("objectHueMax")->setValue(10);
            dialog->findChild<QSpinBox*>("objectSaturationMin")->setValue(200);
            dialog->findChild<QSpinBox*>("objectValueMin")->setValue(200);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("saveNamedObjectButton"), Qt::LeftButton);
        QCOMPARE(window.findChild<QTableWidget*>("namedObjectProfilesTable")->rowCount(), 1);
        QTRY_VERIFY(vision_result->text().contains("1 named matches"));
        auto* profiles = window.findChild<QTableWidget*>("namedObjectProfilesTable");
        profiles->selectRow(0);
        QVERIFY(window.findChild<QPushButton*>("removeNamedObjectButton"));
        QVERIFY(window.findChild<QPushButton*>("removeNamedRegionButton"));
        QTest::mouseClick(window.findChild<QPushButton*>("runVisionButton"), Qt::LeftButton);
        QCOMPARE(profiles->currentRow(), 0);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("saveNamedObjectDialog");
            QVERIFY(dialog);
            dialog->findChild<QSpinBox*>("objectMinConfidence")->setValue(31);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("editNamedObjectButton"), Qt::LeftButton);
        QTRY_VERIFY(vision_result->text().contains("1 named matches"));

        window.findChild<QCheckBox*>("visionRoiEnabled")->setChecked(true);
        QVERIFY(window.findChild<QCheckBox*>("visionRoiVisible")->isChecked());
        window.findChild<QSpinBox*>("visionRoiX")->setValue(10);
        window.findChild<QSpinBox*>("visionRoiY")->setValue(10);
        window.findChild<QSpinBox*>("visionRoiWidth")->setValue(50);
        window.findChild<QSpinBox*>("visionRoiHeight")->setValue(50);
        window.findChild<QSpinBox*>("visionMaxObjects")->setValue(2);
        QTest::mouseClick(window.findChild<QPushButton*>("saveVisionSettingsButton"), Qt::LeftButton);
        auto* live_settings = window.findChild<QLabel*>("visionLiveSettings");
        QTRY_VERIFY(live_settings->text().contains("ROI ON • x=10 y=10 w=50 h=50"));
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QInputDialog*>("saveNamedRegionDialog");
            QVERIFY(dialog);
            dialog->setTextValue("Pocket");
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
        });
        QTest::mouseClick(window.findChild<QPushButton*>("saveNamedRegionButton"), Qt::LeftButton);
        auto* regions = window.findChild<QTableWidget*>("namedRegionsTable");
        QCOMPARE(regions->rowCount(), 1);
        regions->selectRow(0);
        QTest::mouseClick(window.findChild<QPushButton*>("runVisionButton"), Qt::LeftButton);
        QCOMPARE(regions->currentRow(), 0);

        auto* engineer_tabs = window.findChild<QTabWidget*>("engineerTabs");
        QVERIFY(engineer_tabs);
        const int vision_index = engineer_tabs->currentIndex();
        for (int i = 0; i < engineer_tabs->count(); ++i) {
            if (engineer_tabs->tabText(i) == "Recipe Rules") engineer_tabs->setCurrentIndex(i);
        }
        auto* controls_scroll = window.findChild<QScrollArea*>("recipeRulesControlsScroll");
        QVERIFY(controls_scroll);
        controls_scroll->ensureWidgetVisible(window.findChild<QPushButton*>("addRuleButton"));

        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("editInspectionRuleDialog");
            QVERIFY(dialog);
            auto* metric = dialog->findChild<QComboBox*>("ruleMetric");
            const int index = metric->findData("object|Part A|inside|Pocket|count");
            QVERIFY(index >= 0);
            QVERIFY(metric->findData(
                        "object|Part A|inside|Pocket|minimum_coverage_percent") >= 0);
            metric->setCurrentIndex(index);
            dialog->findChild<QComboBox*>("ruleComparator")->setCurrentText("==");
            dialog->findChild<QDoubleSpinBox*>("ruleValue")->setValue(1.0);
            dialog->findChild<QDoubleSpinBox*>("ruleTolerance")->setValue(0.0);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("addRuleButton"), Qt::LeftButton);
        auto* rules = window.findChild<QTableWidget*>("inspectionRulesTable");
        QCOMPARE(rules->rowCount(), 1);
        QVERIFY(rules->item(0, 0)->text().contains("Part A"));
        QVERIFY(rules->item(0, 0)->text().contains("Pocket"));
        QVERIFY(rules->item(0, 0)->text().contains("100%"));
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("editInspectionRuleDialog");
            QVERIFY(dialog);
            auto* metric = dialog->findChild<QComboBox*>("ruleMetric");
            const int index = metric->findData(
                "object|Part A|inside|Pocket|minimum_coverage_percent");
            QVERIFY(index >= 0);
            metric->setCurrentIndex(index);
            dialog->findChild<QComboBox*>("ruleComparator")->setCurrentText(">=");
            dialog->findChild<QDoubleSpinBox*>("ruleValue")->setValue(80.0);
            dialog->findChild<QDoubleSpinBox*>("ruleTolerance")->setValue(0.0);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("addRuleButton"), Qt::LeftButton);
        QCOMPARE(rules->rowCount(), 2);
        QVERIFY(rules->item(1, 0)->text().contains("minimum object-pixel coverage"));

        industrialvision::database::DatabaseManager database(database_path.toStdString());
        QVERIFY(database.open());
        industrialvision::database::RecipeRepository repository(database);
        std::vector<industrialvision::database::RecipeRecord> versions;
        QVERIFY(repository.listVersions(versions));
        const auto saved = industrialvision::inspection::RecipeVersion::importJson(
            versions.back().definition_json);
        QCOMPARE(saved.object_profiles.size(), std::size_t(1));
        QCOMPARE(saved.object_profiles.front().min_confidence, 31.0);
        QCOMPARE(saved.object_profiles.front().max_contour_area, 2000.0);
        QCOMPARE(saved.object_profiles.front().hue_min, 170);
        QCOMPARE(saved.object_profiles.front().hue_max, 10);
        QCOMPARE(saved.parameters.at("vision.max_objects"), std::string("2"));
        QCOMPARE(saved.parameters.at("vision.roi.visible"), std::string("1"));
        QCOMPARE(saved.named_regions.size(), std::size_t(1));
        QCOMPARE(saved.rules.size(), std::size_t(2));
        QCOMPARE(saved.rules.front().metric, std::string("object|Part A|inside|Pocket|count"));
        QCOMPARE(saved.rules.back().metric,
                 std::string("object|Part A|inside|Pocket|minimum_coverage_percent"));

        engineer_tabs->setCurrentIndex(vision_index);
        profiles->selectRow(0);
        QTimer::singleShot(0, [&window] {
            auto* confirmation = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(confirmation);
            confirmation->button(QMessageBox::Yes)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("removeNamedObjectButton"), Qt::LeftButton);
        QCOMPARE(profiles->rowCount(), 0);

        regions->selectRow(0);
        QTimer::singleShot(0, [&window] {
            auto* confirmation = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(confirmation);
            confirmation->button(QMessageBox::Yes)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("removeNamedRegionButton"), Qt::LeftButton);
        QCOMPARE(regions->rowCount(), 0);

        auto* roi_overlay = window.findChild<QCheckBox*>("visionRoiVisible");
        roi_overlay->setChecked(false);
        QTest::mouseClick(window.findChild<QPushButton*>("saveVisionSettingsButton"), Qt::LeftButton);
        QVERIFY(repository.listVersions(versions));
        const auto latest_version = industrialvision::inspection::RecipeVersion::importJson(
            versions.back().definition_json);
        QCOMPARE(latest_version.parameters.at("vision.roi.visible"), std::string("0"));
    }

    void calibratesScaleAndCapturesNamedLandmarks() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("landmarks.sqlite3");
        const QString image_path = QDir(directory.path()).filePath("landmarks.png");
        QImage target(120, 100, QImage::Format_RGB32);
        target.fill(Qt::black);
        {
            QPainter painter(&target);
            painter.fillRect(QRect(20, 20, 60, 50), Qt::red);
            painter.setBrush(Qt::black);
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(QPoint(36, 40), 4, 4);
            painter.fillRect(QRect(52, 36, 9, 9), Qt::white);
        }
        QVERIFY(target.save(image_path));

        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.setVisionLabVisible(true);
        window.show();
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("landmark-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("Landmark Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("landmark-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);
        QTimer::singleShot(0, [&window, image_path] {
            auto* dialog = window.findChild<QFileDialog*>("visionImageFileDialog");
            QVERIFY(dialog);
            dialog->selectFile(image_path);
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
        });
        QTest::mouseClick(window.findChild<QPushButton*>("loadVisionImageButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("runVisionButton"), Qt::LeftButton);
        auto* vision_result = window.findChild<QLabel*>("visionResult");
        QTRY_VERIFY(vision_result->text().contains("1 raw contours"));
        auto* objects = window.findChild<QTableWidget*>("detectedObjectsTable");
        QCOMPARE(objects->rowCount(), 1);
        objects->selectRow(0);

        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("saveNamedObjectDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("namedObjectName")->setText("Part A");
            dialog->findChild<QDoubleSpinBox*>("objectMinArea")->setValue(100.0);
            dialog->findChild<QDoubleSpinBox*>("objectMaxArea")->setValue(5000.0);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("saveNamedObjectButton"), Qt::LeftButton);
        QTRY_VERIFY(vision_result->text().contains("1 named matches"));

        QTimer::singleShot(0, [&window] {
            auto* length_dialog = window.findChild<QInputDialog*>();
            QVERIFY(length_dialog);
            length_dialog->setDoubleValue(50.0);
            QTimer::singleShot(0, [&window] {
                auto* unit_dialog = window.findChild<QInputDialog*>();
                QVERIFY(unit_dialog);
                unit_dialog->setTextValue("mm");
                unit_dialog->accept();
            });
            length_dialog->accept();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("calibratePhysicalScaleButton"), Qt::LeftButton);
        QTRY_VERIFY(vision_result->text().contains("click the first end"));

        auto* preview = window.findChild<QLabel*>("visionPreview");
        const auto preview_point = [preview](int x, int y) {
            const QRect content = preview->contentsRect();
            const double scale = std::min(static_cast<double>(content.width()) / 120.0,
                                          static_cast<double>(content.height()) / 100.0);
            return QPoint(
                content.x() + static_cast<int>((content.width() - 120.0 * scale) / 2.0 +
                                               (x + 0.5) * scale),
                content.y() + static_cast<int>((content.height() - 100.0 * scale) / 2.0 +
                                               (y + 0.5) * scale));
        };
        QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier, preview_point(10, 85));
        QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier, preview_point(110, 85));
        QTRY_VERIFY(vision_result->text().contains("1 named matches"));

        const auto mark_landmark = [&window, preview, &preview_point](const QString& name, int x, int y) {
            QTimer::singleShot(0, [&window, name] {
                auto* profile_dialog = window.findChild<QInputDialog*>();
                QVERIFY(profile_dialog);
                auto* profile_combo = profile_dialog->findChild<QComboBox*>();
                QVERIFY(profile_combo);
                profile_combo->setCurrentText("Part A");
                QTimer::singleShot(0, [&window, name] {
                    auto* name_dialog = window.findChild<QInputDialog*>();
                    QVERIFY(name_dialog);
                    name_dialog->setTextValue(name);
                    name_dialog->accept();
                });
                profile_dialog->accept();
            });
            QTest::mouseClick(window.findChild<QPushButton*>("markObjectLandmarkButton"), Qt::LeftButton);
            QTRY_VERIFY(window.findChild<QLabel*>("visionResult")->text().contains("click point"));
            QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier, preview_point(x, y));
            QTRY_VERIFY(window.findChild<QLabel*>("visionResult")->text().contains("1 named matches"));
        };
        mark_landmark("left", 36, 40);
        mark_landmark("right", 56, 40);

        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("editInspectionRuleDialog");
            QVERIFY(dialog);
            auto* metric = dialog->findChild<QComboBox*>("ruleMetric");
            QVERIFY(metric);
            const int distance_index = metric->findData("object|Part A|distance|left|right|mm");
            QVERIFY(distance_index >= 0);
            QCOMPARE(metric->currentData().toString(),
                     QString("object|Part A|distance|left|right|mm"));
            QVERIFY(metric->currentText().contains("calibrated mm"));
            metric->setCurrentIndex(distance_index);
            dialog->findChild<QComboBox*>("ruleComparator")->setCurrentText("==");
            dialog->findChild<QDoubleSpinBox*>("ruleValue")->setValue(10.0);
            dialog->findChild<QDoubleSpinBox*>("ruleTolerance")->setValue(0.5);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        window.findChild<QPushButton*>("addRuleButton")->click();
        QTRY_VERIFY(vision_result->text().contains("Recipe rules: PASS"));
        auto* rules_table = window.findChild<QTableWidget*>("inspectionRulesTable");
        QVERIFY(rules_table);
        QVERIFY2(rules_table->item(0, 7)->text().contains("actual 10.000 mm"),
                 qPrintable(rules_table->item(0, 7)->text()));
    }

    void engineerCanAddEditAndRemoveVersionedRules() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("recipes.sqlite3");
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.setVisionLabVisible(true);
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        auto* create_button = window.findChild<QPushButton*>("createRecipeButton");
        QVERIFY(create_button);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("rule-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("Rule Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("rule-recipe");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(create_button, Qt::LeftButton);

        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);
        window.show();
        auto* table = window.findChild<QTableWidget*>("inspectionRulesTable");
        auto* add_button = window.findChild<QPushButton*>("addRuleButton");
        auto* edit_button = window.findChild<QPushButton*>("editRuleButton");
        auto* remove_button = window.findChild<QPushButton*>("removeRuleButton");
        QVERIFY(table);
        QVERIFY(add_button);
        QVERIFY(edit_button);
        QVERIFY(remove_button);

        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("editInspectionRuleDialog");
            QVERIFY(dialog);
            auto* metric = dialog->findChild<QComboBox*>("ruleMetric");
            metric->setCurrentIndex(metric->findData("object_count"));
            dialog->findChild<QComboBox*>("ruleComparator")->setCurrentText(">=");
            dialog->findChild<QDoubleSpinBox*>("ruleValue")->setValue(1.0);
            dialog->findChild<QDoubleSpinBox*>("ruleTolerance")->setValue(0.0);
            dialog->findChild<QLineEdit*>("ruleDefectMessage")->setText("Relay was not found");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        add_button->click();
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 0)->text(), QString("All contours — detected count"));

        QImage test_image(120, 100, QImage::Format_RGB32);
        test_image.fill(Qt::black);
        {
            QPainter painter(&test_image);
            painter.fillRect(QRect(20, 20, 30, 30), Qt::red);
        }
        const QString test_image_path = QDir(directory.path()).filePath("red-target.png");
        QVERIFY(test_image.save(test_image_path));
        QTimer::singleShot(0, [&window, test_image_path] {
            auto* dialog = window.findChild<QFileDialog*>("visionImageFileDialog");
            QVERIFY(dialog);
            dialog->selectFile(test_image_path);
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
        });
        QTest::mouseClick(window.findChild<QPushButton*>("loadVisionImageButton"), Qt::LeftButton);
        QVERIFY2(window.findChild<QLabel*>("visionResult")->text().contains("raw contours"),
                 qPrintable(window.findChild<QLabel*>("visionResult")->text()));
        QTest::mouseClick(window.findChild<QPushButton*>("runVisionButton"), Qt::LeftButton);
        QVERIFY2(window.findChild<QLabel*>("visionResult")->text().contains("Recipe rules: PASS"),
                 qPrintable(window.findChild<QLabel*>("visionResult")->text()));

        table->selectRow(0);
        window.findChild<QPushButton*>("testSelectedRuleButton")->click();
        QVERIFY(table->item(0, 7)->text().startsWith("PASS"));
        QVERIFY(table->item(0, 6)->text().contains("Relay was not found"));
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("editInspectionRuleDialog");
            QVERIFY(dialog);
            dialog->findChild<QDoubleSpinBox*>("ruleValue")->setValue(2.0);
            dialog->findChild<QComboBox*>("ruleMatchedOutcome")->setCurrentIndex(1);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        edit_button->click();
        QCOMPARE(table->item(0, 2)->text(), QString("2"));
        QCOMPARE(table->item(0, 5)->text(), QString("REJECT if matched"));
        QCOMPARE(table->item(0, 6)->text(), QString("Relay was not found"));

        table->selectRow(0);
        QTimer::singleShot(0, [] {
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                if (auto* message = qobject_cast<QMessageBox*>(widget)) {
                    message->button(QMessageBox::Yes)->click();
                }
            }
        });
        remove_button->click();
        QCOMPARE(table->rowCount(), 0);
        auto* versions = window.findChild<QComboBox*>("engineerRecipeSelector");
        QVERIFY(versions);
        QCOMPARE(versions->count(), 4);
        QCOMPARE(versions->itemText(0).contains("v1.0.3"), true);
        QCOMPARE(versions->itemText(3).contains("v1.0.0"), true);
        QVERIFY(!window.findChild<QComboBox*>("ruleLogicalOperator"));

        industrialvision::database::DatabaseManager database(database_path.toStdString());
        QVERIFY(database.open());
        industrialvision::database::RecipeRepository repository(database);
        std::vector<industrialvision::database::RecipeRecord> saved_versions;
        QVERIFY(repository.listVersions(saved_versions));
        QCOMPARE(saved_versions.size(), std::size_t(4));
        const auto latest = industrialvision::inspection::RecipeVersion::importJson(
            saved_versions.back().definition_json);
        QVERIFY(latest.rules.empty());
    }

    void administratorCanManageLocalUsers() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("accounts.sqlite3");
        industrialvision::database::DatabaseManager database(database_path.toStdString());
        QVERIFY(database.initializeSchema());
        industrialvision::database::UserRepository repository(database);
        QVERIFY(repository.createUser("boss", "Boss", " administrator ", "pw12"));

        industrialvision::ui::MainWindow window(nullptr, false, database_path, true);
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("loginUsername")->setText("boss");
            dialog->findChild<QLineEdit*>("loginPassword")->setText("pw12");
            dialog->findChild<QPushButton*>("loginButton")->click();
        });
        QVERIFY(window.signIn());
        QCOMPARE(window.currentRole(), QString("Administrator"));
        QVERIFY(window.findChild<QComboBox*>("cameraDeviceSelector")->isVisibleTo(&window));
        QVERIFY(!window.findChild<QTabWidget*>("engineerTabs")->isTabVisible(0));
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        auto* administration = window.findChild<QPushButton*>("navAdministration");
        QVERIFY(administration->isEnabled());
        QTest::mouseClick(administration, Qt::LeftButton);
        auto* add_button = window.findChild<QPushButton*>("addUserButton");
        auto* table = window.findChild<QTableWidget*>("usersTable");
        QVERIFY(add_button);
        QVERIFY(table);

        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("addLocalUserDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("newUsername")->setText("vision.engineer");
            dialog->findChild<QLineEdit*>("newDisplayName")->setText("Vision Engineer");
            dialog->findChild<QLineEdit*>("newUserPassword")->setText("pw12");
            dialog->findChild<QLineEdit*>("newUserQuestion")->setText("First pet?");
            dialog->findChild<QLineEdit*>("newUserAnswer")->setText("Rex");
            auto* role = dialog->findChild<QComboBox*>("newUserRole");
            role->setCurrentIndex(role->findData("Administrator"));
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(add_button, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 2);
        QCOMPARE(table->item(1, 0)->text(), QString("vision.engineer"));

        const auto stored = repository.findByUsername("vision.engineer");
        QVERIFY(stored.has_value());
        QCOMPARE(QString::fromStdString(stored->role), QString("Administrator"));
        QCOMPARE(QString::fromStdString(stored->password_hash), QString("pw12"));
        QCOMPARE(QString::fromStdString(stored->security_question), QString("First pet?"));
        QCOMPARE(QString::fromStdString(stored->security_answer), QString("rex"));

        table->selectRow(1);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("changeUserRoleDialog");
            QVERIFY(dialog);
            dialog->findChild<QComboBox*>()->setCurrentText("Engineer");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("changeUserRoleButton"), Qt::LeftButton);
        QCOMPARE(table->item(1, 2)->text(), QString("Engineer"));

        table->selectRow(1);
        QTimer::singleShot(0, [] {
            auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (message) {
                message->button(QMessageBox::Yes)->click();
            }
        });
        QTest::mouseClick(window.findChild<QPushButton*>("removeUserButton"), Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
    }

    void visionLabTabIsHiddenButKeptInTheApplication() {
        industrialvision::ui::MainWindow window(nullptr, false);
        auto* tabs = window.findChild<QTabWidget*>("engineerTabs");
        QVERIFY(tabs);
        int vision_tab = -1;
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->tabText(i) == "Vision Lab") {
                vision_tab = i;
            }
        }
        QVERIFY(vision_tab >= 0);
        QVERIFY(!tabs->isTabVisible(vision_tab));
        QVERIFY(window.findChild<QPushButton*>("runVisionButton"));
        window.setVisionLabVisible(true);
        QVERIFY(tabs->isTabVisible(vision_tab));
    }

    void loginIsRequiredAndRolesLockMenuOptions() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("login.sqlite3");
        const QStringList navs = {"navProduction", "navRecipes", "navEngineer",
                                  "navHistory", "navDiagnostics", "navAdministration"};
        const auto enabledNavs = [&navs](industrialvision::ui::MainWindow& window) {
            QStringList enabled;
            for (const QString& id : navs) {
                if (window.findChild<QPushButton*>(id)->isEnabled()) {
                    enabled << id;
                }
            }
            return enabled;
        };

        industrialvision::ui::MainWindow window(nullptr, false, database_path, true);
        QCOMPARE(enabledNavs(window), QStringList({"navProduction"}));

        // First run: no accounts yet, so the dialog creates the administrator.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("setupUsername")->setText("boss");
            dialog->findChild<QLineEdit*>("setupPassword")->setText("1234");
            dialog->findChild<QLineEdit*>("setupConfirmPassword")->setText("9999");
            dialog->findChild<QLineEdit*>("setupAnswer")->setText("Rex");
            dialog->findChild<QPushButton*>("setupCreateButton")->click();
            QVERIFY(!dialog->findChild<QLabel*>("setupError")->text().isEmpty());
            dialog->findChild<QLineEdit*>("setupConfirmPassword")->setText("1234");
            dialog->findChild<QPushButton*>("setupCreateButton")->click();
        });
        QVERIFY(window.signIn());
        QCOMPARE(window.currentRole(), QString("Administrator"));
        QCOMPARE(enabledNavs(window), navs);

        {
            industrialvision::database::DatabaseManager database(database_path.toStdString());
            QVERIFY(database.open());
            industrialvision::database::UserRepository repository(database);
            QVERIFY(repository.createUser("op", "op", "Operator", "pass", "Favourite colour?", "Blue"));
        }

        // Wrong password is rejected, the operator then signs in and the menu locks accordingly.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("loginUsername")->setText("op");
            dialog->findChild<QLineEdit*>("loginPassword")->setText("wrong");
            dialog->findChild<QPushButton*>("loginButton")->click();
            QVERIFY(!dialog->findChild<QLabel*>("loginError")->text().isEmpty());
            dialog->findChild<QLineEdit*>("loginPassword")->setText("pass");
            dialog->findChild<QPushButton*>("loginButton")->click();
        });
        window.signOut();
        QCOMPARE(window.currentUsername(), QString("op"));
        QCOMPARE(window.currentRole(), QString("Operator"));
        QCOMPARE(enabledNavs(window), QStringList({"navProduction", "navHistory"}));
        QVERIFY(!window.findChild<QTabWidget*>("engineerTabs")->isTabVisible(0));

        // Forgotten password: the security answer (case-insensitive) allows choosing a new one.
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("loginUsername")->setText("op");
            dialog->findChild<QPushButton*>("forgotPasswordButton")->click();
            dialog->findChild<QPushButton*>("recoveryContinueButton")->click();
            QCOMPARE(dialog->findChild<QLabel*>("recoveryQuestion")->text(), QString("Favourite colour?"));
            dialog->findChild<QLineEdit*>("recoveryAnswer")->setText("green");
            dialog->findChild<QLineEdit*>("recoveryNewPassword")->setText("fresh1");
            dialog->findChild<QLineEdit*>("recoveryConfirmPassword")->setText("fresh1");
            dialog->findChild<QPushButton*>("recoveryResetButton")->click();
            QVERIFY(!dialog->findChild<QLabel*>("recoveryError")->text().isEmpty());
            dialog->findChild<QLineEdit*>("recoveryAnswer")->setText("BLUE");
            dialog->findChild<QPushButton*>("recoveryResetButton")->click();
            dialog->findChild<QLineEdit*>("loginPassword")->setText("fresh1");
            dialog->findChild<QPushButton*>("loginButton")->click();
        });
        window.signOut();
        QCOMPARE(window.currentRole(), QString("Operator"));
    }

    void languageToggleTranslatesTheAppInterface() {
        industrialvision::ui::MainWindow window(nullptr, false);
        window.show();

        auto* production = window.findChild<QPushButton*>("navProduction");
        QVERIFY(production);
        QCOMPARE(production->text(), QString("Production"));

        QTest::mouseClick(window.findChild<QPushButton*>("navAdministration"), Qt::LeftButton);
        auto* toggle = window.findChild<QCheckBox*>("languageToggle");
        QVERIFY(toggle);
        toggle->setChecked(true);
        QTRY_VERIFY(production->text() == QString("Producción"));

        QCOMPARE(window.findChild<QPushButton*>("navRecipes")->text(), QString("Biblioteca de recetas"));
        QCOMPARE(window.findChild<QPushButton*>("navEngineer")->text(), QString("Laboratorio de ingeniería"));
        QCOMPARE(window.findChild<QPushButton*>("navHistory")->text(), QString("Historial de inspecciones"));
        QCOMPARE(window.findChild<QPushButton*>("navDiagnostics")->text(), QString("Diagnóstico"));
        QCOMPARE(window.findChild<QPushButton*>("navAdministration")->text(), QString("Administración"));
        QVERIFY(window.findChild<QCheckBox*>("scanLinkageEnabled")->text().contains(
            QString("número de parte")));

        toggle->setChecked(false);
        QTRY_VERIFY(production->text() == QString("Production"));
    }

    void productionPageShowsLiveCameraFrameWhenAvailable() {
        industrialvision::ui::MainWindow window;
        auto* preview = window.findChild<QLabel*>("cameraPreview");
        auto* status = window.findChild<QLabel*>("cameraStatus");
        QVERIFY(preview);
        QVERIFY(status);
        window.show();

        if (status->text().startsWith("CAMERA UNAVAILABLE")) {
            QSKIP(qPrintable(status->text()));
        }
        QTRY_VERIFY_WITH_TIMEOUT(status->text().startsWith("LIVE") ||
                                 status->text().startsWith("CAMERA ERROR"), 5000);
        QVERIFY2(status->text().startsWith("LIVE"), qPrintable(status->text()));
        QVERIFY2(!preview->pixmap(Qt::ReturnByValue).isNull(), qPrintable(status->text()));
        QVERIFY(preview->width() > window.width() * 0.85);
        QVERIFY(preview->height() > window.height() * 0.75);
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navEngineer"), Qt::LeftButton);
        window.setVisionLabVisible(true);
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);
        QTest::mouseClick(window.findChild<QPushButton*>("runVisionButton"), Qt::LeftButton);
        QVERIFY2(window.findChild<QLabel*>("visionResult")->text().startsWith("OpenCV "),
                 qPrintable(window.findChild<QLabel*>("visionResult")->text()));
    }

    void dynamicSerialPatternBuilderAndProductionValidation() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("linkage.sqlite3");
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        window.show();

        // 1. Create a recipe
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navRecipes"), Qt::LeftButton);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("createRecipeDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("recipeProductId")->setText("lx14-product");
            dialog->findChild<QLineEdit*>("recipeProductName")->setText("LX14 Product");
            dialog->findChild<QLineEdit*>("recipeId")->setText("recipe-lx14");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("createRecipeButton"), Qt::LeftButton);

        // 2. Go to Administration and add part-number mapping
        QTest::mouseClick(window.findChild<QPushButton*>("navAdministration"), Qt::LeftButton);
        auto* linkage_table = window.findChild<QTableWidget*>("scanLinkageTable");
        auto* add_linkage_btn = window.findChild<QPushButton*>("addScanLinkageButton");
        auto* linkage_check = window.findChild<QCheckBox*>("scanLinkageEnabled");
        QVERIFY(linkage_table);
        QVERIFY(add_linkage_btn);
        QVERIFY(linkage_check);

        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto edits = dialog->findChildren<QLineEdit*>();
            QVERIFY(!edits.isEmpty());
            edits[0]->setText("LX14");

            auto* length_spin = dialog->findChild<QSpinBox*>("serialLengthSpin");
            QVERIFY(length_spin);
            length_spin->setValue(4);

            auto* container = dialog->findChild<QWidget*>("serialPositionsContainer");
            QVERIFY(container);
            auto combos = container->findChildren<QComboBox*>();
            QVERIFY(combos.size() >= 4);
            combos[0]->setCurrentIndex(combos[0]->findData("L"));
            combos[1]->setCurrentIndex(combos[1]->findData("L"));
            combos[2]->setCurrentIndex(combos[2]->findData("N"));
            combos[3]->setCurrentIndex(combos[3]->findData("N"));

            auto* preview = dialog->findChild<QLabel*>("serialPreviewLabel");
            QVERIFY(preview);
            QVERIFY(preview->text().contains("^[A-Za-z][A-Za-z][0-9][0-9]$"));

            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        QTest::mouseClick(add_linkage_btn, Qt::LeftButton);

        QCOMPARE(linkage_table->rowCount(), 1);
        QCOMPARE(linkage_table->item(0, 1)->text(), QString("LX14"));
        QVERIFY(linkage_table->item(0, 3)->text().contains("L,L,N,N"));

        // Enable linkage
        linkage_check->setChecked(true);

        // 3. Test production two-scan workflow
        QTest::mouseClick(window.findChild<QPushButton*>("navProduction"), Qt::LeftButton);
        auto* barcode_input = window.findChild<QLineEdit*>("barcodeInput");
        auto* result_label = window.findChild<QLabel*>("productionResult");
        QVERIFY(barcode_input);
        QVERIFY(result_label);

        // Scan unknown part
        barcode_input->setText("UNKNOWN_PART");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(result_label->text().contains("PART NUMBER NOT RECOGNIZED"));

        // Scan valid part
        barcode_input->setText("LX14");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(result_label->text().contains("PART ACCEPTED"));
        QVERIFY(result_label->text().contains("Scan the serial number"));

        // Scan serial with wrong length (5 digits instead of 4)
        barcode_input->setText("LX145");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(result_label->text().contains("SERIAL REJECTED"));
        QVERIFY(result_label->text().contains("L,L,N,N"));

        // Scan serial with wrong format (starts with number instead of letter)
        barcode_input->setText("1X14");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(result_label->text().contains("SERIAL REJECTED"));

        // Scan serial with wrong format (ends with letter instead of number)
        barcode_input->setText("LXAB");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(result_label->text().contains("SERIAL REJECTED"));

        // Scan dynamic serial that matches L,L,N,N (different from LX14)
        barcode_input->setText("AB82");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        // Valid serial accepted - then attempts inspection
        QVERIFY(!result_label->text().contains("SERIAL REJECTED"));

        window.findChild<QPushButton*>("navAdministration")->click();
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QCheckBox*>("serialOnlyTriggerEnabled")->setChecked(true);
            dialog->findChild<QCheckBox*>("serialAdvancedCheck")->setChecked(true);
            dialog->findChild<QLineEdit*>("serialRegexInput")->setText("SER-[0-9]+|LX14");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        window.findChild<QPushButton*>("serialOnlyTriggerButton")->click();
        QCOMPARE(linkage_table->rowCount(), 2);
        QCOMPARE(linkage_table->item(0, 1)->text(), QString("Serial only"));

        window.findChild<QPushButton*>("navProduction")->click();
        barcode_input->setText("LX14");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(result_label->text().contains("AMBIGUOUS SCAN"));

        barcode_input->setText("SER-42-suffix");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(result_label->text().contains("SCAN NOT RECOGNIZED"));

        barcode_input->setText("SER-42");
        QTest::keyClick(barcode_input, Qt::Key_Return);
        QVERIFY(result_label->text().contains("IMAGE REQUIRED"));

        linkage_check->setChecked(false);
        QSettings().setValue("production/scan_linkage_enabled", false);
    }
};

QTEST_MAIN(IndustrialVisionUiTests)

#include "industrialvision_ui_tests.moc"

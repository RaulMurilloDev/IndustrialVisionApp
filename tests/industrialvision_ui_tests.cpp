#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QInputDialog>
#include <QPainter>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QTest>
#include <QTimer>
#include <QTemporaryDir>
#include <QDir>

#include <algorithm>

#include "industrialvision/ui/main_window.hpp"
#include "industrialvision/database/repositories.hpp"

class IndustrialVisionUiTests : public QObject {
    Q_OBJECT

private slots:
    void navigationChangesPages() {
        industrialvision::ui::MainWindow window(nullptr, false);
        window.show();
        auto* scale = window.findChild<QComboBox*>("uiScaleSelector");
        QVERIFY(scale);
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

    void productionRequiresAScanBeforeTesting() {
        industrialvision::ui::MainWindow window(nullptr, false);
        auto* run_button = window.findChild<QPushButton*>("runProductionInspectionButton");
        auto* barcode_input = window.findChild<QLineEdit*>("barcodeInput");
        QVERIFY(run_button);
        QVERIFY(barcode_input);
        auto* preview = window.findChild<QLabel*>("cameraPreview");
        QVERIFY(preview);
        QVERIFY(preview->minimumHeight() >= 480);
        QTest::mouseClick(run_button, Qt::LeftButton);
        QVERIFY(window.findChild<QLabel*>("productionResult")->text().startsWith("SCAN REQUIRED"));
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
        QCOMPARE(versions.size(), std::size_t(1));
        QVERIFY(versions.front().archived);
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
        QTest::mouseClick(window.findChild<QPushButton*>("addPresenceRuleButton"), Qt::LeftButton);
        QVERIFY(window.findChild<QComboBox*>("productionRecipeSelector")->currentText().contains("v1.0.2"));

        QTest::mouseClick(window.findChild<QPushButton*>("navProduction"), Qt::LeftButton);
        auto* barcode = window.findChild<QLineEdit*>("barcodeInput");
        barcode->setText("SERIAL-001");
        QTest::mouseClick(window.findChild<QPushButton*>("runProductionInspectionButton"), Qt::LeftButton);
        QVERIFY2(window.findChild<QLabel*>("productionResult")->text().contains("TEST PASS"),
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

        QTest::mouseClick(window.findChild<QPushButton*>("navHistory"), Qt::LeftButton);
        auto* history = window.findChild<QTableWidget*>("inspectionHistoryTable");
        QVERIFY(history);
        QCOMPARE(history->rowCount(), 1);
        QCOMPARE(history->item(0, 1)->text(), QString("SERIAL-001"));
        QCOMPARE(history->item(0, 3)->text(), QString("1.0.2"));
        QCOMPARE(history->item(0, 4)->text(), QString("TEST_PASS"));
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
        QVERIFY(!window.findChild<QPushButton*>("removeNamedObjectButton"));
        QVERIFY(!window.findChild<QPushButton*>("removeNamedRegionButton"));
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
        QCOMPARE(window.findChild<QTableWidget*>("namedRegionsTable")->rowCount(), 1);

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
    }

    void engineerCanAddEditAndRemoveVersionedRules() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString database_path = QDir(directory.path()).filePath("recipes.sqlite3");
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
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
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(add_button, Qt::LeftButton);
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
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("editInspectionRuleDialog");
            QVERIFY(dialog);
            dialog->findChild<QDoubleSpinBox*>("ruleValue")->setValue(2.0);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(edit_button, Qt::LeftButton);
        QCOMPARE(table->item(0, 2)->text(), QString("2"));

        table->selectRow(0);
        window.findChild<QComboBox*>("ruleLogicalOperator")->setCurrentText(
            "Single rule must fail (NOT)");
        QTest::mouseClick(remove_button, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 0);
        auto* versions = window.findChild<QComboBox*>("engineerRecipeSelector");
        QVERIFY(versions);
        QCOMPARE(versions->count(), 4);
        QCOMPARE(window.findChild<QComboBox*>("ruleLogicalOperator")->currentText(),
                 QString("All rules must pass (AND)"));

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
        industrialvision::ui::MainWindow window(nullptr, false, database_path);
        QTest::mouseClick(window.findChild<QPushButton*>("productionNavigationButton"), Qt::LeftButton);
        QTest::mouseClick(window.findChild<QPushButton*>("navAdministration"), Qt::LeftButton);
        auto* add_button = window.findChild<QPushButton*>("addUserButton");
        auto* table = window.findChild<QTableWidget*>("usersTable");
        QVERIFY(add_button);
        QVERIFY(table);

        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("addLocalUserDialog");
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("newUsername")->setText("vision.engineer");
            dialog->findChild<QLineEdit*>("newDisplayName")->setText("Vision Engineer");
            dialog->findChild<QLineEdit*>("newUserPassword")->setText("secure-test-password");
            dialog->findChild<QComboBox*>("newUserRole")->setCurrentText("Operator");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(add_button, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 0)->text(), QString("vision.engineer"));

        industrialvision::database::DatabaseManager database(database_path.toStdString());
        QVERIFY(database.open());
        industrialvision::database::UserRepository repository(database);
        const auto stored = repository.findByUsername("vision.engineer");
        QVERIFY(stored.has_value());
        QVERIFY(QString::fromStdString(stored->password_hash).startsWith("pbkdf2_sha256$210000$"));

        table->selectRow(0);
        QTimer::singleShot(0, [&window] {
            auto* dialog = window.findChild<QDialog*>("changeUserRoleDialog");
            QVERIFY(dialog);
            dialog->findChild<QComboBox*>()->setCurrentText("Engineer");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QTest::mouseClick(window.findChild<QPushButton*>("changeUserRoleButton"), Qt::LeftButton);
        QCOMPARE(table->item(0, 2)->text(), QString("Engineer"));

        table->selectRow(0);
        QTimer::singleShot(0, [] {
            auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (message) {
                message->button(QMessageBox::Yes)->click();
            }
        });
        QTest::mouseClick(window.findChild<QPushButton*>("removeUserButton"), Qt::LeftButton);
        QCOMPARE(table->rowCount(), 0);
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
        window.findChild<QTabWidget*>("engineerTabs")->setCurrentIndex(0);
        QTest::mouseClick(window.findChild<QPushButton*>("runVisionButton"), Qt::LeftButton);
        QVERIFY2(window.findChild<QLabel*>("visionResult")->text().startsWith("OpenCV "),
                 qPrintable(window.findChild<QLabel*>("visionResult")->text()));
    }
};

QTEST_MAIN(IndustrialVisionUiTests)

#include "industrialvision_ui_tests.moc"

#pragma once

#include <QMainWindow>
#include <QImage>
#include <QPoint>
#include <QString>

#include <memory>
#include <string>
#include <vector>

#include "industrialvision/camera/camera_manager.hpp"
#include "industrialvision/database/database_manager.hpp"
#include "industrialvision/database/repositories.hpp"
#include "industrialvision/inspection/recipe_manager.hpp"
#include "industrialvision/vision/vision_pipeline.hpp"

class QStackedWidget;
class QTableWidget;
class QLabel;
class QComboBox;
class QSpinBox;
class QDoubleSpinBox;
class QCheckBox;
class QPushButton;
class QWidget;
class QVBoxLayout;
class QLineEdit;
class QTimer;

namespace industrialvision::ui {

class CameraPreview;
class VisionPreview;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr,
                        bool start_camera = true,
                        QString database_path = {});

    int currentPageIndex() const;

private:
    void applyIndustrialTheme();
    void navigateTo(int page_index);
    void initializeRecipeStorage(const QString& database_path);
    void refreshRecipes();
    void refreshEngineerRecipes();
    void refreshUsers();
    void refreshHistory();
    void refreshProductionRecipes();
    void saveEngineerRecipe(inspection::RecipeVersion recipe);
    vision::PipelineConfig currentPipelineConfig() const;
    vision::PipelineConfig pipelineConfigForRecipe(const inspection::RecipeVersion& recipe) const;
    void storePipelineConfig(inspection::RecipeVersion& recipe) const;
    void applyPipelineConfig(const vision::PipelineConfig& config);
    void addMeasurementRule(const QString& metric, const QString& comparator, double value);
    void selectVisionObject();
    void selectVisionObjectAt(const QPoint& image_position);
    void useSelectedObjectAsRoi();
    void saveSelectedObjectProfile();
    void editSelectedObjectProfile();
    void showObjectProfileEditor(vision::ObjectProfile profile, bool editing,
                                 vision::Blob selected_blob, bool has_selected_blob);
    void saveCurrentNamedRegion();
    void refreshObjectDefinitions();
    void saveVisionSettings();
    void editRule();
    void removeRule();
    void addRule();
    void loadVisionImage();
    void runVisionTest();
    void scheduleVisionUpdate();
    void updateVisionSettingsSummary();
    void applyUiScale(double scale);
    void runProductionInspection();
    void resumeLivePreview();
    void addUser();
    void changeUserRole();
    void removeUser();
    void createRecipe();
    void importRecipe();
    void exportSelectedRecipe();
    void archiveSelectedRecipe();

    QStackedWidget* pages_ = nullptr;
    QWidget* sidebar_ = nullptr;
    QWidget* top_bar_widget_ = nullptr;
    QVBoxLayout* content_layout_ = nullptr;
    QTableWidget* recipes_table_ = nullptr;
    QTableWidget* rules_table_ = nullptr;
    QTableWidget* users_table_ = nullptr;
    QTableWidget* history_table_ = nullptr;
    QTableWidget* objects_table_ = nullptr;
    QTableWidget* object_profiles_table_ = nullptr;
    QTableWidget* named_regions_table_ = nullptr;
    QLabel* recipe_notice_ = nullptr;
    QLabel* vision_result_ = nullptr;
    VisionPreview* vision_preview_ = nullptr;
    QLabel* vision_settings_summary_ = nullptr;
    QLabel* production_result_ = nullptr;
    CameraPreview* camera_preview_ = nullptr;
    QLabel* camera_status_ = nullptr;
    QPushButton* production_navigation_button_ = nullptr;
    bool production_navigation_expanded_ = false;
    QComboBox* engineer_recipe_selector_ = nullptr;
    QComboBox* production_recipe_selector_ = nullptr;
    QComboBox* logical_operator_selector_ = nullptr;
    QComboBox* vision_algorithm_selector_ = nullptr;
    QComboBox* vision_display_mode_ = nullptr;
    QCheckBox* vision_live_feedback_ = nullptr;
    QComboBox* ui_scale_selector_ = nullptr;
    QSpinBox* hue_min_ = nullptr;
    QSpinBox* hue_max_ = nullptr;
    QSpinBox* saturation_min_ = nullptr;
    QSpinBox* saturation_max_ = nullptr;
    QSpinBox* value_min_ = nullptr;
    QSpinBox* value_max_ = nullptr;
    QSpinBox* threshold_ = nullptr;
    QSpinBox* canny_low_ = nullptr;
    QSpinBox* canny_high_ = nullptr;
    QSpinBox* morphology_kernel_ = nullptr;
    QCheckBox* roi_enabled_ = nullptr;
    QSpinBox* roi_x_ = nullptr;
    QSpinBox* roi_y_ = nullptr;
    QSpinBox* roi_width_ = nullptr;
    QSpinBox* roi_height_ = nullptr;
    QCheckBox* roi_visible_ = nullptr;
    QDoubleSpinBox* contour_area_ = nullptr;
    QSpinBox* max_objects_ = nullptr;
    QTimer* vision_update_timer_ = nullptr;
    QString base_style_sheet_;
    double ui_scale_ = 1.0;
    QLineEdit* barcode_input_ = nullptr;
    QImage latest_camera_image_;
    QImage selected_vision_image_;
    QImage inspected_camera_image_;
    cv::Mat latest_vision_display_;
    vision::VisionPipelineResult latest_vision_result_;
    vision::Blob selected_vision_blob_;
    bool has_selected_vision_blob_ = false;
    bool has_vision_result_ = false;
    std::string latest_vision_recipe_identity_;
    bool production_frame_frozen_ = false;
    camera::CameraManager* camera_capture_ = nullptr;
    std::unique_ptr<database::DatabaseManager> database_;
    std::unique_ptr<database::RecipeRepository> recipe_repository_;
    std::unique_ptr<database::UserRepository> user_repository_;
    std::unique_ptr<database::ResultRepository> result_repository_;
    QString inspection_image_directory_;
    inspection::RecipeManager recipe_manager_;
    std::vector<inspection::RecipeVersion> recipe_rows_;
};

}  // namespace industrialvision::ui

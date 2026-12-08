#pragma once

#include <QMainWindow>
#include <QImage>
#include <QPoint>
#include <QString>

#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <opencv2/core.hpp>

#include "industrialvision/camera/camera_manager.hpp"
#include "industrialvision/database/database_manager.hpp"
#include "industrialvision/database/repositories.hpp"
#include "industrialvision/inspection/recipe_manager.hpp"
#include "industrialvision/vision/vision_pipeline.hpp"

class QStackedWidget;
class QTableWidget;
class QListWidget;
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
class QScrollArea;
class QSplitter;
class QResizeEvent;
class QProcess;

namespace industrialvision::ui {

class CameraPreview;
class VisionPreview;
class TeachingPage;
class ImageSelectionCanvas;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr,
                        bool start_camera = true,
                        QString database_path = {},
                        bool require_login = false);

    int currentPageIndex() const;

    // Vision Lab is hidden in the Engineer tabs for now; its logic and widgets stay available.
    void setVisionLabVisible(bool visible);

    // Runs the sign-in dialog when login is required; returns false if the user exits.
    bool signIn();
    void signOut();
    QString currentUsername() const { return current_username_; }
    QString currentRole() const { return current_role_; }

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void applyIndustrialTheme();
    bool pageAllowed(int page_index) const;
    void applyPermissions();
    bool require_login_ = false;
    QString current_username_;
    QString current_role_ = QStringLiteral("Administrator");
    QLabel* session_label_ = nullptr;
    QPushButton* logout_button_ = nullptr;
    void navigateTo(int page_index);
    void initializeRecipeStorage(const QString& database_path);
    void refreshStorageLocations();
    bool relocateDatabase(const QString& folder);
    void refreshRecipes(int selected_recipe_index = -1);
    void refreshEngineerRecipes();
    void refreshUsers();
    void refreshHistory();
    void refreshProductionRecipes();
    // capture_pipeline copies the Engineer tab's current vision settings into the saved version;
    // metadata-only changes (part-number mappings, clones) must keep the recipe's own settings.
    void saveEngineerRecipe(inspection::RecipeVersion recipe, bool capture_pipeline = true);
    vision::PipelineConfig currentPipelineConfig() const;
    vision::PipelineConfig pipelineConfigForRecipe(const inspection::RecipeVersion& recipe) const;
    void storePipelineConfig(inspection::RecipeVersion& recipe) const;
    void applyPipelineConfig(const vision::PipelineConfig& config);
    void addMeasurementRule(const QString& metric, const QString& comparator, double value);
    void selectVisionObject();
    void selectVisionObjectAt(const QPoint& image_position);
    void sampleBackgroundAt(const QPoint& image_position);
    void beginVisionSuggestion();
    void suggestVisionSettingsAt(const QPoint& image_position);
    void startScaleCalibration();
    void startLandmarkCapture();
    void zoomToSelectedObject();
    void updateProductionPreview();
    void updateDiagnostics();
    void useSelectedObjectAsRoi();
    void saveSelectedObjectProfile();
    void editSelectedObjectProfile();
    void showObjectProfileEditor(vision::ObjectProfile profile, bool editing,
                                 vision::Blob selected_blob, bool has_selected_blob);
    void saveCurrentNamedRegion();
    void refreshObjectDefinitions();
    void removeSelectedObjectProfile();
    void removeSelectedNamedRegion();
    void saveVisionSettings();
    void editRule();
    void removeRule();
    void addPresenceRule();
    void editPresenceRule();
    void removePresenceRule();
    void refreshPresenceRules();
    void refreshRecipeRulesVisual();
    void refreshPresenceObjectPreview();
    void savePresenceRuleFromVisualEditor();
    void testSelectedPresenceRule();
    void editPresenceSegmentation();
    void testCompleteRecipe();
    void refreshRecipeRulesData();
    void runProductionRetest();
    void highlightProductionCard(int card_index);
    inspection::RecipeInspectionResult evaluatePresenceRules(
        const inspection::RecipeVersion& recipe, const cv::Mat& bgr,
        const std::string& only_rule_id = {}) const;
    void addRule();
    void loadVisionImage();
    void runVisionTest();
    void runSelectedRuleTest();
    void scheduleVisionUpdate();
    void updateVisionSettingsSummary();
    void applyUiScale(double scale);
    void runProductionInspection();
    void runTrayInspection();
    QString productionFrameError(const inspection::RecipeVersion& recipe) const;
    void resumeLivePreview();
    void refreshCameraDevices();
    void selectCameraDevice(int index);
    void addUser();
    void changeUserRole();
    void removeUser();
    void createRecipe();
    void importRecipe();
    void exportSelectedRecipe();
    void archiveSelectedRecipe();
    void refreshScanLinkageMappings();
    void addScanLinkageMapping();
    void configureSerialOnlyTrigger(int recipe_index = -1);
    void editScanLinkageMapping();
    void removeScanLinkageMapping();
    void refreshInspectionOverview();
    void refreshInspectionDetails();
    void cloneInspection();
    void changeInspectionRecipe();
    void removeInspection();
    bool saveInspectionVersions(std::vector<inspection::RecipeVersion> versions);
    int activeProductionRecipeIndex() const;
    void saveScanLinkageRecipe(int recipe_index,
                               const std::vector<std::pair<QString, int>>& patterns,
                               const QString& serial_regex,
                               const QString& serial_format = QString{});
    void clearInspectionHistory();
    void applyInspectionRetention();
    void runGpioPulse(bool passed);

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
    QTableWidget* presence_rules_table_ = nullptr;
    QTableWidget* presence_state_conditions_table_ = nullptr;
    industrialvision::ui::ImageSelectionCanvas* recipe_rules_canvas_ = nullptr;
    QLineEdit* presence_name_edit_ = nullptr;
    QComboBox* presence_object_combo_ = nullptr;
    QDoubleSpinBox* presence_threshold_spin_ = nullptr;
    QSpinBox* presence_tolerance_x_spin_ = nullptr;
    QSpinBox* presence_tolerance_y_spin_ = nullptr;
    QSpinBox* presence_search_margin_x_spin_ = nullptr;
    QSpinBox* presence_search_margin_y_spin_ = nullptr;
    QCheckBox* presence_enabled_check_ = nullptr;
    QComboBox* presence_state_combo_ = nullptr;
    std::vector<inspection::StateCondition> pending_state_conditions_;
    QLabel* presence_dirty_label_ = nullptr;
    bool presence_loading_ = false;
    bool presence_creating_new_ = false;
    inspection::PresenceSegmentation presence_segmentation_draft_;
    std::string pending_select_rule_id_;
    bool inspection_in_progress_ = false;
    void markPresenceDirty(bool dirty);
    void populatePresenceStates();
    QString pending_required_state_id_;
    void refreshProductionRuleSummary();
    QLabel* production_recipe_summary_ = nullptr;
    QTableWidget* production_rules_table_ = nullptr;
    QScrollArea* production_results_scroll_ = nullptr;
    QWidget* production_card_container_ = nullptr;
    QWidget* production_info_panel_ = nullptr;
    QSplitter* production_splitter_ = nullptr;
    QCheckBox* production_details_toggle_ = nullptr;
    QCheckBox* scan_linkage_enabled_check_ = nullptr;
    QTableWidget* scan_linkage_table_ = nullptr;
    QTableWidget* inspections_table_ = nullptr;
    QListWidget* inspection_checks_list_ = nullptr;
    QListWidget* inspection_objects_list_ = nullptr;
    QLabel* inspection_linkage_status_ = nullptr;
    QPushButton* retest_button_ = nullptr;
    bool production_retest_request_ = false;
    std::string latest_production_inspection_id_;
    int production_scan_recipe_index_ = -1;
    QString production_part_number_;
    cv::Mat production_preview_bgr_;
    std::vector<inspection::PresenceRuleResult> production_preview_results_;
    QLabel* production_diagnostics_ = nullptr;
    QLabel* presence_object_thumbnail_ = nullptr;
    QLabel* presence_test_result_ = nullptr;
    QTableWidget* complete_recipe_results_table_ = nullptr;
    QPushButton* presence_draw_button_ = nullptr;
    QPushButton* presence_save_button_ = nullptr;
    QPushButton* presence_test_button_ = nullptr;
    QPushButton* presence_delete_button_ = nullptr;
    QLabel* recipe_notice_ = nullptr;
    QPushButton* edit_rule_button_ = nullptr;
    QPushButton* remove_rule_button_ = nullptr;
    QPushButton* test_rule_button_ = nullptr;
    QLabel* vision_result_ = nullptr;
    VisionPreview* vision_preview_ = nullptr;
    TeachingPage* teaching_page_ = nullptr;
    QLabel* vision_assist_status_ = nullptr;
    QLabel* vision_settings_summary_ = nullptr;
    QLabel* production_result_ = nullptr;
    QLabel* diagnostics_camera_ = nullptr;
    QLabel* diagnostics_frame_ = nullptr;
    QLabel* diagnostics_storage_ = nullptr;
    QLabel* diagnostics_vision_ = nullptr;
    QLabel* diagnostics_runtime_ = nullptr;
    CameraPreview* camera_preview_ = nullptr;
    QLabel* camera_status_ = nullptr;
    QComboBox* camera_device_selector_ = nullptr;
    QPushButton* production_navigation_button_ = nullptr;
    bool production_navigation_expanded_ = false;
    QComboBox* engineer_recipe_selector_ = nullptr;
    QComboBox* production_recipe_selector_ = nullptr;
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
    QCheckBox* vision_invert_ = nullptr;
    QSpinBox* background_tolerance_spin_ = nullptr;
    QDoubleSpinBox* contour_area_ = nullptr;
    QSpinBox* max_objects_ = nullptr;
    QCheckBox* object_tracking_lock_ = nullptr;
    enum class PreviewClickMode {
        SelectObject,
        SampleBackground,
        SampleSuggestionTarget,
        SampleSuggestionBackground,
        CalibrateFirstPoint,
        CalibrateSecondPoint,
        CaptureLandmark
    };
    PreviewClickMode preview_click_mode_ = PreviewClickMode::SelectObject;
    QPoint calibration_first_point_;
    QPoint suggestion_target_position_;
    double pending_calibration_length_ = 0.0;
    QString pending_calibration_unit_;
    std::string pending_landmark_profile_;
    std::string pending_landmark_name_;
    vision::Blob pending_landmark_object_;
    QTimer* vision_update_timer_ = nullptr;
    QTimer* camera_retry_timer_ = nullptr;
    QString base_style_sheet_;
    double ui_scale_ = 1.0;
    QLineEdit* barcode_input_ = nullptr;
    QImage latest_camera_image_;
    QImage selected_vision_image_;
    QImage inspected_camera_image_;
    cv::Mat latest_vision_display_;
    vision::VisionPipelineResult latest_vision_result_;
    std::vector<vision::Blob> displayed_blobs_;
    vision::Blob selected_vision_blob_;
    int selected_blob_missed_frames_ = 0;
    bool vision_zoom_to_selection_ = false;
    bool has_selected_vision_blob_ = false;
    bool has_vision_result_ = false;
    bool background_sampled_ = false;
    double background_lab_l_ = 0.0;
    double background_lab_a_ = 0.0;
    double background_lab_b_ = 0.0;
    QComboBox* box_color_selector_ = nullptr;
    QSpinBox* box_fill_opacity_ = nullptr;
    QPushButton* suggest_vision_button_ = nullptr;
    std::string latest_vision_recipe_identity_;
    bool production_frame_frozen_ = false;
    int preview_fps_limit_ = 30;
    quint64 displayed_frames_ = 0;
    double last_preview_render_ms_ = 0;
    double last_inspection_ms_ = 0;
    std::chrono::steady_clock::time_point last_preview_display_{};
    quint64 last_camera_sequence_ = 0;
    qint64 last_camera_timestamp_ns_ = 0;
    std::chrono::steady_clock::time_point last_camera_frame_received_{};
    camera::CameraManager* camera_capture_ = nullptr;
    std::unique_ptr<database::DatabaseManager> database_;
    std::unique_ptr<database::RecipeRepository> recipe_repository_;
    std::unique_ptr<database::UserRepository> user_repository_;
    std::unique_ptr<database::ResultRepository> result_repository_;
    QString database_path_;
    QString legacy_image_directory_;
    QString pass_image_directory_;
    QString reject_image_directory_;
    inspection::RecipeManager recipe_manager_;
    std::vector<inspection::RecipeVersion> recipe_rows_;
};

}  // namespace industrialvision::ui

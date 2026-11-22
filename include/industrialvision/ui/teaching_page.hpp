#pragma once

#include <functional>
#include <memory>

#include <QFutureWatcher>
#include <QImage>
#include <QRect>
#include <QString>
#include <QWidget>

#include "industrialvision/teaching/object_recognizer.hpp"
#include "industrialvision/teaching/object_reference.hpp"
#include "industrialvision/teaching/reference_store.hpp"
#include "industrialvision/teaching/state_recognizer.hpp"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QResizeEvent;
class QSplitter;

namespace industrialvision::ui {

class ImageSelectionCanvas;

// Object library (one object, many reference examples), object states and recognition testing.
// Works entirely from image files; a camera frame provider is optional. Object identity, object state
// and inspection verdicts stay separate: this page never produces PASS/FAIL.
class TeachingPage : public QWidget {
    Q_OBJECT

public:
    using FrameProvider = std::function<QImage()>;

    explicit TeachingPage(FrameProvider frame_provider = {}, QWidget* parent = nullptr);

    void setStorageRoot(const QString& directory);
    void refreshReferences(const QString& select_object_id = {});

    bool loadImageFile(const QString& path);
    void setImage(const QImage& image, const QString& description);
    void freezeCameraFrame();

    // Object library. Every action that deletes data asks for confirmation unless `confirmed` is true.
    bool saveReference();  // creates a NEW object from the current selection
    bool addReferenceExample();
    bool removeReferenceExample(const QString& reference_id, bool confirmed = false);
    bool removeObject(bool confirmed = false);

    // Object states.
    bool addState(const QString& name);
    bool removeSelectedState(bool confirmed = false);
    bool setObjectRoiFromSelection();
    bool addStateExample();
    bool removeStateExample(const QString& example_id, bool confirmed = false);
    bool resetStateRoi(bool confirmed = false);
    bool applyCriteria();
    bool applyFixtureConfig();
    bool setFixtureRoiFromSelection();

    // Starts the (CPU-heavy) matching on a worker thread; the result is shown when it finishes.
    // Invalid input and "teaching image" cases are reported immediately without a worker.
    void testRecognition();
    bool isBusy() const { return busy_; }

    const teaching::ObjectRecognitionResult& lastResult() const { return last_result_; }
    const teaching::StateResult& lastStateResult() const { return last_state_result_; }
    const teaching::FixtureResult& lastFixtureResult() const { return last_fixture_result_; }
    const teaching::ObjectDefinition* currentObject() const { return has_current_ ? &current_ : nullptr; }

signals:
    void recognitionFinished();

private:
    void resizeEvent(QResizeEvent* event) override;
    struct RecognitionOutcome;
    void finishRecognition();
    void buildUi();
    QWidget* buildLibraryTab();
    QWidget* buildStatesTab();
    QWidget* buildCriteriaTab();

    void openImageDialog();
    void setTeachMode(bool enabled);
    void cancelSelection();
    void updateRoiLabel();
    void setReferenceStatus(const QString& text, bool success);
    void setStateStatus(const QString& text, bool success);
    void setRecognitionStatus(const QString& headline, const QString& detail, const QString& color);
    bool fail(QLabel* label, const QString& prefix, const QString& reason);

    void loadSelectedObject();
    void populateObjectViews();
    void populateStateExamples();
    QString selectedStateId() const;
    void clearResults();
    void renderResults();
    bool confirm(const QString& title, const QString& text);
    void showReferenceViewer();
    void showStateExampleViewer();
    void copyDiagnostics();
    void showViewer(const QString& title, const cv::Mat& image, const std::vector<QRect>& solid,
                    const std::vector<QRect>& dashed);

    FrameProvider frame_provider_;
    std::unique_ptr<teaching::ReferenceStore> store_;
    teaching::ObjectDefinition current_;
    bool has_current_ = false;
    QRect pending_object_roi_;  // object ROI chosen for the next state example
    teaching::ObjectRecognitionResult last_result_;
    teaching::StateResult last_state_result_;
    teaching::FixtureResult last_fixture_result_;
    teaching::RecognitionCache recognition_cache_;
    bool has_tested_ = false;
    bool busy_ = false;
    quint64 run_serial_ = 0;      // bumped whenever displayed results become invalid
    quint64 pending_serial_ = 0;  // serial of the recognition currently running
    QFutureWatcher<RecognitionOutcome>* watcher_ = nullptr;
    QString image_description_;

    ImageSelectionCanvas* canvas_ = nullptr;
    QSplitter* workflow_splitter_ = nullptr;
    QLabel* image_label_ = nullptr;
    QLabel* roi_label_ = nullptr;
    QLabel* object_summary_ = nullptr;
    QLabel* reference_status_ = nullptr;
    QLabel* state_status_ = nullptr;
    QLabel* recognition_status_ = nullptr;
    QLabel* recognition_detail_ = nullptr;
    QLabel* state_result_ = nullptr;
    QLabel* state_roi_label_ = nullptr;
    QPushButton* freeze_button_ = nullptr;
    QPushButton* zoom_in_button_ = nullptr;
    QPushButton* zoom_out_button_ = nullptr;
    QPushButton* fit_button_ = nullptr;
    QPushButton* pan_button_ = nullptr;
    QPushButton* teach_button_ = nullptr;
    QPushButton* save_button_ = nullptr;
    QPushButton* test_button_ = nullptr;
    QLineEdit* name_edit_ = nullptr;
    QLineEdit* state_name_edit_ = nullptr;
    QDoubleSpinBox* threshold_spin_ = nullptr;
    QComboBox* reference_selector_ = nullptr;  // object selector (MVP 1 name kept)
    QComboBox* state_selector_ = nullptr;
    QListWidget* reference_list_ = nullptr;
    QListWidget* state_example_list_ = nullptr;
    QCheckBox* diagnostics_check_ = nullptr;
    QDoubleSpinBox* match_threshold_spin_ = nullptr;
    QDoubleSpinBox* ambiguity_margin_spin_ = nullptr;
    QDoubleSpinBox* state_similarity_spin_ = nullptr;
    QDoubleSpinBox* state_separation_spin_ = nullptr;
    QSpinBox* state_margin_spin_ = nullptr;
    QSpinBox* fixture_x_ = nullptr;
    QSpinBox* fixture_y_ = nullptr;
    QSpinBox* fixture_width_ = nullptr;
    QSpinBox* fixture_height_ = nullptr;
    QSpinBox* fixture_tolerance_x_ = nullptr;
    QSpinBox* fixture_tolerance_y_ = nullptr;
};

}  // namespace industrialvision::ui

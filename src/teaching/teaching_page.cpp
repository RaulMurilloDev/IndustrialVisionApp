#include "industrialvision/ui/teaching_page.hpp"

#include <QCheckBox>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSplitter>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <opencv2/core.hpp>

#include "industrialvision/teaching/roi_geometry.hpp"
#include "industrialvision/ui/image_selection_canvas.hpp"

namespace industrialvision::ui {

namespace {

const QString kGreen = QStringLiteral("#3cdc78");
const QString kAmber = QStringLiteral("#ffb020");
const QString kRed = QStringLiteral("#f04444");
const QString kGrey = QStringLiteral("#8fa3b8");
const QString kCyan = QStringLiteral("#00e5ff");
const QString kBlue = QStringLiteral("#4aa3ff");

cv::Mat imageToBgr(const QImage& image) {
    if (image.isNull()) {
        return {};
    }
    const QImage converted = image.convertToFormat(QImage::Format_BGR888);
    return cv::Mat(converted.height(), converted.width(), CV_8UC3, const_cast<uchar*>(converted.constBits()),
                   static_cast<size_t>(converted.bytesPerLine()))
        .clone();
}

QImage bgrToImage(const cv::Mat& bgr) {
    return QImage(bgr.data, bgr.cols, bgr.rows, static_cast<int>(bgr.step), QImage::Format_BGR888).copy();
}

QString rectText(const cv::Rect& rect) {
    return QStringLiteral("x=%1 y=%2 %3×%4").arg(rect.x).arg(rect.y).arg(rect.width).arg(rect.height);
}

QString score(double value) { return QString::number(value, 'f', 3); }

QString countText(int count, const QString& singular, const QString& plural) {
    return QStringLiteral("%1 %2").arg(count).arg(count == 1 ? singular : plural);
}

QPushButton* makeButton(const QString& text, const QString& object_name, QWidget* parent) {
    auto* button = new QPushButton(text, parent);
    button->setObjectName(object_name);
    return button;
}

QDoubleSpinBox* makeSpin(double minimum, double maximum, double step, int decimals, double value,
                         const QString& object_name, QWidget* parent) {
    auto* spin = new QDoubleSpinBox(parent);
    spin->setObjectName(object_name);
    spin->setRange(minimum, maximum);
    spin->setSingleStep(step);
    spin->setDecimals(decimals);
    spin->setValue(value);
    return spin;
}

}  // namespace

struct TeachingPage::RecognitionOutcome {
    teaching::ObjectRecognitionResult object;
    teaching::StateResult state;
    teaching::FixtureResult fixture;
};

TeachingPage::TeachingPage(FrameProvider frame_provider, QWidget* parent)
    : QWidget(parent), frame_provider_(std::move(frame_provider)) {
    setObjectName("teachingPage");
    watcher_ = new QFutureWatcher<RecognitionOutcome>(this);
    connect(watcher_, &QFutureWatcherBase::finished, this, &TeachingPage::finishRecognition);
    buildUi();
}

void TeachingPage::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (workflow_splitter_) {
        workflow_splitter_->setOrientation(
            event->size().width() < 760 ? Qt::Vertical : Qt::Horizontal);
    }
}

void TeachingPage::buildUi() {
    auto* page_layout = new QHBoxLayout(this);
    page_layout->setContentsMargins(0, 0, 0, 0);
    page_layout->setSpacing(0);
    workflow_splitter_ = new QSplitter(Qt::Horizontal, this);
    workflow_splitter_->setObjectName("teachWorkflowSplitter");
    workflow_splitter_->setChildrenCollapsible(false);

    // Left: image and manual ROI selection.
    auto* left = new QVBoxLayout();
    auto* source_row = new QHBoxLayout();
    freeze_button_ = makeButton(tr("Freeze Camera Frame"), "teachFreezeButton", this);
    freeze_button_->setToolTip(tr("Copy the latest live camera frame. Not required when working from image files."));
    auto* open_button = makeButton(tr("Open Image…"), "teachOpenImageButton", this);
    image_label_ = new QLabel(tr("No image loaded."), this);
    image_label_->setObjectName("teachImageLabel");
    source_row->addWidget(freeze_button_);
    source_row->addWidget(open_button);
    source_row->addWidget(image_label_, 1);
    left->addLayout(source_row);

    auto* zoom_row = new QHBoxLayout();
    zoom_in_button_ = makeButton(tr("Zoom +"), "teachZoomInButton", this);
    zoom_out_button_ = makeButton(tr("Zoom -"), "teachZoomOutButton", this);
    fit_button_ = makeButton(tr("Fit"), "teachZoomFitButton", this);
    pan_button_ = makeButton(tr("Hand"), "teachPanButton", this);
    pan_button_->setCheckable(true);
    zoom_in_button_->setToolTip(tr("Zoom in (Ctrl + mouse wheel)"));
    zoom_out_button_->setToolTip(tr("Zoom out (Ctrl + mouse wheel)"));
    pan_button_->setToolTip(tr("Click to toggle Hand. Hold the mouse wheel and drag to pan temporarily."));
    const auto zoom_icon = [](bool plus) {
        QPixmap pixmap(18, 18);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#dce6ef"), 1.5));
        painter.drawEllipse(QRectF(2, 2, 10, 10));
        painter.drawLine(QPointF(10.5, 10.5), QPointF(16, 16));
        painter.drawLine(QPointF(4.5, 7), QPointF(9.5, 7));
        if (plus) {
            painter.drawLine(QPointF(7, 4.5), QPointF(7, 9.5));
        }
        return QIcon(pixmap);
    };
    zoom_in_button_->setIcon(zoom_icon(true));
    zoom_out_button_->setIcon(zoom_icon(false));
    zoom_row->addWidget(zoom_in_button_);
    zoom_row->addWidget(zoom_out_button_);
    zoom_row->addWidget(fit_button_);
    zoom_row->addWidget(pan_button_);
    zoom_row->addStretch(1);
    left->addLayout(zoom_row);

    canvas_ = new ImageSelectionCanvas(this);
    canvas_->setObjectName("teachCanvas");
    canvas_->setMinimumSize(360, 240);
    canvas_->setNavigationEnabled(true);
    left->addWidget(canvas_, 1);

    auto* teach_row = new QHBoxLayout();
    teach_button_ = makeButton(tr("Draw Object ROI"), "teachModeButton", this);
    teach_button_->setCheckable(true);
    teach_button_->setToolTip(tr("Drag on the image to draw a rectangle; drag its edges or body to adjust it."));
    auto* cancel_button = makeButton(tr("Cancel Selection"), "teachCancelButton", this);
    teach_row->addWidget(teach_button_);
    teach_row->addWidget(cancel_button);
    teach_row->addStretch(1);
    left->addLayout(teach_row);
    roi_label_ = new QLabel(this);
    roi_label_->setObjectName("teachRoiLabel");
    roi_label_->setWordWrap(true);
    left->addWidget(roi_label_);
    auto* left_widget = new QWidget(this);
    left_widget->setLayout(left);
    workflow_splitter_->addWidget(left_widget);

    // Right: object selection, test results and editing tabs.
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("teachControlsScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setMinimumSize(0, 0);
    scroll->setSizeAdjustPolicy(QAbstractScrollArea::AdjustIgnored);
    scroll->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    auto* panel = new QWidget(scroll);
    auto* column = new QVBoxLayout(panel);
    scroll->setWidget(panel);
    workflow_splitter_->addWidget(scroll);
    workflow_splitter_->setStretchFactor(0, 7);
    workflow_splitter_->setStretchFactor(1, 3);
    workflow_splitter_->setSizes({700, 300});
    page_layout->addWidget(workflow_splitter_);

    auto* object_row = new QHBoxLayout();
    reference_selector_ = new QComboBox(panel);
    reference_selector_->setObjectName("teachReferenceSelector");
    reference_selector_->setMinimumContentsLength(14);
    auto* refresh_button = makeButton(tr("Reload"), "teachRefreshButton", panel);
    auto* delete_object_button = makeButton(tr("Delete Object…"), "teachDeleteObjectButton", panel);
    delete_object_button->setToolTip(tr("Permanently delete the selected object and all of its reference/state files."));
    object_row->addWidget(new QLabel(tr("Object"), panel));
    object_row->addWidget(reference_selector_, 1);
    object_row->addWidget(refresh_button);
    object_row->addWidget(delete_object_button);
    column->addLayout(object_row);
    object_summary_ = new QLabel(panel);
    object_summary_->setObjectName("teachObjectSummary");
    object_summary_->setWordWrap(true);
    column->addWidget(object_summary_);

    auto* test_row = new QHBoxLayout();
    test_button_ = makeButton(tr("Test Recognition"), "teachTestButton", panel);
    test_button_->setToolTip(tr("Locate the selected object in the image shown, then evaluate its state."));
    diagnostics_check_ = new QCheckBox(tr("Show diagnostics"), panel);
    diagnostics_check_->setObjectName("teachShowDiagnostics");
    test_row->addWidget(test_button_);
    test_row->addWidget(diagnostics_check_);
    auto* copy_button = makeButton(tr("Copy Diagnostics"), "teachCopyDiagnosticsButton", panel);
    test_row->addWidget(copy_button);
    test_row->addStretch(1);
    column->addLayout(test_row);
    recognition_status_ = new QLabel(panel);
    recognition_status_->setObjectName("teachRecognitionStatus");
    recognition_detail_ = new QLabel(panel);
    recognition_detail_->setObjectName("teachRecognitionDetail");
    recognition_detail_->setWordWrap(true);
    state_result_ = new QLabel(panel);
    state_result_->setObjectName("teachStateResult");
    state_result_->setWordWrap(true);
    column->addWidget(recognition_status_);
    column->addWidget(recognition_detail_);
    column->addWidget(state_result_);
    reference_status_ = new QLabel(panel);
    reference_status_->setObjectName("teachReferenceStatus");
    reference_status_->setWordWrap(true);
    column->addWidget(reference_status_);

    auto* tabs = new QTabWidget(panel);
    tabs->setObjectName("teachWorkflowTabs");
    tabs->addTab(buildLibraryTab(), tr("Object Library"));
    tabs->addTab(buildStatesTab(), tr("Object States"));
    tabs->addTab(buildCriteriaTab(), tr("Criteria"));
    column->addWidget(tabs, 1);

    setReferenceStatus(tr("No reference saved in this session."), false);
    clearResults();
    updateRoiLabel();
    populateObjectViews();

    connect(freeze_button_, &QPushButton::clicked, this, &TeachingPage::freezeCameraFrame);
    connect(open_button, &QPushButton::clicked, this, &TeachingPage::openImageDialog);
    connect(teach_button_, &QPushButton::toggled, this, &TeachingPage::setTeachMode);
    connect(cancel_button, &QPushButton::clicked, this, &TeachingPage::cancelSelection);
    connect(zoom_in_button_, &QPushButton::clicked, canvas_, &ImageSelectionCanvas::zoomIn);
    connect(zoom_out_button_, &QPushButton::clicked, canvas_, &ImageSelectionCanvas::zoomOut);
    connect(fit_button_, &QPushButton::clicked, canvas_, &ImageSelectionCanvas::fitImage);
    connect(pan_button_, &QPushButton::toggled, canvas_, &ImageSelectionCanvas::setPanMode);
    connect(refresh_button, &QPushButton::clicked, this, [this] { refreshReferences(); });
    connect(delete_object_button, &QPushButton::clicked, this, [this] { removeObject(); });
    connect(test_button_, &QPushButton::clicked, this, [this] { testRecognition(); });
    connect(copy_button, &QPushButton::clicked, this, &TeachingPage::copyDiagnostics);
    connect(diagnostics_check_, &QCheckBox::toggled, this, [this] { renderResults(); });
    connect(reference_selector_, &QComboBox::currentIndexChanged, this, [this] { loadSelectedObject(); });
    connect(canvas_, &ImageSelectionCanvas::selectionChanged, this, [this] { updateRoiLabel(); });
}

QWidget* TeachingPage::buildLibraryTab() {
    auto* tab = new QWidget(this);
    auto* layout = new QVBoxLayout(tab);

    name_edit_ = new QLineEdit(tab);
    name_edit_->setObjectName("teachObjectName");
    name_edit_->setPlaceholderText(tr("New object name, e.g. CPA_Type_A"));
    name_edit_->setMaxLength(teaching::kMaximumObjectNameLength);
    threshold_spin_ = makeSpin(0.10, 0.99, 0.01, 2, teaching::RecognitionConfig{}.match_threshold, "teachThreshold", tab);
    threshold_spin_->setToolTip(
        tr("Provisional raw TM_CCOEFF_NORMED correlation threshold (not a probability). Stored with a new object."));
    save_button_ = makeButton(tr("Save as New Object"), "teachSaveButton", tab);
    save_button_->setToolTip(tr("Creates a new object whose first reference example is the selected rectangle."));
    layout->addWidget(name_edit_);
    auto* new_row = new QHBoxLayout();
    new_row->addWidget(new QLabel(tr("Threshold (provisional)"), tab));
    new_row->addWidget(threshold_spin_);
    new_row->addStretch(1);
    new_row->addWidget(save_button_);
    layout->addLayout(new_row);

    auto* add_button = makeButton(tr("Add Reference Example to Selected Object"), "teachAddReferenceButton", tab);
    add_button->setToolTip(tr("Teach Object, draw the object, then add it as another example of the selected object."));
    layout->addWidget(add_button);

    layout->addWidget(new QLabel(tr("Reference examples of the selected object"), tab));
    reference_list_ = new QListWidget(tab);
    reference_list_->setObjectName("teachReferenceList");
    reference_list_->setMinimumHeight(90);
    layout->addWidget(reference_list_, 1);
    auto* actions = new QHBoxLayout();
    auto* view_button = makeButton(tr("View…"), "teachViewReferenceButton", tab);
    auto* delete_button = makeButton(tr("Delete…"), "teachDeleteReferenceButton", tab);
    actions->addWidget(view_button);
    actions->addWidget(delete_button);
    actions->addStretch(1);
    layout->addLayout(actions);

    connect(save_button_, &QPushButton::clicked, this, [this] { saveReference(); });
    connect(add_button, &QPushButton::clicked, this, [this] { addReferenceExample(); });
    connect(view_button, &QPushButton::clicked, this, [this] { showReferenceViewer(); });
    connect(delete_button, &QPushButton::clicked, this, [this] {
        const QListWidgetItem* item = reference_list_->currentItem();
        if (!item) {
            fail(reference_status_, tr("NOT DELETED"), tr("select a reference example in the list first."));
            return;
        }
        removeReferenceExample(item->data(Qt::UserRole).toString());
    });
    return tab;
}

QWidget* TeachingPage::buildStatesTab() {
    auto* tab = new QWidget(this);
    auto* layout = new QVBoxLayout(tab);

    auto* hint = new QLabel(
        tr("States are physical conditions (e.g. OPEN, CLOSED), not inspection verdicts. 1) Add states. "
           "2) Teach Object: draw the object ROI and click “Set Object ROI”. 3) Adjust the State ROI rectangle "
           "around the feature that changes, including any part extending outside the object, pick the state, then “Add State Example”. Draw the object ROI the "
           "same way every time."),
        tab);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto* state_row = new QHBoxLayout();
    state_selector_ = new QComboBox(tab);
    state_selector_->setObjectName("teachStateSelector");
    auto* remove_state_button = makeButton(tr("Remove State…"), "teachRemoveStateButton", tab);
    state_row->addWidget(new QLabel(tr("State"), tab));
    state_row->addWidget(state_selector_, 1);
    state_row->addWidget(remove_state_button);
    layout->addLayout(state_row);

    auto* add_row = new QHBoxLayout();
    state_name_edit_ = new QLineEdit(tab);
    state_name_edit_->setObjectName("teachStateName");
    state_name_edit_->setPlaceholderText(tr("New state name, e.g. OPEN"));
    state_name_edit_->setMaxLength(teaching::kMaximumObjectNameLength);
    auto* add_state_button = makeButton(tr("Add State"), "teachAddStateButton", tab);
    add_row->addWidget(state_name_edit_, 1);
    add_row->addWidget(add_state_button);
    layout->addLayout(add_row);

    state_roi_label_ = new QLabel(tab);
    state_roi_label_->setObjectName("teachStateRoiLabel");
    state_roi_label_->setWordWrap(true);
    layout->addWidget(state_roi_label_);

    auto* fixture_title = new QLabel(tr("Fixture search window (fixed candidate size)"), tab);
    fixture_title->setObjectName("fixtureSearchTitle");
    layout->addWidget(fixture_title);
    auto* fixture_grid = new QGridLayout();
    fixture_x_ = new QSpinBox(tab);
    fixture_x_->setObjectName("fixtureExpectedX");
    fixture_x_->setRange(-100000, 100000);
    fixture_y_ = new QSpinBox(tab);
    fixture_y_->setObjectName("fixtureExpectedY");
    fixture_y_->setRange(-100000, 100000);
    fixture_width_ = new QSpinBox(tab);
    fixture_width_->setObjectName("fixtureExpectedWidth");
    fixture_width_->setRange(1, 100000);
    fixture_height_ = new QSpinBox(tab);
    fixture_height_->setObjectName("fixtureExpectedHeight");
    fixture_height_->setRange(1, 100000);
    fixture_tolerance_x_ = new QSpinBox(tab);
    fixture_tolerance_x_->setObjectName("fixtureToleranceX");
    fixture_tolerance_x_->setRange(0, 10000);
    fixture_tolerance_y_ = new QSpinBox(tab);
    fixture_tolerance_y_->setObjectName("fixtureToleranceY");
    fixture_tolerance_y_->setRange(0, 10000);
    fixture_grid->addWidget(new QLabel(tr("X"), tab), 0, 0);
    fixture_grid->addWidget(fixture_x_, 0, 1);
    fixture_grid->addWidget(new QLabel(tr("Y"), tab), 0, 2);
    fixture_grid->addWidget(fixture_y_, 0, 3);
    fixture_grid->addWidget(new QLabel(tr("Width"), tab), 1, 0);
    fixture_grid->addWidget(fixture_width_, 1, 1);
    fixture_grid->addWidget(new QLabel(tr("Height"), tab), 1, 2);
    fixture_grid->addWidget(fixture_height_, 1, 3);
    fixture_grid->addWidget(new QLabel(tr("Tolerance X"), tab), 2, 0);
    fixture_grid->addWidget(fixture_tolerance_x_, 2, 1);
    fixture_grid->addWidget(new QLabel(tr("Tolerance Y"), tab), 2, 2);
    fixture_grid->addWidget(fixture_tolerance_y_, 2, 3);
    layout->addLayout(fixture_grid);
    auto* fixture_row = new QHBoxLayout();
    auto* fixture_from_selection =
        makeButton(tr("Use Selected ROI as Fixture"), "teachFixtureFromSelectionButton", tab);
    auto* apply_fixture =
        makeButton(tr("Enable Fixture Search"), "teachApplyFixtureButton", tab);
    fixture_row->addWidget(fixture_from_selection);
    fixture_row->addWidget(apply_fixture);
    layout->addLayout(fixture_row);

    auto* roi_row = new QHBoxLayout();
    auto* set_object_roi_button = makeButton(tr("1. Set Object ROI"), "teachSetObjectRoiButton", tab);
    set_object_roi_button->setToolTip(tr("Use the current rectangle as the object ROI for the next state example."));
    auto* add_example_button = makeButton(tr("2. Add State Example"), "teachAddStateExampleButton", tab);
    add_example_button->setToolTip(tr("Save the current rectangle (the State ROI) as an example of the chosen state."));
    roi_row->addWidget(set_object_roi_button);
    roi_row->addWidget(add_example_button);
    layout->addLayout(roi_row);
    auto* reset_button = makeButton(tr("Reset State ROI…"), "teachResetStateRoiButton", tab);
    reset_button->setToolTip(tr("Deletes every state example so a different State ROI can be defined."));
    layout->addWidget(reset_button);

    state_status_ = new QLabel(tab);
    state_status_->setObjectName("teachStateStatus");
    state_status_->setWordWrap(true);
    layout->addWidget(state_status_);

    layout->addWidget(new QLabel(tr("Examples of the selected state"), tab));
    state_example_list_ = new QListWidget(tab);
    state_example_list_->setObjectName("teachStateExampleList");
    state_example_list_->setMinimumHeight(80);
    layout->addWidget(state_example_list_, 1);
    auto* actions = new QHBoxLayout();
    auto* view_button = makeButton(tr("View…"), "teachViewStateExampleButton", tab);
    auto* delete_button = makeButton(tr("Delete…"), "teachDeleteStateExampleButton", tab);
    actions->addWidget(view_button);
    actions->addWidget(delete_button);
    actions->addStretch(1);
    layout->addLayout(actions);

    connect(state_selector_, &QComboBox::currentIndexChanged, this, [this] { populateStateExamples(); });
    connect(add_state_button, &QPushButton::clicked, this, [this] {
        if (addState(state_name_edit_->text())) {
            state_name_edit_->clear();
        }
    });
    connect(remove_state_button, &QPushButton::clicked, this, [this] { removeSelectedState(); });
    connect(set_object_roi_button, &QPushButton::clicked, this, [this] { setObjectRoiFromSelection(); });
    connect(add_example_button, &QPushButton::clicked, this, [this] { addStateExample(); });
    connect(reset_button, &QPushButton::clicked, this, [this] { resetStateRoi(); });
    connect(fixture_from_selection, &QPushButton::clicked, this,
            [this] { setFixtureRoiFromSelection(); });
    connect(apply_fixture, &QPushButton::clicked, this,
            [this] { applyFixtureConfig(); });
    connect(view_button, &QPushButton::clicked, this, [this] { showStateExampleViewer(); });
    connect(delete_button, &QPushButton::clicked, this, [this] {
        const QListWidgetItem* item = state_example_list_->currentItem();
        if (!item) {
            fail(state_status_, tr("NOT DELETED"), tr("select a state example in the list first."));
            return;
        }
        removeStateExample(item->data(Qt::UserRole).toString());
    });
    return tab;
}

QWidget* TeachingPage::buildCriteriaTab() {
    auto* tab = new QWidget(this);
    auto* layout = new QVBoxLayout(tab);
    auto* note = new QLabel(
        tr("All values are PROVISIONAL raw correlation criteria for the selected object, not probabilities and "
           "not validated for production."),
        tab);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* form = new QFormLayout();
    const teaching::RecognitionConfig defaults;
    const teaching::StateConfig state_defaults;
    match_threshold_spin_ = makeSpin(0.10, 0.99, 0.01, 2, defaults.match_threshold, "teachMatchThreshold", tab);
    ambiguity_margin_spin_ = makeSpin(0.0, 0.5, 0.01, 2, defaults.ambiguity_margin, "teachAmbiguityMargin", tab);
    state_similarity_spin_ =
        makeSpin(0.10, 0.99, 0.01, 2, state_defaults.min_similarity, "teachStateMinSimilarity", tab);
    state_separation_spin_ =
        makeSpin(0.0, 0.9, 0.01, 2, state_defaults.min_separation, "teachStateMinSeparation", tab);
    state_margin_spin_ = new QSpinBox(tab);
    state_margin_spin_->setObjectName("teachStateMargin");
    state_margin_spin_->setRange(0, 200);
    state_margin_spin_->setSuffix(tr(" px"));
    state_margin_spin_->setValue(state_defaults.search_margin_px);
    form->addRow(tr("Object match threshold"), match_threshold_spin_);
    form->addRow(tr("Object ambiguity margin"), ambiguity_margin_spin_);
    form->addRow(tr("State minimum similarity"), state_similarity_spin_);
    form->addRow(tr("State minimum separation"), state_separation_spin_);
    form->addRow(tr("State alignment tolerance (±)"), state_margin_spin_);
    layout->addLayout(form);
    auto* apply_button = makeButton(tr("Apply to Selected Object"), "teachApplyCriteriaButton", tab);
    layout->addWidget(apply_button);
    layout->addStretch(1);
    connect(apply_button, &QPushButton::clicked, this, [this] { applyCriteria(); });
    return tab;
}

void TeachingPage::setStorageRoot(const QString& directory) {
    store_ = std::make_unique<teaching::ReferenceStore>(directory);
    refreshReferences();
}

void TeachingPage::refreshReferences(const QString& select_object_id) {
    const QString previous =
        select_object_id.isEmpty() ? reference_selector_->currentData().toString() : select_object_id;
    QStringList problems;
    {
        const QSignalBlocker blocker(reference_selector_);
        reference_selector_->clear();
        if (store_) {
            const teaching::ObjectListing listing = store_->list();
            for (const teaching::ObjectSummary& summary : listing.objects) {
                reference_selector_->addItem(summary.name, summary.id);
            }
            problems = listing.problems;
        }
        const int index = reference_selector_->findData(previous);
        if (index >= 0) {
            reference_selector_->setCurrentIndex(index);
        }
    }
    loadSelectedObject();
    if (!problems.isEmpty()) {
        reference_status_->setText(tr("%1 invalid object folder(s) ignored: %2")
                                       .arg(problems.size())
                                       .arg(problems.join(QStringLiteral("; "))));
        reference_status_->setStyleSheet(QStringLiteral("color: %1;").arg(kAmber));
    }
}

void TeachingPage::loadSelectedObject() {
    has_current_ = false;
    current_ = {};
    pending_object_roi_ = QRect();
    const QString id = reference_selector_->currentData().toString();
    if (store_ && !id.isEmpty()) {
        teaching::ObjectLoad loaded = store_->load(id);
        if (loaded.ok) {
            current_ = std::move(loaded.definition);
            has_current_ = true;
        } else {
            fail(reference_status_, tr("CANNOT LOAD OBJECT"), loaded.error);
        }
    }
    canvas_->clearMarkers();
    clearResults();
    populateObjectViews();
    updateRoiLabel();
}

void TeachingPage::populateObjectViews() {
    reference_list_->clear();
    QString previous_state = selectedStateId();
    {
        const QSignalBlocker blocker(state_selector_);
        state_selector_->clear();
        if (has_current_) {
            for (const teaching::ObjectState& state : current_.states) {
                state_selector_->addItem(state.name, state.id);
            }
            const int index = state_selector_->findData(previous_state);
            if (index >= 0) {
                state_selector_->setCurrentIndex(index);
            }
        }
    }
    if (!has_current_) {
        object_summary_->setText(tr("No object selected. Save a reference first or choose a saved object."));
        state_roi_label_->setText(QString());
        state_example_list_->clear();
        return;
    }
    for (const teaching::ReferenceExample& reference : current_.references) {
        auto* item = new QListWidgetItem(
            tr("%1 — object ROI %2×%3 at (%4, %5) — source %6×%7")
                .arg(reference.label)
                .arg(reference.roi.width)
                .arg(reference.roi.height)
                .arg(reference.roi.x)
                .arg(reference.roi.y)
                .arg(reference.source_size.width)
                .arg(reference.source_size.height),
            reference_list_);
        item->setData(Qt::UserRole, reference.id);
    }
    QString summary = tr("%1 — %2").arg(current_.name, countText(static_cast<int>(current_.references.size()),
                                                                  tr("reference example"), tr("reference examples")));
    if (!current_.states.empty()) {
        QStringList names;
        for (const teaching::ObjectState& state : current_.states) {
            names << state.name;
        }
        summary += tr(" • %1 (%2) • %3")
                       .arg(countText(static_cast<int>(current_.states.size()), tr("state"), tr("states")),
                            names.join(QStringLiteral(", ")),
                            countText(teaching::stateExampleCount(current_), tr("state example"), tr("state examples")));
    }
    object_summary_->setText(summary);
    state_roi_label_->setText(
        current_.has_state_roi
            ? tr("State ROI: %1×%2 px at (+%3, +%4) from the object ROI's top-left corner (translation only).")
                  .arg(current_.state_roi.width)
                  .arg(current_.state_roi.height)
                  .arg(current_.state_roi.x)
                  .arg(current_.state_roi.y)
            : tr("State ROI: not defined yet — the first state example defines it."));
    match_threshold_spin_->setValue(current_.recognition.match_threshold);
    ambiguity_margin_spin_->setValue(current_.recognition.ambiguity_margin);
    state_similarity_spin_->setValue(current_.state.min_similarity);
    state_separation_spin_->setValue(current_.state.min_separation);
    state_margin_spin_->setValue(current_.state.search_margin_px);
    if (current_.fixture.enabled) {
        fixture_x_->setValue(current_.fixture.expected_roi.x);
        fixture_y_->setValue(current_.fixture.expected_roi.y);
        fixture_width_->setValue(current_.fixture.expected_roi.width);
        fixture_height_->setValue(current_.fixture.expected_roi.height);
        fixture_tolerance_x_->setValue(current_.fixture.tolerance_x);
        fixture_tolerance_y_->setValue(current_.fixture.tolerance_y);
        const int state_index =
            state_selector_->findData(current_.fixture.required_state_id);
        if (state_index >= 0) {
            state_selector_->setCurrentIndex(state_index);
        }
    }
    populateStateExamples();
}

void TeachingPage::populateStateExamples() {
    state_example_list_->clear();
    if (!has_current_) {
        return;
    }
    const teaching::ObjectState* state = teaching::findState(current_, selectedStateId());
    if (!state) {
        return;
    }
    for (const teaching::StateExample& example : state->examples) {
        auto* item = new QListWidgetItem(tr("%1 — State ROI %2×%3 — source %4×%5")
                                             .arg(example.label)
                                             .arg(example.state_roi.width)
                                             .arg(example.state_roi.height)
                                             .arg(example.source_size.width)
                                             .arg(example.source_size.height),
                                         state_example_list_);
        item->setData(Qt::UserRole, example.id);
    }
}

QString TeachingPage::selectedStateId() const {
    return state_selector_ ? state_selector_->currentData().toString() : QString();
}

bool TeachingPage::loadImageFile(const QString& path) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (image.isNull()) {
        image_label_->setText(tr("Cannot read image: %1").arg(reader.errorString()));
        return false;
    }
    setImage(image, QFileInfo(path).fileName());
    return true;
}

void TeachingPage::setImage(const QImage& image, const QString& description) {
    canvas_->setImage(image);
    pending_object_roi_ = QRect();
    image_description_ = description;
    image_label_->setText(tr("%1 — %2×%3 px").arg(description).arg(image.width()).arg(image.height()));
    clearResults();
    setRecognitionStatus(tr("RECOGNITION NOT TESTED"), tr("Click Test Recognition to search this image."), kGrey);
    updateRoiLabel();
}

void TeachingPage::freezeCameraFrame() {
    const QImage frame = frame_provider_ ? frame_provider_() : QImage();
    if (frame.isNull()) {
        image_label_->setText(tr("No camera frame available. Open an image file instead."));
        return;
    }
    setImage(frame.copy(), tr("Frozen camera frame"));
}

void TeachingPage::openImageDialog() {
    QFileDialog dialog(this);
    dialog.setObjectName("teachImageFileDialog");
    dialog.setWindowTitle(tr("Open Image"));
    dialog.setNameFilter(QStringLiteral("Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff)"));
    dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setAcceptMode(QFileDialog::AcceptOpen);
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty()) {
        loadImageFile(dialog.selectedFiles().front());
    }
}

void TeachingPage::setTeachMode(bool enabled) {
    canvas_->setTeachMode(enabled);
    pending_object_roi_ = QRect();
    if (enabled) {
        clearResults();
        setRecognitionStatus(tr("RECOGNITION NOT TESTED"), tr("Teaching: draw a rectangle around the object."), kGrey);
    }
    updateRoiLabel();
}

void TeachingPage::cancelSelection() {
    pending_object_roi_ = QRect();
    canvas_->clearMarkers();
    canvas_->clearSelection();
    updateRoiLabel();
}

void TeachingPage::updateRoiLabel() {
    if (!roi_label_) {
        return;
    }
    if (canvas_->image().isNull()) {
        roi_label_->setText(tr("ROI: —"));
        return;
    }
    if (!canvas_->teachMode()) {
        roi_label_->setText(tr("ROI: teach mode is off."));
        return;
    }
    QString text;
    const QRect selection = canvas_->selection();
    if (selection.isEmpty()) {
        text = tr("ROI: drag on the image to select the object.");
    } else {
        const auto validation = teaching::validateRoi(selection, canvas_->image().size());
        text = tr("ROI (original image pixels): x=%1 y=%2 %3×%4 — %5")
                   .arg(selection.x())
                   .arg(selection.y())
                   .arg(selection.width())
                   .arg(selection.height())
                   .arg(teaching::describeRoiValidation(validation));
    }
    if (!pending_object_roi_.isEmpty()) {
        text += tr("\nObject ROI for the next state example: x=%1 y=%2 %3×%4 (the rectangle is now the State ROI).")
                    .arg(pending_object_roi_.x())
                    .arg(pending_object_roi_.y())
                    .arg(pending_object_roi_.width())
                    .arg(pending_object_roi_.height());
    }
    roi_label_->setText(text);
}

void TeachingPage::setReferenceStatus(const QString& text, bool success) {
    reference_status_->setText(text);
    reference_status_->setStyleSheet(
        QStringLiteral("color: %1; font-weight: %2;").arg(success ? kGreen : kGrey).arg(success ? "bold" : "normal"));
}

void TeachingPage::setStateStatus(const QString& text, bool success) {
    state_status_->setText(text);
    state_status_->setStyleSheet(
        QStringLiteral("color: %1; font-weight: %2;").arg(success ? kGreen : kGrey).arg(success ? "bold" : "normal"));
}

void TeachingPage::setRecognitionStatus(const QString& headline, const QString& detail, const QString& color) {
    recognition_status_->setText(headline);
    recognition_status_->setStyleSheet(QStringLiteral("color: %1; font-weight: bold;").arg(color));
    recognition_detail_->setText(detail);
}

bool TeachingPage::fail(QLabel* label, const QString& prefix, const QString& reason) {
    label->setText(tr("%1 — %2").arg(prefix, reason));
    label->setStyleSheet(QStringLiteral("color: %1; font-weight: bold;").arg(kRed));
    return false;
}

bool TeachingPage::confirm(const QString& title, const QString& text) {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Yes | QMessageBox::No, this);
    box.setObjectName("teachConfirmDialog");
    box.setDefaultButton(QMessageBox::No);
    return box.exec() == QMessageBox::Yes;
}

bool TeachingPage::saveReference() {
    const QString prefix = tr("REFERENCE NOT SAVED");
    if (!store_) {
        return fail(reference_status_, prefix, tr("reference storage is unavailable."));
    }
    if (canvas_->image().isNull()) {
        return fail(reference_status_, prefix, tr("no image is loaded."));
    }
    if (!canvas_->teachMode()) {
        return fail(reference_status_, prefix, tr("activate Teach Object and draw a rectangle first."));
    }
    teaching::RecognitionConfig config;
    config.match_threshold = threshold_spin_->value();
    const teaching::ReferenceDraftResult draft =
        teaching::makeReferenceDraft(imageToBgr(canvas_->image()), canvas_->selection(), config);
    if (!draft.ok) {
        return fail(reference_status_, prefix, draft.error);
    }
    const QString name = name_edit_->text();
    const teaching::StoreResult stored = store_->createObject(name, draft.draft, config);
    if (!stored.ok) {
        return fail(reference_status_, prefix, stored.error);
    }
    refreshReferences(stored.id);
    setReferenceStatus(
        tr("REFERENCE SAVED — '%1' (%2×%3 px template) stored in %4. Recognition has NOT been verified yet.")
            .arg(name)
            .arg(draft.draft.crop.cols)
            .arg(draft.draft.crop.rows)
            .arg(QDir::toNativeSeparators(store_->directoryFor(stored.id))),
        true);
    teach_button_->setChecked(false);
    name_edit_->clear();
    return true;
}

bool TeachingPage::addReferenceExample() {
    const QString prefix = tr("REFERENCE NOT SAVED");
    if (!store_ || !has_current_) {
        return fail(reference_status_, prefix, tr("select an object first (or save a new object)."));
    }
    if (canvas_->image().isNull()) {
        return fail(reference_status_, prefix, tr("no image is loaded."));
    }
    if (!canvas_->teachMode()) {
        return fail(reference_status_, prefix, tr("activate Teach Object and draw a rectangle first."));
    }
    const teaching::ReferenceDraftResult draft =
        teaching::makeReferenceDraft(imageToBgr(canvas_->image()), canvas_->selection(), current_.recognition);
    if (!draft.ok) {
        return fail(reference_status_, prefix, draft.error);
    }
    const QString object_id = current_.id;
    const teaching::StoreResult stored = store_->addReference(object_id, draft.draft);
    if (!stored.ok) {
        return fail(reference_status_, prefix, stored.error);
    }
    refreshReferences(object_id);
    QString label;
    int count = 0;
    if (has_current_) {
        count = static_cast<int>(current_.references.size());
        for (const teaching::ReferenceExample& reference : current_.references) {
            if (reference.id == stored.id) {
                label = reference.label;
            }
        }
    }
    setReferenceStatus(tr("REFERENCE SAVED — %1 added to '%2' (%3). Recognition has NOT been verified yet.")
                           .arg(label, current_.name,
                                countText(count, tr("reference example"), tr("reference examples"))),
                       true);
    teach_button_->setChecked(false);
    return true;
}

bool TeachingPage::removeReferenceExample(const QString& reference_id, bool confirmed) {
    const QString prefix = tr("NOT DELETED");
    if (!store_ || !has_current_) {
        return fail(reference_status_, prefix, tr("select an object first."));
    }
    QString label;
    for (const teaching::ReferenceExample& reference : current_.references) {
        if (reference.id == reference_id) {
            label = reference.label;
        }
    }
    if (label.isEmpty()) {
        return fail(reference_status_, prefix, tr("reference example not found."));
    }
    if (!confirmed && !confirm(tr("Delete reference example"),
                               tr("Delete %1 from '%2'? Its images are removed from disk. The object itself is kept.")
                                   .arg(label, current_.name))) {
        return false;
    }
    const QString object_id = current_.id;
    const teaching::StoreResult removed = store_->removeReference(object_id, reference_id);
    if (!removed.ok) {
        return fail(reference_status_, prefix, removed.error);
    }
    refreshReferences(object_id);
    setReferenceStatus(tr("%1 deleted. '%2' now has %3.")
                           .arg(label, current_.name,
                                countText(static_cast<int>(current_.references.size()), tr("reference example"),
                                          tr("reference examples"))),
                       false);
    return true;
}

bool TeachingPage::removeObject(bool confirmed) {
    if (!store_ || !has_current_) {
        return fail(reference_status_, tr("NOT DELETED"), tr("select an object first."));
    }
    if (!confirmed &&
        !confirm(tr("Delete object"),
                 tr("Permanently delete '%1' and every reference and state example belonging to it?")
                     .arg(current_.name))) {
        return false;
    }
    const QString object_id = current_.id;
    const QString object_name = current_.name;
    const teaching::StoreResult removed = store_->removeObject(object_id);
    if (!removed.ok) {
        return fail(reference_status_, tr("NOT DELETED"), removed.error);
    }
    refreshReferences();
    setReferenceStatus(tr("Object '%1' deleted from the object library.").arg(object_name), false);
    setStateStatus(tr("No object selected."), false);
    return true;
}

void TeachingPage::copyDiagnostics() {
    QString text;
    if (has_current_) {
        text += tr("Object: %1\n").arg(current_.name);
        text += tr("Object id: %1\n").arg(current_.id);
        text += tr("Reference examples: %1\n").arg(current_.references.size());
        text += tr("States: %1\n").arg(current_.states.size());
        text += tr("State examples: %1\n").arg(teaching::stateExampleCount(current_));
        text += tr("State ROI: %1\n").arg(current_.has_state_roi
                                                ? tr("x=%1 y=%2 %3×%4")
                                                      .arg(current_.state_roi.x)
                                                      .arg(current_.state_roi.y)
                                                      .arg(current_.state_roi.width)
                                                      .arg(current_.state_roi.height)
                                                : tr("not configured"));
        text += tr("State criteria: similarity >= %1, separation >= %2, margin +/- %3 px\n")
                    .arg(current_.state.min_similarity, 0, 'f', 3)
                    .arg(current_.state.min_separation, 0, 'f', 3)
                    .arg(current_.state.search_margin_px);
    }
    text += tr("Recognition: %1\n").arg(recognition_status_ ? recognition_status_->text() : QString());
    text += recognition_detail_ ? recognition_detail_->text() + "\n" : QString();
    if (has_tested_) {
        text += tr("Pose: center=(%1,%2), rotation=%3 deg, scale=%4, valid=%5\n")
                    .arg(last_result_.pose.center_x, 0, 'f', 1)
                    .arg(last_result_.pose.center_y, 0, 'f', 1)
                    .arg(last_result_.pose.rotation_degrees, 0, 'f', 1)
                    .arg(last_result_.pose.scale, 0, 'f', 3)
                    .arg(last_result_.pose.valid ? tr("yes") : tr("no"));
        text += tr("Winning angle: %1 deg; refined candidates: %2\n")
                    .arg(last_result_.pose.hypothesis_angle, 0, 'f', 1)
                    .arg(last_result_.pose.candidate_count);
        text += tr("Timing: preprocess=%1 ms, refs=%2, localization=%3 ms, total=%4 ms, search=%5×%6\n")
                    .arg(last_result_.instrumentation.image_preprocessing_ms, 0, 'f', 1)
                    .arg(last_result_.instrumentation.references_evaluated)
                    .arg(last_result_.instrumentation.object_localization_ms, 0, 'f', 1)
                    .arg(last_result_.instrumentation.total_ms, 0, 'f', 1)
                    .arg(last_result_.instrumentation.search_image_size.width)
                    .arg(last_result_.instrumentation.search_image_size.height);
    }
    text += state_result_ ? state_result_->text() : QString();
    QApplication::clipboard()->setText(text);
    setStateStatus(tr("Diagnostics copied to the clipboard."), true);
}

bool TeachingPage::addState(const QString& name) {
    const QString prefix = tr("STATE NOT ADDED");
    if (!store_ || !has_current_) {
        return fail(state_status_, prefix, tr("select an object first."));
    }
    const QString object_id = current_.id;
    const teaching::StoreResult added = store_->addState(object_id, name);
    if (!added.ok) {
        return fail(state_status_, prefix, added.error);
    }
    refreshReferences(object_id);
    const int index = state_selector_->findData(added.id);
    if (index >= 0) {
        state_selector_->setCurrentIndex(index);
    }
    setStateStatus(tr("State '%1' added to '%2'. Teach examples for it next.").arg(name, current_.name), true);
    return true;
}

bool TeachingPage::removeSelectedState(bool confirmed) {
    const QString prefix = tr("NOT DELETED");
    const teaching::ObjectState* state = has_current_ ? teaching::findState(current_, selectedStateId()) : nullptr;
    if (!store_ || !state) {
        return fail(state_status_, prefix, tr("select a state first."));
    }
    const QString name = state->name;
    const QString state_id = state->id;
    if (!confirmed &&
        !confirm(tr("Remove state"), tr("Remove state '%1' and its %2 from '%3'?")
                                         .arg(name, countText(static_cast<int>(state->examples.size()),
                                                              tr("example"), tr("examples")),
                                              current_.name))) {
        return false;
    }
    const QString object_id = current_.id;
    const teaching::StoreResult removed = store_->removeState(object_id, state_id);
    if (!removed.ok) {
        return fail(state_status_, prefix, removed.error);
    }
    refreshReferences(object_id);
    setStateStatus(tr("State '%1' removed.").arg(name), false);
    return true;
}

bool TeachingPage::setObjectRoiFromSelection() {
    const QString prefix = tr("OBJECT ROI NOT SET");
    if (!has_current_) {
        return fail(state_status_, prefix, tr("select an object first."));
    }
    if (canvas_->image().isNull() || !canvas_->teachMode()) {
        return fail(state_status_, prefix, tr("open an image, activate Teach Object and draw the object first."));
    }
    const QRect selection = canvas_->selection();
    const auto validation = teaching::validateRoi(selection, canvas_->image().size());
    if (validation != teaching::RoiValidation::Ok) {
        return fail(state_status_, prefix, teaching::describeRoiValidation(validation));
    }
    pending_object_roi_ = selection;
    if (current_.has_state_roi) {
        // Start from the position the State ROI is expected at; moving it keeps its size.
        canvas_->setSelectionRect(teaching::mapToScene(teaching::toQRect(current_.state_roi), selection.topLeft()));
    } else {
        canvas_->clearSelection();
    }
    canvas_->setMarkers({{pending_object_roi_, QColor(kBlue), tr("Object ROI"), true}});
    setStateStatus(tr("Object ROI set. Now %1, choose the state and click “Add State Example”.")
                       .arg(current_.has_state_roi ? tr("move the proposed State ROI onto the feature")
                                                   : tr("draw the State ROI around the feature that changes")),
                   true);
    updateRoiLabel();
    return true;
}

bool TeachingPage::addStateExample() {
    const QString prefix = tr("STATE EXAMPLE NOT SAVED");
    if (!store_ || !has_current_) {
        return fail(state_status_, prefix, tr("select an object first."));
    }
    const QString state_id = selectedStateId();
    const teaching::ObjectState* state = teaching::findState(current_, state_id);
    if (!state) {
        return fail(state_status_, prefix, tr("add and select a state first."));
    }
    if (canvas_->image().isNull()) {
        return fail(state_status_, prefix, tr("no image is loaded."));
    }
    if (pending_object_roi_.isEmpty()) {
        return fail(state_status_, prefix, tr("draw the object and click “Set Object ROI” first."));
    }
    if (canvas_->selection().isEmpty()) {
        return fail(state_status_, prefix, tr("draw the State ROI inside the object ROI."));
    }
    const teaching::StateExampleDraftResult draft = teaching::makeStateExampleDraft(
        current_, imageToBgr(canvas_->image()), pending_object_roi_, canvas_->selection());
    if (!draft.ok) {
        return fail(state_status_, prefix, draft.error);
    }
    const QString object_id = current_.id;
    const QString state_name = state->name;
    const teaching::StoreResult stored = store_->addStateExample(object_id, state_id, draft.draft);
    if (!stored.ok) {
        return fail(state_status_, prefix, stored.error);
    }
    refreshReferences(object_id);
    const int index = state_selector_->findData(state_id);
    if (index >= 0) {
        state_selector_->setCurrentIndex(index);
    }
    const teaching::ObjectState* updated = teaching::findState(current_, state_id);
    QString label;
    for (const teaching::StateExample& example : updated ? updated->examples : std::vector<teaching::StateExample>{}) {
        if (example.id == stored.id) {
            label = example.label;
        }
    }
    pending_object_roi_ = QRect();
    canvas_->clearMarkers();
    canvas_->clearSelection();
    setStateStatus(tr("STATE EXAMPLE SAVED — %1 added to state '%2' of '%3' (%4 for this state).")
                       .arg(label, state_name, current_.name,
                            countText(updated ? static_cast<int>(updated->examples.size()) : 0, tr("example"),
                                      tr("examples"))),
                   true);
    return true;
}

bool TeachingPage::removeStateExample(const QString& example_id, bool confirmed) {
    const QString prefix = tr("NOT DELETED");
    const QString state_id = selectedStateId();
    const teaching::ObjectState* state = has_current_ ? teaching::findState(current_, state_id) : nullptr;
    if (!store_ || !state) {
        return fail(state_status_, prefix, tr("select a state first."));
    }
    QString label;
    for (const teaching::StateExample& example : state->examples) {
        if (example.id == example_id) {
            label = example.label;
        }
    }
    if (label.isEmpty()) {
        return fail(state_status_, prefix, tr("state example not found."));
    }
    if (!confirmed && !confirm(tr("Delete state example"),
                               tr("Delete %1 from state '%2'? Its images are removed from disk.")
                                   .arg(label, state->name))) {
        return false;
    }
    const QString object_id = current_.id;
    const teaching::StoreResult removed = store_->removeStateExample(object_id, state_id, example_id);
    if (!removed.ok) {
        return fail(state_status_, prefix, removed.error);
    }
    refreshReferences(object_id);
    const int index = state_selector_->findData(state_id);
    if (index >= 0) {
        state_selector_->setCurrentIndex(index);
    }
    setStateStatus(tr("%1 deleted.").arg(label), false);
    return true;
}

bool TeachingPage::resetStateRoi(bool confirmed) {
    const QString prefix = tr("NOT RESET");
    if (!store_ || !has_current_) {
        return fail(state_status_, prefix, tr("select an object first."));
    }
    if (!confirmed && !confirm(tr("Reset State ROI"),
                               tr("Delete all %1 of '%2' so a new State ROI can be defined? The states themselves "
                                  "are kept.")
                                   .arg(countText(teaching::stateExampleCount(current_), tr("state example"),
                                                  tr("state examples")),
                                        current_.name))) {
        return false;
    }
    const QString object_id = current_.id;
    const teaching::StoreResult reset = store_->resetStateRoi(object_id);
    if (!reset.ok) {
        return fail(state_status_, prefix, reset.error);
    }
    refreshReferences(object_id);
    setStateStatus(tr("State ROI reset. The next state example defines a new State ROI."), false);
    return true;
}

bool TeachingPage::setFixtureRoiFromSelection() {
    if (!has_current_) {
        return fail(state_status_, tr("FIXTURE NOT SET"), tr("select an object first."));
    }
    if (!canvas_->teachMode()) {
        return fail(state_status_, tr("FIXTURE NOT SET"),
                    tr("activate Teach Object and select the fixed fixture window."));
    }
    const QRect roi = canvas_->selection();
    if (teaching::validateRoi(roi, canvas_->image().size()) != teaching::RoiValidation::Ok) {
        return fail(state_status_, tr("FIXTURE NOT SET"),
                    teaching::describeRoiValidation(
                        teaching::validateRoi(roi, canvas_->image().size())));
    }
    fixture_x_->setValue(roi.x());
    fixture_y_->setValue(roi.y());
    fixture_width_->setValue(roi.width());
    fixture_height_->setValue(roi.height());
    setStateStatus(tr("Fixed fixture window set to %1×%2 at x=%3 y=%4.")
                       .arg(roi.width()).arg(roi.height()).arg(roi.x()).arg(roi.y()),
                   true);
    return true;
}

bool TeachingPage::applyFixtureConfig() {
    if (!store_ || !has_current_) {
        return fail(state_status_, tr("FIXTURE NOT CONFIGURED"),
                    tr("select an object first."));
    }
    current_.fixture.enabled = true;
    current_.fixture.expected_roi =
        cv::Rect(fixture_x_->value(), fixture_y_->value(),
                 fixture_width_->value(), fixture_height_->value());
    current_.fixture.tolerance_x = fixture_tolerance_x_->value();
    current_.fixture.tolerance_y = fixture_tolerance_y_->value();
    const QString state_id = selectedStateId();
    if (!state_id.isEmpty()) {
        const teaching::ObjectState* required = teaching::findState(current_, state_id);
        if (required) {
            current_.fixture.required_state_id = required->id;
            current_.fixture.required_state_name = required->name;
        }
    }
    const auto persist = store_->updateFixtureConfig(
        current_.id, current_.fixture);
    if (!persist.ok) {
        return fail(state_status_, tr("FIXTURE NOT CONFIGURED"), persist.error);
    }
    // updateConfig is not fixture-aware; add the fixture fields through a second metadata edit.
    refreshReferences(current_.id);
    const teaching::ObjectLoad reloaded = store_->load(current_.id);
    if (!reloaded.ok) {
        return fail(state_status_, tr("FIXTURE NOT CONFIGURED"), reloaded.error);
    }
    setStateStatus(tr("Fixture enabled: %1×%2 at x=%3 y=%4, tolerance ±%5/±%6 px.")
                       .arg(fixture_width_->value()).arg(fixture_height_->value())
                       .arg(fixture_x_->value()).arg(fixture_y_->value())
                       .arg(fixture_tolerance_x_->value()).arg(fixture_tolerance_y_->value()),
                   true);
    return true;
}

bool TeachingPage::applyCriteria() {
    const QString prefix = tr("CRITERIA NOT APPLIED");
    if (!store_ || !has_current_) {
        return fail(state_status_, prefix, tr("select an object first."));
    }
    teaching::RecognitionConfig recognition = current_.recognition;
    recognition.match_threshold = match_threshold_spin_->value();
    recognition.ambiguity_margin = ambiguity_margin_spin_->value();
    teaching::StateConfig state = current_.state;
    state.min_similarity = state_similarity_spin_->value();
    state.min_separation = state_separation_spin_->value();
    state.search_margin_px = state_margin_spin_->value();
    const QString object_id = current_.id;
    const teaching::StoreResult updated = store_->updateConfig(object_id, recognition, state);
    if (!updated.ok) {
        return fail(state_status_, prefix, updated.error);
    }
    refreshReferences(object_id);
    setStateStatus(tr("Provisional criteria applied to '%1'.").arg(current_.name), true);
    return true;
}

void TeachingPage::clearResults() {
    ++run_serial_;
    has_tested_ = false;
    last_result_ = {};
    last_state_result_ = {};
    last_fixture_result_ = {};
    if (recognition_status_) {
        setRecognitionStatus(tr("RECOGNITION NOT TESTED"),
                             tr("Open a different image than the teaching images, select an object and click Test "
                                "Recognition."),
                             kGrey);
        state_result_->clear();
    }
}

void TeachingPage::testRecognition() {
    if (busy_) {
        return;
    }
    clearResults();
    canvas_->clearMarkers();
    const auto report_error = [this](const QString& message) {
        last_result_.status = teaching::RecognitionStatus::Error;
        last_result_.message = message.toStdString();
        setRecognitionStatus(tr("RECOGNITION ERROR"), message, kRed);
        state_result_->clear();
    };
    if (teach_button_->isChecked()) {
        teach_button_->setChecked(false);
    }
    if (!store_ || !has_current_) {
        report_error(tr("Select a saved object first."));
        return;
    }
    if (canvas_->image().isNull()) {
        report_error(tr("Open or capture an image to search first."));
        return;
    }
    const cv::Mat scene = imageToBgr(canvas_->image());
    if (teaching::isTeachingImage(current_, scene)) {
        setRecognitionStatus(
            tr("RECOGNITION NOT TESTED"),
            tr("The current image is one of this object's teaching images. Open or capture a different image to "
               "verify recognition."),
            kAmber);
        return;
    }

    // The matcher is a pure function of its inputs. The worker gets its own copy of the definition
    // (image buffers are shared and never modified) so edits made meanwhile cannot affect it.
    const teaching::ObjectDefinition definition = current_;
    pending_serial_ = run_serial_;
    busy_ = true;
    test_button_->setEnabled(false);
    test_button_->setText(tr("Testing…"));
    setRecognitionStatus(tr("RECOGNITION RUNNING…"),
                         tr("Matching %1 against the image.")
                             .arg(countText(static_cast<int>(definition.references.size()), tr("reference example"),
                                            tr("reference examples"))),
                         kGrey);
    watcher_->setFuture(QtConcurrent::run([definition, scene, cache = &recognition_cache_] {
        RecognitionOutcome outcome;
        if (definition.fixture.enabled) {
            outcome.fixture = teaching::recognizeFixture(definition, scene);
            if (outcome.fixture.object_status == teaching::RecognitionStatus::Match) {
                outcome.object.status = teaching::RecognitionStatus::Match;
                outcome.object.has_candidate = true;
                outcome.object.candidate = outcome.fixture.detected_roi;
                outcome.object.score = outcome.fixture.score;
                outcome.object.reference_label = outcome.fixture.winning_reference;
                outcome.state.state_name = outcome.fixture.detected_state;
            }
        } else {
            outcome.object = teaching::recognizeObject(definition.references, scene,
                                                       definition.recognition, *cache);
        }
        if (outcome.object.status != teaching::RecognitionStatus::Error &&
            teaching::stateRecognitionConfigured(definition)) {
            outcome.state = teaching::evaluateState(definition, outcome.object, scene);
        }
        return outcome;
    }));
}

void TeachingPage::finishRecognition() {
    busy_ = false;
    test_button_->setEnabled(true);
    test_button_->setText(tr("Test Recognition"));
    // The image or object changed while matching: the outcome no longer describes what is shown.
    if (pending_serial_ == run_serial_) {
        const RecognitionOutcome outcome = watcher_->result();
        last_result_ = outcome.object;
        last_state_result_ = outcome.state;
        last_fixture_result_ = outcome.fixture;
        if (current_.fixture.enabled) {
            has_tested_ = true;
            const teaching::FixtureResult& fixture = last_fixture_result_;
            const QString decision =
                fixture.decision == teaching::FixtureDecision::Pass ? tr("PASS") :
                fixture.decision == teaching::FixtureDecision::Fail ? tr("FAIL") :
                fixture.decision == teaching::FixtureDecision::Unknown ? tr("UNKNOWN/HOLD") :
                tr("ERROR");
            const QString color =
                fixture.decision == teaching::FixtureDecision::Pass ? kGreen :
                fixture.decision == teaching::FixtureDecision::Fail ? kRed :
                fixture.decision == teaching::FixtureDecision::Unknown ? kAmber : kRed;
            canvas_->clearMarkers();
            if (fixture.detected_roi.area() > 0) {
                canvas_->setMarkers({{
                    teaching::toQRect(fixture.detected_roi),
                    QColor(color),
                    decision,
                    false,
                    {}}});
            }
            setRecognitionStatus(
                tr("RECOGNITION TESTED — %1").arg(decision),
                tr("Detected ROI x=%1 y=%2 %3×%4 • offset %5,%6 px • score %7 • expected %8 • search %9 • %10")
                    .arg(fixture.detected_roi.x)
                    .arg(fixture.detected_roi.y)
                    .arg(fixture.detected_roi.width)
                    .arg(fixture.detected_roi.height)
                    .arg(fixture.offset.x)
                    .arg(fixture.offset.y)
                    .arg(fixture.score, 0, 'f', 3)
                    .arg(QString("x=%1 y=%2 %3×%4")
                             .arg(fixture.expected_roi.x)
                             .arg(fixture.expected_roi.y)
                             .arg(fixture.expected_roi.width)
                             .arg(fixture.expected_roi.height))
                    .arg(QString("x=%1 y=%2 %3×%4")
                             .arg(fixture.search_bounds.x)
                             .arg(fixture.search_bounds.y)
                             .arg(fixture.search_bounds.width)
                             .arg(fixture.search_bounds.height))
                    .arg(QString::fromStdString(fixture.message)),
                color);
            state_result_->setText(
                tr("Object: %1\nRequired state: %2\nDetected state: %3\n"
                   "Detected ROI: x=%4 y=%5 %6×%7\nPosition offset: %8,%9 px\n"
                   "Recognition score: %10\nInspection decision: %11")
                    .arg(current_.name)
                    .arg(fixture.required_state)
                    .arg(fixture.detected_state.isEmpty() ? tr("UNKNOWN") : fixture.detected_state)
                    .arg(fixture.detected_roi.x)
                    .arg(fixture.detected_roi.y)
                    .arg(fixture.detected_roi.width)
                    .arg(fixture.detected_roi.height)
                    .arg(fixture.offset.x)
                    .arg(fixture.offset.y)
                    .arg(fixture.score, 0, 'f', 3)
                    .arg(decision));
            state_result_->setStyleSheet(QStringLiteral("color: %1; font-weight: bold;").arg(color));
            emit recognitionFinished();
            return;
        }
        if (last_result_.status == teaching::RecognitionStatus::Error) {
            setRecognitionStatus(tr("RECOGNITION ERROR"), QString::fromStdString(last_result_.message), kRed);
            state_result_->clear();
        } else {
            has_tested_ = true;
            renderResults();
        }
    }
    emit recognitionFinished();
}

void TeachingPage::renderResults() {
    if (!has_tested_) {
        return;
    }
    const teaching::ObjectRecognitionResult& object = last_result_;
    const teaching::StateResult& state = last_state_result_;
    const bool diagnostics = diagnostics_check_->isChecked();
    const bool configured = teaching::stateRecognitionConfigured(current_);
    const QString status = QString::fromLatin1(teaching::statusLabel(object.status));

    QString color = kRed;
    std::vector<ImageSelectionCanvas::Marker> markers;
    if (object.status == teaching::RecognitionStatus::Match) {
        color = kGreen;
        std::vector<QPointF> corners;
        if (object.pose.valid) {
            for (const cv::Point2f& corner : object.pose.corners) {
                corners.push_back(QPointF(corner.x, corner.y));
            }
        }
        markers.push_back({teaching::toQRect(object.candidate), QColor(color),
                           tr("%1 [%2] %3").arg(current_.name, object.reference_label, score(object.score)),
                           false, corners});
    } else if (object.status == teaching::RecognitionStatus::Uncertain) {
        color = kAmber;
        markers.push_back({teaching::toQRect(object.candidate), QColor(color),
                           tr("best %1").arg(score(object.score)), false});
        markers.push_back({teaching::toQRect(object.competitor), QColor(color),
                           tr("competitor %1").arg(score(object.competitor_score)), true});
    }
    if (configured && state.has_roi && object.status == teaching::RecognitionStatus::Match) {
        const bool recognized = state.status == teaching::StateStatus::Recognized;
        QString label = recognized ? state.state_name : QString::fromLatin1(teaching::stateStatusLabel(state.status));
        if (!state.scores.empty()) {
            label += QStringLiteral(" %1").arg(score(state.scores.front().score));
        }
        markers.push_back({teaching::toQRect(state.roi_in_scene), QColor(recognized ? kCyan : kAmber), label, false});
        if (diagnostics) {
            markers.push_back({teaching::toQRect(state.search_window), QColor(kGrey), tr("search window"), true});
        }
    }
    canvas_->setMarkers(std::move(markers));

    QString detail =
        tr("Raw TM_CCOEFF_NORMED score %1 (correlation, not a probability) • threshold %2%3")
            .arg(score(object.score))
            .arg(current_.recognition.match_threshold, 0, 'f', 2)
            .arg(current_.recognition.threshold_provisional ? tr(" PROVISIONAL") : QString());
    if (object.has_candidate && object.status != teaching::RecognitionStatus::NoMatch) {
        detail += tr(" • candidate %1 (original image pixels)").arg(rectText(object.candidate));
    }
    detail += tr(" • %1 • %2 ms. One test is not production validation.")
                  .arg(QString::fromStdString(object.message))
                  .arg(object.elapsed_ms, 0, 'f', 0);
    if (diagnostics) {
        QStringList per_reference;
        for (const teaching::ReferenceScore& entry : object.per_reference) {
            per_reference << (entry.evaluated ? QStringLiteral("%1 %2").arg(entry.label, score(entry.score))
                                              : QStringLiteral("%1 (%2)").arg(entry.label,
                                                                              QString::fromStdString(entry.note)));
        }
        detail += tr("\nPer-reference best scores: %1").arg(per_reference.join(QStringLiteral(" • ")));
        if (object.has_competitor) {
            detail += tr("\nBest distinct competing candidate: %1 at %2, score %3")
                          .arg(object.competitor_reference_label, rectText(object.competitor),
                               score(object.competitor_score));
        }
        detail += tr("\nPose: center %1,%2 • rotation %3° • scale %4 • %5")
                      .arg(object.pose.center_x, 0, 'f', 1)
                      .arg(object.pose.center_y, 0, 'f', 1)
                      .arg(object.pose.rotation_degrees, 0, 'f', 1)
                      .arg(object.pose.scale, 0, 'f', 3)
                      .arg(object.pose.valid ? tr("valid") : tr("unvalidated"));
        detail += tr("\nTiming: preprocess %1 ms • reference preprocessing %2 ms • %3 refs • localization %4 ms • total %5 ms • search %6×%7")
                      .arg(object.instrumentation.image_preprocessing_ms, 0, 'f', 1)
                      .arg(object.instrumentation.reference_preprocessing_ms, 0, 'f', 1)
                      .arg(object.instrumentation.references_evaluated)
                      .arg(object.instrumentation.object_localization_ms, 0, 'f', 1)
                      .arg(object.instrumentation.total_ms, 0, 'f', 1)
                      .arg(object.instrumentation.search_image_size.width)
                      .arg(object.instrumentation.search_image_size.height);
    }
    setRecognitionStatus(tr("RECOGNITION TESTED — %1").arg(status), detail, color);

    QString text = tr("Object: %1\nObject recognition: %2\n").arg(current_.name, status);
    if (object.has_candidate && object.status != teaching::RecognitionStatus::NoMatch) {
        text += tr("Detected reference: %1 (%2 of %3 references agree)\n")
                    .arg(object.reference_label)
                    .arg(object.supporting_references)
                    .arg(object.evaluated_references);
    }
    QString state_color = kGrey;
    if (!configured) {
        text += tr("State: not configured — define a State ROI and teach examples for at least two states.");
    } else {
        const bool recognized = state.status == teaching::StateStatus::Recognized;
        text += tr("Predicted state: %1\n")
                    .arg(recognized ? state.state_name : QString::fromLatin1(teaching::stateStatusLabel(state.status)));
        if (!state.scores.empty()) {
            QStringList scores;
            for (const teaching::StateScore& entry : state.scores) {
                scores << QStringLiteral("%1: %2").arg(entry.state_name, score(entry.score));
            }
            text += tr("State scores: %1 (raw correlation, provisional)\n").arg(scores.join(QStringLiteral(" • ")));
        }
        if (recognized) {
            text += tr("State result: %1").arg(state.state_name);
            state_color = kGreen;
        } else {
            text += tr("State result: %1 — %2")
                        .arg(QString::fromLatin1(teaching::stateStatusLabel(state.status)),
                             QString::fromStdString(state.message));
            state_color = state.status == teaching::StateStatus::Error ? kRed : kAmber;
        }
        if (diagnostics && state.has_roi) {
            text += tr("\nState ROI in image: %1 • alignment window: %2 • separation %3")
                        .arg(rectText(state.roi_in_scene), rectText(state.search_window), score(state.separation));
            for (const teaching::StateScore& entry : state.scores) {
                text += tr("\n%1: best example %2 (%3 evaluated)")
                            .arg(entry.state_name, entry.best_example_label)
                            .arg(entry.examples_evaluated);
            }
        }
    }
    state_result_->setText(text);
    state_result_->setStyleSheet(QStringLiteral("color: %1; font-weight: bold;").arg(state_color));
}

void TeachingPage::showViewer(const QString& title, const cv::Mat& image, const std::vector<QRect>& solid,
                              const std::vector<QRect>& dashed) {
    QDialog dialog(this);
    dialog.setObjectName("teachExampleViewer");
    dialog.setWindowTitle(title);
    auto* layout = new QVBoxLayout(&dialog);
    auto* viewer = new ImageSelectionCanvas(&dialog);
    viewer->setObjectName("teachExampleViewerCanvas");
    viewer->setMarkerAppearance(canvas_->markerAppearance());
    viewer->setImage(bgrToImage(image));
    std::vector<ImageSelectionCanvas::Marker> markers;
    for (const QRect& rect : dashed) {
        markers.push_back({rect, QColor(kBlue), tr("Object ROI"), true});
    }
    for (const QRect& rect : solid) {
        markers.push_back({rect, QColor(kCyan), dashed.empty() ? tr("ROI") : tr("State ROI"), false});
    }
    viewer->setMarkers(std::move(markers));
    layout->addWidget(viewer, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(900, 600);
    dialog.exec();
}

void TeachingPage::showReferenceViewer() {
    const QListWidgetItem* item = reference_list_->currentItem();
    if (!store_ || !has_current_ || !item) {
        fail(reference_status_, tr("CANNOT VIEW"), tr("select a reference example in the list first."));
        return;
    }
    for (const teaching::ReferenceExample& reference : current_.references) {
        if (reference.id == item->data(Qt::UserRole).toString()) {
            QString error;
            const cv::Mat source = store_->loadImage(current_.id, reference.source_file, &error);
            if (source.empty()) {
                fail(reference_status_, tr("CANNOT VIEW"), error);
                return;
            }
            showViewer(tr("%1 — %2").arg(current_.name, reference.label), source, {teaching::toQRect(reference.roi)}, {});
            return;
        }
    }
}

void TeachingPage::showStateExampleViewer() {
    const QListWidgetItem* item = state_example_list_->currentItem();
    const teaching::ObjectState* state = has_current_ ? teaching::findState(current_, selectedStateId()) : nullptr;
    if (!store_ || !state || !item) {
        fail(state_status_, tr("CANNOT VIEW"), tr("select a state example in the list first."));
        return;
    }
    for (const teaching::StateExample& example : state->examples) {
        if (example.id == item->data(Qt::UserRole).toString()) {
            QString error;
            const cv::Mat source = store_->loadImage(current_.id, example.source_file, &error);
            if (source.empty()) {
                fail(state_status_, tr("CANNOT VIEW"), error);
                return;
            }
            showViewer(tr("%1 — %2").arg(current_.name, example.label), source, {teaching::toQRect(example.state_roi)},
                       {teaching::toQRect(example.object_roi)});
            return;
        }
    }
}

}  // namespace industrialvision::ui

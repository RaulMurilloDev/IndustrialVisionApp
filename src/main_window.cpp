#include "industrialvision/ui/main_window.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QColor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFontMetrics>
#include <QFrame>
#include <QGroupBox>
#include <QHeaderView>
#include <QDoubleSpinBox>
#include <QCryptographicHash>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QPainter>
#include <QProcess>
#include <QDateTime>
#include <QDial>
#include <QUuid>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QTransform>
#include <QResizeEvent>
#include <QStandardPaths>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QSpinBox>
#include <QStringList>
#include <QSysInfo>
#include <QAbstractItemView>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QSet>
#include <QScopedValueRollback>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <QMouseEvent>
#include <QtNetwork/QPasswordDigestor>

#include <array>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <functional>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

#include "industrialvision/camera/opencv_frame_converter.hpp"
#include "industrialvision/inspection/inspection_rule.hpp"
#include "industrialvision/inspection/recipe_evaluator.hpp"
#include "industrialvision/teaching/reference_store.hpp"
#include "industrialvision/ui/i18n.hpp"
#include "industrialvision/ui/image_selection_canvas.hpp"
#include "industrialvision/ui/login_dialog.hpp"
#include "industrialvision/ui/teaching_page.hpp"
#include "industrialvision/vision/vision_pipeline.hpp"

#include <opencv2/imgproc.hpp>

namespace industrialvision::ui {
class CameraPreview final : public QLabel {
public:
    explicit CameraPreview(QWidget* parent = nullptr)
        : QLabel(parent) {}

    void setFrame(const QImage& image) {
        if (image.isNull() && !image_.isNull()) {
            clear();
        }
        image_ = image;
        updatePixmap();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QLabel::resizeEvent(event);
        updatePixmap();
    }

private:
    void updatePixmap() {
        if (!image_.isNull()) {
            setPixmap(QPixmap::fromImage(image_).scaled(
                contentsRect().size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }

    QImage image_;
};

class VisionPreview final : public QLabel {
public:
    explicit VisionPreview(QWidget* parent = nullptr)
        : QLabel(parent) {
        setCursor(Qt::CrossCursor);
    }

    void setImage(const QImage& image) {
        image_ = image;
        if (view_rect_.isEmpty() || view_rect_.size() == previous_image_size_) {
            view_rect_ = image_.rect();
        } else {
            view_rect_ = view_rect_.intersected(image_.rect());
            if (view_rect_.isEmpty()) {
                view_rect_ = image_.rect();
            }
        }
        previous_image_size_ = image_.size();
        if (!image_.isNull()) {
            setText(QString());
        }
        updatePixmap();
    }

    void fitImage() {
        view_rect_ = image_.rect();
        previous_image_size_ = image_.size();
        updatePixmap();
    }

    void zoomTo(const QRect& bounds) {
        if (image_.isNull() || bounds.isEmpty()) {
            return;
        }
        const int padding_x = std::max(8, bounds.width() / 3);
        const int padding_y = std::max(8, bounds.height() / 3);
        view_rect_ = bounds.adjusted(-padding_x, -padding_y, padding_x, padding_y)
                         .intersected(image_.rect());
        previous_image_size_ = image_.size();
        updatePixmap();
    }

    void setImageClickHandler(std::function<void(const QPoint&)> handler) {
        click_handler_ = std::move(handler);
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QLabel::resizeEvent(event);
        updatePixmap();
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || image_.isNull() || !click_handler_) {
            QLabel::mousePressEvent(event);
            return;
        }
        const QRect content = contentsRect();
        const QRect source_rect = view_rect_.intersected(image_.rect());
        const double scale = std::min(static_cast<double>(content.width()) / source_rect.width(),
                                      static_cast<double>(content.height()) / source_rect.height());
        const QSize display_size(static_cast<int>(std::lround(source_rect.width() * scale)),
                                 static_cast<int>(std::lround(source_rect.height() * scale)));
        const QRect displayed(QPoint(content.x() + (content.width() - display_size.width()) / 2,
                                     content.y() + (content.height() - display_size.height()) / 2),
                              display_size);
        if (displayed.contains(event->pos())) {
            const QPoint position(
                std::clamp(source_rect.x() + static_cast<int>((event->pos().x() - displayed.x()) / scale),
                           source_rect.x(), source_rect.x() + source_rect.width() - 1),
                std::clamp(source_rect.y() + static_cast<int>((event->pos().y() - displayed.y()) / scale),
                           source_rect.y(), source_rect.y() + source_rect.height() - 1));
            click_handler_(position);
            event->accept();
            return;
        }
        QLabel::mousePressEvent(event);
    }

private:
    void updatePixmap() {
        if (!image_.isNull() && contentsRect().width() > 0 && contentsRect().height() > 0) {
            const QRect source_rect = view_rect_.intersected(image_.rect());
            setPixmap(QPixmap::fromImage(image_.copy(source_rect)).scaled(
                contentsRect().size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }

    QImage image_;
    QRect view_rect_;
    QSize previous_image_size_;
    std::function<void(const QPoint&)> click_handler_;
};

namespace {

constexpr auto databaseFolderSetting = "storage/database_folder";
constexpr auto passFolderSetting = "storage/pass_folder";
constexpr auto rejectFolderSetting = "storage/reject_folder";
constexpr auto historyLimitSetting = "storage/history_limit";
constexpr auto historyPurgeSetting = "storage/history_purge";
constexpr auto evidenceScaleSetting = "storage/evidence_scale_percent";
constexpr auto gpioEnabledSetting = "gpio/enabled";
constexpr auto gpioChipSetting = "gpio/chip";
constexpr auto gpioPinSetting = "gpio/pin";
constexpr auto gpioPulseSetting = "gpio/pulse_ms";
constexpr auto databaseFileName = "industrialvision.sqlite3";

bool saveStorageFolderSetting(const char* key, const QString& folder) {
    // Keep the existing settings file. The default constructor reports AccessError
    // when Qt has no organization name, even if it can write the fallback file.
    const QSettings application_settings;
    QSettings settings(application_settings.fileName(), application_settings.format());
    const QVariant previous = settings.value(key);
    settings.setValue(key, folder);
    settings.sync();
    if (settings.status() == QSettings::NoError) {
        return true;
    }
    if (previous.isValid()) {
        settings.setValue(key, previous);
    } else {
        settings.remove(key);
    }
    return false;
}

void openStorageFolder(QWidget* parent, const QString& path) {
    if (!QFileInfo(path).isDir() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        QMessageBox::warning(parent, "Cannot Open Folder",
                             i18n::translate("Could not open folder: %1").arg(path));
    }
}

QImage evidenceImageAtScale(const QImage& image, int percent) {
    percent = std::clamp(percent, 25, 100);
    if (percent == 100 || image.isNull()) {
        return image;
    }
    const int width = std::max(1, static_cast<int>(std::lround(image.width() * percent / 100.0)));
    const int height = std::max(1, static_cast<int>(std::lround(image.height() * percent / 100.0)));
    return image.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QImage evidenceImageForSave(const QImage& image) {
    return evidenceImageAtScale(image, QSettings().value(evidenceScaleSetting, 100).toInt());
}

int pruneOldestEvidenceFiles(const QString& folder, int record_count) {
    if (record_count <= 0 || folder.isEmpty()) {
        return 0;
    }
    QDir directory(folder);
    if (!directory.exists()) {
        return 0;
    }
    QList<QFileInfo> evidence;
    const QStringList filters{QStringLiteral("inspection_*.png"), QStringLiteral("inspection_*.json")};
    for (const QFileInfo& file : directory.entryInfoList(filters,
                                                         QDir::Files, QDir::Time)) {
        QString stem = file.completeBaseName();
        if (stem.endsWith("_original")) {
            stem.chop(QString("_original").size());
        }
        if (std::find_if(evidence.cbegin(), evidence.cend(), [&stem](const QFileInfo& item) {
                QString item_stem = item.completeBaseName();
                if (item_stem.endsWith("_original")) {
                    item_stem.chop(QString("_original").size());
                }
                return item_stem == stem;
            }) == evidence.cend()) {
            evidence.append(file);
        }
    }
    int removed = 0;
    for (const QFileInfo& file : evidence) {
        if (removed >= record_count) {
            break;
        }
        QString stem = file.completeBaseName();
        if (stem.endsWith("_original")) {
            stem.chop(QString("_original").size());
        }
        for (const QString& path : {
                 directory.filePath(stem + ".png"),
                 directory.filePath(stem + "_original.png"),
                 directory.filePath(stem + ".json")}) {
            QFile::remove(path);
        }
        ++removed;
    }
    return removed;
}

QLabel* makeSectionTitle(const QString& text, QWidget* parent = nullptr) {
    auto* label = new QLabel(text, parent);
    label->setObjectName("sectionTitle");
    return label;
}

QFrame* makeCard(QWidget* parent = nullptr) {
    auto* card = new QFrame(parent);
    card->setObjectName("card");
    card->setFrameShape(QFrame::NoFrame);
    return card;
}

QPushButton* makeNavigationButton(const QString& text, const QString& object_name, QWidget* parent) {
    auto* button = new QPushButton(text, parent);
    button->setObjectName(object_name);
    button->setProperty("navigation", true);
    button->setCheckable(true);
    button->setMinimumHeight(48);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

QWidget* makeMessagePage(const QString& title, const QString& message, QWidget* parent = nullptr) {
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(18);

    layout->addWidget(makeSectionTitle(title, page));
    auto* card = makeCard(page);
    auto* card_layout = new QVBoxLayout(card);
    card_layout->setContentsMargins(24, 24, 24, 24);
    auto* label = new QLabel(message, card);
    label->setObjectName("pageMessage");
    label->setWordWrap(true);
    card_layout->addWidget(label);
    layout->addWidget(card);
    layout->addStretch();
    return page;
}


QImage bgrToImage(const cv::Mat& bgr) {
    cv::Mat rgb;
    cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
    return QImage(rgb.data, rgb.cols, rgb.rows, static_cast<int>(rgb.step),
                  QImage::Format_RGB888).copy();
}

ImageSelectionCanvas::Marker silhouetteMarker(const std::vector<cv::Point>& points,
                                               const QColor& color, const QString& label = {}) {
    const auto bounds = cv::boundingRect(points);
    ImageSelectionCanvas::Marker marker{{bounds.x, bounds.y, bounds.width, bounds.height},
                                        color, label, false, {}, true};
    for (const auto& point : points) {
        marker.corners.emplace_back(point.x, point.y);
    }
    return marker;
}

void addLandmarkMarkers(std::vector<ImageSelectionCanvas::Marker>& markers,
                        const inspection::PresenceRuleResult& result) {
    if (!result.landmark) {
        return;
    }
    const cv::Point point(*result.landmark);
    if (result.comparison_landmark) {
        const double distance = result.separation_mm.value_or(result.separation_px.value_or(0.0));
        markers.push_back(silhouetteMarker({point, cv::Point(*result.comparison_landmark)}, QColor("#ffc552"),
            QString("%1 %2").arg(distance, 0, 'f', 2).arg(result.separation_mm ? "mm" : "px")));
    }
    markers.push_back(silhouetteMarker({point}, QColor("#ffc552"), QString::fromStdString(result.landmark_name)));
}

void drawRoiOverlay(cv::Mat& image, const vision::ROI& roi,
                    const std::string& label = "ROI") {
    if (image.empty() || roi.width <= 0 || roi.height <= 0) {
        return;
    }
    const cv::Rect clipped = cv::Rect(roi.x, roi.y, roi.width, roi.height) &
                             cv::Rect(0, 0, image.cols, image.rows);
    if (clipped.empty()) {
        return;
    }
    cv::Mat roi_view = image(clipped);
    cv::Mat tint(roi_view.size(), roi_view.type(), cv::Scalar(0, 220, 255));
    cv::addWeighted(tint, 0.22, roi_view, 0.78, 0.0, roi_view);
    cv::rectangle(image, clipped, cv::Scalar(0, 220, 255), 2);
    cv::putText(image, label, cv::Point(clipped.x, std::max(14, clipped.y - 5)),
                cv::FONT_HERSHEY_SIMPLEX, 0.55, cv::Scalar(0, 220, 255), 2);
}

void drawRoiOverlay(QImage& image, const vision::ROI& roi,
                    const QString& label = QStringLiteral("ROI")) {
    if (image.isNull() || roi.width <= 0 || roi.height <= 0) {
        return;
    }
    const QRect bounds(roi.x, roi.y, roi.width, roi.height);
    const QRect clipped = bounds.intersected(image.rect());
    if (clipped.isEmpty()) {
        return;
    }
    QPainter painter(&image);
    painter.setPen(QPen(QColor(0, 220, 255), 3));
    painter.setBrush(QColor(0, 220, 255, 56));
    painter.drawRect(clipped.adjusted(1, 1, -1, -1));
    const QFontMetrics metrics(painter.font());
    const int maximum_text_width = std::max(1, image.width() - 12);
    const QString visible_label = metrics.elidedText(
        label, Qt::ElideRight, std::max(1, maximum_text_width - 12));
    const int text_width = std::min(maximum_text_width,
                                    metrics.horizontalAdvance(visible_label) + 12);
    const int text_x = std::clamp(clipped.x(), 0, image.width() - text_width);
    const QRect text_bounds(text_x, std::max(0, clipped.y() - metrics.height() - 6),
                            text_width, metrics.height() + 6);
    painter.fillRect(text_bounds, QColor(0, 100, 120, 220));
    painter.setPen(Qt::white);
    painter.drawText(text_bounds.adjusted(6, 0, -6, 0),
                     Qt::AlignVCenter | Qt::AlignLeft, visible_label);
}

QImage addInspectionOverlay(const QImage& source, const QString& serial,
                            const QString& timestamp, const QString& result) {
    QImage annotated = source.convertToFormat(QImage::Format_ARGB32);
    QPainter painter(&annotated);
    const int text_size = std::clamp(annotated.width() / 55, 14, 30);
    const int detail_size = std::max(12, text_size * 3 / 4);
    const int banner_height = std::min(annotated.height(), text_size + 2 * (detail_size + 4) + 16);
    painter.fillRect(QRect(0, 0, annotated.width(), banner_height), QColor(8, 15, 20, 220));
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setPen(Qt::white);
    QFont font = painter.font();
    font.setPixelSize(text_size);
    font.setBold(true);
    painter.setFont(font);
    painter.drawText(16, text_size + 4, "SERIAL  " + serial);
    font.setBold(false);
    font.setPixelSize(detail_size);
    painter.setFont(font);
    painter.drawText(16, text_size + detail_size + 8, timestamp);
    font.setBold(true);
    font.setPixelSize(detail_size);
    painter.setFont(font);
    painter.setPen(result.contains("PASS") ? QColor(100, 255, 150) : QColor(255, 100, 100));
    painter.drawText(16, text_size + 2 * (detail_size + 4) + 8, result);
    painter.end();
    return annotated;
}

int recipeParameter(const inspection::RecipeVersion& recipe,
                    const std::string& key, int fallback) {
    const auto found = recipe.parameters.find(key);
    if (found == recipe.parameters.end()) {
        return fallback;
    }
    bool ok = false;
    const int value = QString::fromStdString(found->second).toInt(&ok);
    return ok ? value : fallback;
}

double recipeDoubleParameter(const inspection::RecipeVersion& recipe,
                             const std::string& key, double fallback) {
    const auto found = recipe.parameters.find(key);
    if (found == recipe.parameters.end()) {
        return fallback;
    }
    bool ok = false;
    const double value = QString::fromStdString(found->second).toDouble(&ok);
    return ok && std::isfinite(value) ? value : fallback;
}

bool isLatestRecipeVersion(const std::vector<inspection::RecipeVersion>& recipes,
                           std::size_t index) {
    if (index >= recipes.size()) {
        return false;
    }
    for (std::size_t later = index + 1; later < recipes.size(); ++later) {
        if (recipes[later].recipe_id == recipes[index].recipe_id) {
            return false;
        }
    }
    return true;
}

bool inspectionActive(const inspection::RecipeVersion& recipe) {
    const auto found = recipe.parameters.find("inspection.active");
    return found == recipe.parameters.end() || found->second != "0";
}

int latestActiveInspection(const std::vector<inspection::RecipeVersion>& recipes) {
    for (std::size_t i = recipes.size(); i > 0; --i) {
        if (inspectionActive(recipes[i - 1]) && isLatestRecipeVersion(recipes, i - 1)) {
            return static_cast<int>(i - 1);
        }
    }
    return -1;
}

int defaultCameraProfile() {
    QFile model("/proc/device-tree/model");
    return model.open(QIODevice::ReadOnly) && model.readAll().contains("Raspberry Pi Zero 2") ? 0 : 2;
}

constexpr std::array<camera::Resolution, 6> camera_resolutions{{
    {640, 360}, {640, 480}, {800, 600}, {960, 540}, {1280, 720}, {1920, 1080}
}};

QString cameraPreferenceKey(const QString& device, const QString& preference) {
    const QString group = device.isEmpty() ? QStringLiteral("defaults")
                                          : QString::fromLatin1(device.toUtf8().toHex());
    return "camera/devices/" + group + "/" + preference;
}

QSize requestedCameraSize(const QSettings& settings, const QString& device, int default_index) {
    const QSize saved = settings.value(cameraPreferenceKey(device, "resolution"),
        settings.value(cameraPreferenceKey({}, "resolution"))).toSize();
    if (saved.isValid() && !saved.isEmpty()) {
        return saved;
    }
    const auto legacy = camera_resolutions[std::clamp(
        settings.value("camera/resolution", default_index).toInt(), 0,
        static_cast<int>(camera_resolutions.size()) - 1)];
    return {legacy.width, legacy.height};
}

QSpinBox* makeSpinBox(int minimum, int maximum, int value, QWidget* parent) {
    auto* spin = new QSpinBox(parent);
    spin->setRange(minimum, maximum);
    spin->setValue(value);
    return spin;
}

QWidget* makeDialControl(const QString& label_text, QWidget* value_control,
                         QWidget* parent) {
    auto* container = new QWidget(parent);
    auto* layout = new QHBoxLayout(container);
    layout->setContentsMargins(4, 2, 4, 2);
    layout->setSpacing(8);

    auto* label = new QLabel(label_text, container);
    label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    label->setWordWrap(true);
    label->setMinimumWidth(115);
    label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto* slider = new QSlider(Qt::Horizontal, container);
    slider->setMinimumHeight(18);
    slider->setPageStep(1);
    slider->setToolTip("Drag to adjust the value.");

    auto* dial = new QDial(container);
    QString dial_name = label_text.simplified();
    dial_name.replace(QRegularExpression("[^A-Za-z0-9]+"), "_");
    dial->setObjectName("visionDial_" + dial_name);
    dial->setNotchesVisible(true);
    dial->setWrapping(false);
    dial->setFixedSize(48, 48);
    dial->setVisible(false);
    dial->hide();

    if (auto* spin = qobject_cast<QSpinBox*>(value_control)) {
        slider->setRange(spin->minimum(), spin->maximum());
        slider->setValue(spin->value());
        dial->setRange(spin->minimum(), spin->maximum());
        dial->setValue(spin->value());
        QObject::connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        QObject::connect(spin, qOverload<int>(&QSpinBox::valueChanged),
                         slider, &QSlider::setValue);
        QObject::connect(dial, &QDial::valueChanged, spin, &QSpinBox::setValue);
        QObject::connect(spin, qOverload<int>(&QSpinBox::valueChanged),
                         dial, &QDial::setValue);
        slider->setToolTip(QString("Minimum: %1 • Maximum: %2")
                               .arg(spin->minimum()).arg(spin->maximum()));
    } else if (auto* spin = qobject_cast<QDoubleSpinBox*>(value_control)) {
        constexpr int slider_steps = 1000;
        const double minimum = spin->minimum();
        const double span = spin->maximum() - minimum;
        const double logarithmic_span = std::log1p(span);
        slider->setRange(0, slider_steps);
        dial->setRange(0, slider_steps);
        const auto valueToSlider = [minimum, logarithmic_span, slider_steps](double value) {
            if (logarithmic_span <= 0.0) {
                return 0;
            }
            const double fraction = std::log1p(std::max(0.0, value - minimum)) /
                                    logarithmic_span;
            return std::clamp(static_cast<int>(std::lround(fraction * slider_steps)),
                              0, slider_steps);
        };
        const auto sliderToValue = [minimum, logarithmic_span, slider_steps](int value) {
            return minimum + std::expm1(
                logarithmic_span * static_cast<double>(value) / slider_steps);
        };
        slider->setValue(valueToSlider(spin->value()));
        dial->setValue(valueToSlider(spin->value()));
        QObject::connect(slider, &QSlider::valueChanged, spin,
                         [spin, sliderToValue](int value) { spin->setValue(sliderToValue(value)); });
        QObject::connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged),
                         slider, [slider, valueToSlider](double value) {
                             slider->setValue(valueToSlider(value));
                         });
        QObject::connect(dial, &QDial::valueChanged, spin,
                         [spin, sliderToValue](int value) { spin->setValue(sliderToValue(value)); });
        QObject::connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged),
                         dial, [dial, valueToSlider](double value) {
                             dial->setValue(valueToSlider(value));
                         });
        slider->setToolTip(QString("Minimum: %1 • Maximum: %2")
                               .arg(minimum, 0, 'g', 4)
                               .arg(spin->maximum(), 0, 'g', 4));
    }

    value_control->setParent(container);
    value_control->setMinimumWidth(90);
    value_control->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    layout->addWidget(label, 1);
    layout->addWidget(slider, 3);
    layout->addWidget(value_control, 0);
    layout->addWidget(dial, 0, Qt::AlignCenter);
    return container;
}

QString measurementUnit(const std::string& metric);

bool showRuleDialog(QWidget* parent, const QString& title,
                    inspection::InspectionRule& rule,
                    const inspection::RecipeVersion& recipe,
                    const QString& new_id = {}) {
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.setObjectName("editInspectionRuleDialog");
    auto* form = new QFormLayout(&dialog);
    auto* metric = new QComboBox(&dialog);
    metric->setObjectName("ruleMetric");
    const QString current_metric = QString::fromStdString(rule.metric);
    const auto add_metric = [metric](const QString& label, const std::string& value) {
        metric->addItem(label, QString::fromStdString(value));
    };
    add_metric("All contours — detected count", "object_count");
    add_metric("All contours — total area (px²)", "total_area_px");
    add_metric("All contours — largest area (px²)", "largest_area_px");
    add_metric("All contours — mean area (px²)", "mean_area_px");
    add_metric("Image — foreground pixels", "foreground_pixels");
    add_metric("Image — edge pixels", "edge_pixels");
    add_metric("Image — width (px)", "image_width_px");
    add_metric("Image — height (px)", "image_height_px");
    add_metric("All contours — average corners per contour", "mean_corner_count");
    add_metric("All contours — average width / height", "mean_aspect_ratio");
    add_metric("All contours — average circularity", "mean_circularity");
    add_metric("All contours — mean bounding-box center X (px)", "mean_center_x_px");
    add_metric("All contours — mean bounding-box center Y (px)", "mean_center_y_px");
    for (const auto& profile : recipe.object_profiles) {
        const QString name = QString::fromStdString(profile.name);
        const std::string prefix = "object|" + profile.name + "|";
        add_metric(QString("Object “%1” — detected count").arg(name), prefix + "count");
        add_metric(QString("Object “%1” — total area (px²)").arg(name), prefix + "total_area_px");
        add_metric(QString("Object “%1” — largest area (px²)").arg(name), prefix + "largest_area_px");
        add_metric(QString("Object “%1” — mean bounding-box center X (px)").arg(name), prefix + "center_x_px");
        add_metric(QString("Object “%1” — mean bounding-box center Y (px)").arg(name), prefix + "center_y_px");
        add_metric(QString("Object “%1” — average contour corners").arg(name), prefix + "corners");
        add_metric(QString("Object “%1” — average width / height").arg(name), prefix + "aspect_ratio");
        add_metric(QString("Object “%1” — average circularity").arg(name), prefix + "circularity");
        for (const auto& region : recipe.named_regions) {
            add_metric(QString("Object “%1” — 100% of bounding-box area inside region “%2” (count)")
                           .arg(name, QString::fromStdString(region.name)),
                       prefix + "inside|" + region.name + "|count");
            add_metric(QString("Object “%1” — minimum object-pixel coverage inside region “%2” (%)")
                           .arg(name, QString::fromStdString(region.name)),
                       prefix + "inside|" + region.name + "|minimum_coverage_percent");
        }
        for (const auto& landmark : profile.landmarks) {
            add_metric(QString("Object “%1” — landmark “%2” found count")
                           .arg(name, QString::fromStdString(landmark.name)),
                       prefix + "landmark|" + landmark.name + "|found_count");
        }
        const auto scale_unit = recipe.parameters.find("vision.scale.unit");
        for (std::size_t a = 0; a < profile.landmarks.size(); ++a) {
            for (std::size_t b = a + 1; b < profile.landmarks.size(); ++b) {
                const auto& first = profile.landmarks[a].name;
                const auto& second = profile.landmarks[b].name;
                const std::string distance_prefix =
                    prefix + "distance|" + first + "|" + second + "|";
                add_metric(QString("Object “%1” — mean distance “%2” to “%3” (px, uncalibrated)")
                               .arg(name, QString::fromStdString(first),
                                    QString::fromStdString(second)),
                           distance_prefix + "px");
                if (scale_unit != recipe.parameters.end() &&
                    !scale_unit->second.empty()) {
                    add_metric(QString("Object “%1” — mean distance “%2” to “%3” (calibrated %4)")
                                   .arg(name, QString::fromStdString(first),
                                        QString::fromStdString(second),
                                        QString::fromStdString(scale_unit->second)),
                               distance_prefix + scale_unit->second);
                }
            }
        }
    }
    for (std::size_t a = 0; a < recipe.object_profiles.size(); ++a) {
        for (std::size_t b = a + 1; b < recipe.object_profiles.size(); ++b) {
            const auto& first = recipe.object_profiles[a].name;
            const auto& second = recipe.object_profiles[b].name;
            add_metric(QString("Objects “%1” / “%2” — overlapping bounding-box pairs (count)")
                           .arg(QString::fromStdString(first), QString::fromStdString(second)),
                       "overlap|" + first + "|" + second + "|count");
        }
    }
    int current_metric_index = metric->findData(current_metric);
    if (current_metric_index < 0 && !current_metric.isEmpty()) {
        metric->addItem(current_metric, current_metric);
        current_metric_index = metric->count() - 1;
    }
    if (current_metric_index < 0 && current_metric.isEmpty()) {
        const auto scale_unit = recipe.parameters.find("vision.scale.unit");
        if (scale_unit != recipe.parameters.end()) {
            for (int i = 0; i < metric->count(); ++i) {
                const QString data = metric->itemData(i).toString();
                if (data.startsWith("object|") &&
                    data.contains("|distance|") &&
                    data.endsWith("|" + QString::fromStdString(scale_unit->second))) {
                    current_metric_index = i;
                    break;
                }
            }
        }
    }
    metric->setCurrentIndex(current_metric_index >= 0 ? current_metric_index : 0);

    auto* comparator = new QComboBox(&dialog);
    comparator->setObjectName("ruleComparator");
    comparator->addItems({">=", "<=", "==", ">", "<"});
    comparator->setCurrentText(QString::fromStdString(rule.comparator));
    auto* value = new QDoubleSpinBox(&dialog);
    value->setObjectName("ruleValue");
    value->setRange(0.0, 1000000000.0);
    value->setDecimals(3);
    value->setValue(rule.value);
    value->setToolTip("Compare this measurement with the selected operator. Distances use pixels or the recipe's calibrated unit; coverage is a percentage from 0 to 100.");
    auto* value_label = new QLabel(&dialog);
    const auto update_value_label = [metric, value_label] {
        const std::string unit = measurementUnit(metric->currentData().toString().toStdString()).toStdString();
        value_label->setText(unit.empty()
                                 ? "Target (measurement units)"
                                 : QString("Target (%1)").arg(QString::fromStdString(unit)));
    };
    update_value_label();
    QObject::connect(metric, qOverload<int>(&QComboBox::currentIndexChanged),
                     &dialog, [update_value_label](int) { update_value_label(); });
    auto* tolerance = new QDoubleSpinBox(&dialog);
    tolerance->setObjectName("ruleTolerance");
    tolerance->setRange(0.0, 1000000000.0);
    tolerance->setDecimals(3);
    tolerance->setValue(rule.tolerance);
    auto* required = new QCheckBox("Inspection fails if this measurement is missing", &dialog);
    required->setObjectName("ruleRequired");
    required->setChecked(rule.required);
    auto* matched_outcome = new QComboBox(&dialog);
    matched_outcome->setObjectName("ruleMatchedOutcome");
    matched_outcome->addItem("PASS if condition matches", true);
    matched_outcome->addItem("REJECT if condition matches", false);
    matched_outcome->setCurrentIndex(matched_outcome->findData(rule.expect_match));
    auto* defect_message = new QLineEdit(QString::fromStdString(rule.defect_message), &dialog);
    defect_message->setObjectName("ruleDefectMessage");
    defect_message->setMaxLength(240);
    form->addRow("Measurement", metric);
    form->addRow("Compare using", comparator);
    form->addRow(value_label, value);
    form->addRow("Tolerance (same unit as target)", tolerance);
    form->addRow(required);
    form->addRow("Outcome when matched", matched_outcome);
    form->addRow("Defect message", defect_message);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&dialog, defect_message] {
        if (defect_message->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dialog, "Defect message required",
                                 "Enter a message to record when this check fails.");
            return;
        }
        dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }

    if (!new_id.isEmpty()) {
        rule.id = new_id.toStdString();
    }
    rule.metric = metric->currentData().toString().toStdString();
    rule.comparator = comparator->currentText().toStdString();
    rule.value = value->value();
    rule.tolerance = tolerance->value();
    rule.required = required->isChecked();
    rule.expect_match = matched_outcome->currentData().toBool();
    rule.defect_message = defect_message->text().trimmed().toStdString();
    return true;
}

QString measurementDescription(const std::string& metric) {
    const std::unordered_map<std::string, QString> common{
        {"object_count", "All contours — detected count"},
        {"total_area_px", "All contours — total area (px²)"},
        {"largest_area_px", "All contours — largest area (px²)"},
        {"mean_area_px", "All contours — mean area (px²)"},
        {"foreground_pixels", "Image — foreground pixels"},
        {"edge_pixels", "Image — edge pixels"},
        {"image_width_px", "Image — width (px)"},
        {"image_height_px", "Image — height (px)"},
        {"mean_corner_count", "All contours — average corners per contour"},
        {"mean_aspect_ratio", "All contours — average width / height"},
        {"mean_circularity", "All contours — average circularity"},
        {"mean_center_x_px", "All contours — mean bounding-box center X (px)"},
        {"mean_center_y_px", "All contours — mean bounding-box center Y (px)"}
    };
    const auto known = common.find(metric);
    if (known != common.end()) {
        return known->second;
    }
    if (metric.rfind("overlap|", 0) == 0) {
        const auto first_end = metric.find('|', 8);
        const auto second_end = metric.find('|', first_end == std::string::npos ? first_end : first_end + 1);
        if (first_end != std::string::npos && second_end != std::string::npos) {
            return QString("Objects “%1” / “%2” — overlapping bounding-box pairs (count)")
                .arg(QString::fromStdString(metric.substr(8, first_end - 8)),
                     QString::fromStdString(metric.substr(first_end + 1, second_end - first_end - 1)));
        }
    }
    if (metric.rfind("object|", 0) == 0) {
        const auto name_end = metric.find('|', 7);
        if (name_end != std::string::npos) {
            const QString name = QString::fromStdString(metric.substr(7, name_end - 7));
            const std::string field = metric.substr(name_end + 1);
            if (field.rfind("landmark|", 0) == 0) {
                const auto landmark_end = field.find('|', 9);
                if (landmark_end != std::string::npos) {
                    return QString("Object “%1” — landmark “%2” found count")
                        .arg(name, QString::fromStdString(field.substr(9, landmark_end - 9)));
                }
            }
            if (field.rfind("distance|", 0) == 0) {
                const auto first_end = field.find('|', 9);
                const auto second_end = field.find('|', first_end == std::string::npos
                                                            ? first_end : first_end + 1);
                if (first_end != std::string::npos && second_end != std::string::npos) {
                    return QString("Object “%1” — mean distance “%2” to “%3” (%4)")
                        .arg(name,
                             QString::fromStdString(field.substr(9, first_end - 9)),
                             QString::fromStdString(field.substr(first_end + 1,
                                                                  second_end - first_end - 1)),
                             QString::fromStdString(field.substr(second_end + 1)));
                }
            }
            if (field.rfind("inside|", 0) == 0) {
                const auto region_end = field.find('|', 7);
                if (region_end != std::string::npos) {
                    const auto metric_field = field.substr(region_end + 1);
                    if (metric_field == "minimum_coverage_percent") {
                        return QString("Object “%1” — minimum object-pixel coverage inside region “%2” (%)")
                            .arg(name, QString::fromStdString(field.substr(7, region_end - 7)));
                    }
                    return QString("Object “%1” — 100% of bounding-box area inside region “%2” (count)")
                        .arg(name, QString::fromStdString(field.substr(7, region_end - 7)));
                }
            }
            const std::unordered_map<std::string, QString> fields{
                {"count", "detected count"}, {"total_area_px", "total area (px²)"},
                {"largest_area_px", "largest area (px²)"},
                {"center_x_px", "mean bounding-box center X (px)"},
                {"center_y_px", "mean bounding-box center Y (px)"}, {"corners", "average contour corners"},
                {"aspect_ratio", "average width / height"}, {"circularity", "average circularity"}
            };
            const auto description = fields.find(field);
            if (description != fields.end()) {
                return QString("Object “%1” — %2").arg(name, description->second);
            }
        }
    }
    return QString::fromStdString(metric);
}

QString measurementUnit(const std::string& metric) {
    if (metric.rfind("object|", 0) != 0 ||
        metric.find("|distance|") == std::string::npos) {
        return {};
    }
    const auto separator = metric.rfind('|');
    return separator == std::string::npos
               ? QString()
               : QString::fromStdString(metric.substr(separator + 1));
}

QTableWidgetItem* centeredItem(const QString& text) {
    auto* item = new QTableWidgetItem(text);
    item->setTextAlignment(Qt::AlignCenter);
    return item;
}

int findTrackedBlob(const std::vector<vision::Blob>& blobs, const vision::Blob& previous) {
    const cv::Rect previous_box(previous.x, previous.y, previous.width, previous.height);
    const cv::Point2d previous_center(previous.x + previous.width / 2.0,
                                      previous.y + previous.height / 2.0);
    const double max_distance = std::max(
        36.0, std::max(previous.width, previous.height) * 2.5);
    int best_index = -1;
    double best_score = -1.0;
    for (std::size_t i = 0; i < blobs.size(); ++i) {
        const auto& blob = blobs[i];
        const cv::Rect box(blob.x, blob.y, blob.width, blob.height);
        const double intersection = static_cast<double>((previous_box & box).area());
        const double union_area = static_cast<double>((previous_box | box).area());
        const double overlap = union_area > 0.0 ? intersection / union_area : 0.0;
        const cv::Point2d center(blob.x + blob.width / 2.0, blob.y + blob.height / 2.0);
        const double distance = cv::norm(center - previous_center);
        const double size_ratio = previous.area > 0.0
                                      ? blob.area / previous.area
                                      : 1.0;
        if (size_ratio < 0.2 || size_ratio > 5.0 ||
            (overlap < 0.05 && distance > max_distance)) {
            continue;
        }
        const double score = overlap >= 0.05
                                 ? 2.0 + overlap
                                 : 1.0 - distance / max_distance;
        if (score > best_score) {
            best_score = score;
            best_index = static_cast<int>(i);
        }
    }
    return best_index;
}

std::vector<vision::Blob> smoothBlobDetections(
    const std::vector<vision::Blob>& current,
    const std::vector<vision::Blob>& previous) {
    std::vector<vision::Blob> smoothed = current;
    std::vector<bool> used(previous.size(), false);
    constexpr double new_frame_weight = 0.3;
    for (auto& blob : smoothed) {
        std::vector<vision::Blob> candidates;
        std::vector<std::size_t> candidate_indices;
        for (std::size_t i = 0; i < previous.size(); ++i) {
            if (!used[i]) {
                candidates.push_back(previous[i]);
                candidate_indices.push_back(i);
            }
        }
        const int match = findTrackedBlob(candidates, blob);
        if (match < 0) {
            continue;
        }
        const std::size_t previous_index = candidate_indices[static_cast<std::size_t>(match)];
        used[previous_index] = true;
        const auto& old = previous[previous_index];
        const auto blend = [new_frame_weight](int old_value, int new_value) {
            return static_cast<int>(std::lround(old_value * (1.0 - new_frame_weight) +
                                                new_value * new_frame_weight));
        };
        blob.x = blend(old.x, blob.x);
        blob.y = blend(old.y, blob.y);
        blob.width = std::max(1, blend(old.width, blob.width));
        blob.height = std::max(1, blend(old.height, blob.height));
        blob.area = old.area * (1.0 - new_frame_weight) + blob.area * new_frame_weight;
    }
    return smoothed;
}

}  // namespace

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (!sidebar_) {
        return;
    }
    const int width = event->size().width();
    const int sidebar_width = width >= 1400 ? 238 : width >= 1100 ? 190 : 150;
    sidebar_->setFixedWidth(sidebar_width);
    if (top_bar_widget_) {
        top_bar_widget_->setMinimumWidth(std::max(320, width - sidebar_width));
    }
}

MainWindow::MainWindow(QWidget* parent, bool start_camera, QString database_path, bool require_login)
    : QMainWindow(parent), require_login_(require_login) {
    if (require_login_) {
        current_role_.clear();
    }
    setObjectName("industrialVisionMainWindow");
    setWindowTitle("IndustrialVision | Inspection Station");
    setMinimumSize(800, 600);
    resize(1600, 1000);

    auto* shell = new QWidget(this);
    shell->setObjectName("applicationShell");
    auto* shell_layout = new QHBoxLayout(shell);
    shell_layout->setContentsMargins(0, 0, 0, 0);
    shell_layout->setSpacing(0);

    sidebar_ = new QWidget(shell);
    auto* sidebar = sidebar_;
    sidebar->setObjectName("sidebar");
    sidebar->setMinimumWidth(150);
    sidebar->setMaximumWidth(238);
    auto* sidebar_layout = new QVBoxLayout(sidebar);
    sidebar_layout->setContentsMargins(18, 22, 18, 18);
    sidebar_layout->setSpacing(8);

    auto* brand = new QLabel("INDUSTRIAL\nVISION", sidebar);
    brand->setObjectName("brand");
    brand->setMinimumHeight(72);
    sidebar_layout->addWidget(brand);

    auto* station_label = new QLabel("INSPECTION STATION", sidebar);
    station_label->setObjectName("eyebrow");
    sidebar_layout->addWidget(station_label);

    const QStringList navigation_names = {
        "Production", "Recipe Library", "Engineer Lab", "Inspection History", "Diagnostics", "Administration"
    };
    const QStringList navigation_ids = {
        "navProduction", "navRecipes", "navEngineer", "navHistory", "navDiagnostics", "navAdministration"
    };
    for (int index = 0; index < navigation_names.size(); ++index) {
        auto* button = makeNavigationButton(navigation_names[index], navigation_ids[index], sidebar);
        sidebar_layout->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, index] { navigateTo(index); });
    }

    sidebar_layout->addStretch();
    session_label_ = new QLabel(sidebar);
    session_label_->setObjectName("sessionLabel");
    session_label_->setWordWrap(true);
    session_label_->setVisible(require_login_);
    sidebar_layout->addWidget(session_label_);
    logout_button_ = new QPushButton("Sign Out", sidebar);
    logout_button_->setObjectName("logoutButton");
    logout_button_->setVisible(require_login_);
    sidebar_layout->addWidget(logout_button_);
    connect(logout_button_, &QPushButton::clicked, this, [this] { signOut(); });
    auto* build_label = new QLabel("LOCAL • OFFLINE CAPABLE", sidebar);
    build_label->setObjectName("sidebarFootnote");
    sidebar_layout->addWidget(build_label);

    auto* content = new QWidget(shell);
    content->setObjectName("contentArea");
    content_layout_ = new QVBoxLayout(content);
    auto* content_layout = content_layout_;
    content_layout->setContentsMargins(14, 10, 14, 12);
    content_layout->setSpacing(8);

    top_bar_widget_ = new QWidget(content);
    auto* top_bar = new QHBoxLayout(top_bar_widget_);
    top_bar->setContentsMargins(0, 0, 0, 0);
    auto* station_title = new QLabel("Inspection Station", top_bar_widget_);
    station_title->setObjectName("stationTitle");
    top_bar->addWidget(station_title);
    top_bar->addStretch();
    auto* connection_status = new QLabel("SYSTEM  •  LOCAL", top_bar_widget_);
    connection_status->setObjectName("systemBadge");
    top_bar->addWidget(connection_status);
    ui_scale_selector_ = new QComboBox(top_bar_widget_);
    ui_scale_selector_->setObjectName("uiScaleSelector");
    ui_scale_selector_->addItem("UI 100%", 1.0);
    ui_scale_selector_->addItem("UI 90%", 0.9);
    ui_scale_selector_->addItem("UI 80%", 0.8);
    top_bar->addWidget(ui_scale_selector_);
    connect(ui_scale_selector_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this](int index) {
                if (index >= 0) {
                    applyUiScale(ui_scale_selector_->itemData(index).toDouble());
                }
            });
    content_layout->addWidget(top_bar_widget_);

    pages_ = new QStackedWidget(content);
    pages_->setObjectName("mainPages");
    content_layout->addWidget(pages_, 1);
    shell_layout->addWidget(sidebar);
    shell_layout->addWidget(content, 1);
    setCentralWidget(shell);

    auto* production_page = new QWidget(pages_);
    auto* production_layout = new QVBoxLayout(production_page);
    production_layout->setContentsMargins(0, 0, 0, 0);
    production_layout->setSpacing(4);

    auto* readiness_card = makeCard(production_page);
    auto* readiness_layout = new QVBoxLayout(readiness_card);
    readiness_layout->setContentsMargins(6, 6, 6, 6);
    readiness_layout->setSpacing(4);
    auto* camera_status_row = new QHBoxLayout();
    camera_status_ = new QLabel("Starting libcamera…", readiness_card);
    camera_status_->setObjectName("cameraStatus");
    camera_status_row->addWidget(camera_status_, 1);
    production_navigation_button_ = new QPushButton("MENU", readiness_card);
    production_navigation_button_->setObjectName("productionNavigationButton");
    production_navigation_button_->setMinimumHeight(28);
    camera_status_row->addWidget(production_navigation_button_);
    readiness_layout->addLayout(camera_status_row);
    auto* camera_device_row = new QHBoxLayout();
    camera_device_selector_ = new QComboBox(readiness_card);
    camera_device_selector_->setObjectName("cameraDeviceSelector");
    camera_device_selector_->setMinimumWidth(280);
    camera_device_selector_->addItem("No video input available");
    auto* refresh_camera_devices_button = new QPushButton("Refresh devices", readiness_card);
    refresh_camera_devices_button->setObjectName("refreshCameraDevicesButton");
    camera_device_row->addWidget(new QLabel("Video input", readiness_card));
    camera_device_row->addWidget(camera_device_selector_, 1);
    camera_device_row->addWidget(refresh_camera_devices_button);
    auto* scan_controls = new QHBoxLayout();
    barcode_input_ = new QLineEdit(readiness_card);
    barcode_input_->setObjectName("barcodeInput");
    barcode_input_->setPlaceholderText("Scan serial / barcode, then press Enter");
    barcode_input_->setMinimumWidth(140);
    production_recipe_selector_ = new QComboBox(readiness_card);
    production_recipe_selector_->setObjectName("productionRecipeSelector");
    production_recipe_selector_->setMinimumWidth(240);
    production_recipe_selector_->setVisible(false);
    production_recipe_selector_->setEnabled(false);
    auto* inspect_button = new QPushButton("Run Engineering Test", readiness_card);
    inspect_button->setObjectName("runProductionInspectionButton");
    auto* tray_button = new QPushButton("Run Tray Test", readiness_card);
    tray_button->setObjectName("runTrayInspectionButton");
    auto* resume_button = new QPushButton("Resume Live", readiness_card);
    resume_button->setObjectName("resumeLiveButton");
    production_details_toggle_ = new QCheckBox("Details", readiness_card);
    production_details_toggle_->setObjectName("productionDetailsToggle");
    production_details_toggle_->setToolTip(
        "Show or hide inspection results and engineering diagnostics beside the camera.");
    scan_controls->addWidget(barcode_input_, 1);
    scan_controls->addWidget(inspect_button);
    scan_controls->addWidget(tray_button);
    scan_controls->addWidget(resume_button);
    scan_controls->addWidget(production_details_toggle_);
    readiness_layout->addLayout(scan_controls);
    production_result_ = new QLabel(
        "Engineering test mode only — no production acceptance decision is made.",
        readiness_card);
    production_result_->setObjectName("productionResult");
    production_result_->setWordWrap(true);
    production_result_->setTextFormat(Qt::PlainText);
    production_recipe_summary_ = new QLabel("No active inspection recipe", readiness_card);
    production_recipe_summary_->setObjectName("productionRecipeSummary");
    production_recipe_summary_->setWordWrap(true);
    retest_button_ = new QPushButton("Retest", readiness_card);
    retest_button_->setObjectName("productionRetestButton");
    retest_button_->setEnabled(false);
    scan_controls->addWidget(retest_button_);
    production_splitter_ = new QSplitter(Qt::Horizontal, readiness_card);
    production_splitter_->setObjectName("productionInspectionSplitter");
    production_info_panel_ = new QWidget(production_splitter_);
    production_info_panel_->setObjectName("productionInfoPanel");
    auto* production_info_layout = new QVBoxLayout(production_info_panel_);
    production_info_layout->setContentsMargins(2, 2, 2, 2);
    production_info_layout->setSpacing(4);
    production_info_layout->addWidget(production_recipe_summary_);
    production_info_layout->addWidget(production_result_);
    production_rules_table_ = new QTableWidget(readiness_card);
    production_rules_table_->setObjectName("productionRulesTable");
    production_rules_table_->setColumnCount(8);
    production_rules_table_->setHorizontalHeaderLabels(
        {"Inspection", "Required object", "Similarity", "Position deviation", "Required state",
         "Recognized state", "Result", "Reason"});
    production_rules_table_->horizontalHeader()->setStretchLastSection(true);
    production_rules_table_->setMaximumHeight(170);
    production_rules_table_->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    production_rules_table_->horizontalHeader()->setStretchLastSection(true);
    production_rules_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    production_rules_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    production_rules_table_->verticalHeader()->setVisible(false);
    production_info_layout->addWidget(production_rules_table_, 1);
    production_results_scroll_ = new QScrollArea(production_info_panel_);
    production_results_scroll_->setObjectName("productionResultsScroll");
    production_results_scroll_->setWidgetResizable(true);
    production_results_scroll_->setFrameShape(QFrame::NoFrame);
    production_card_container_ = new QWidget(production_results_scroll_);
    production_card_container_->setObjectName("productionCardContainer");
    auto* card_layout = new QVBoxLayout(production_card_container_);
    card_layout->setContentsMargins(4, 4, 4, 4);
    card_layout->addStretch();
    production_results_scroll_->setWidget(production_card_container_);
    production_info_layout->addWidget(production_results_scroll_, 1);
    auto* diagnostics_group = new QGroupBox("Engineering diagnostics", production_info_panel_);
    diagnostics_group->setCheckable(true);
    diagnostics_group->setChecked(false);
    diagnostics_group->setObjectName("productionDiagnosticsGroup");
    auto* production_diagnostics_layout = new QVBoxLayout(diagnostics_group);
    production_diagnostics_ = new QLabel(diagnostics_group);
    production_diagnostics_->setObjectName("productionDiagnostics");
    production_diagnostics_->setWordWrap(true);
    production_diagnostics_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    production_diagnostics_layout->addWidget(production_diagnostics_);
    production_diagnostics_->setVisible(false);
    connect(diagnostics_group, &QGroupBox::toggled, production_diagnostics_, &QWidget::setVisible);
    production_info_layout->addWidget(diagnostics_group);
    camera_preview_ = new CameraPreview(production_splitter_);
    camera_preview_->setText("Waiting for camera frame");
    camera_preview_->setObjectName("cameraPreview");
    camera_preview_->setMinimumSize(480, 360);
    camera_preview_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    camera_preview_->setAlignment(Qt::AlignCenter);
    camera_preview_->setScaledContents(false);
    production_splitter_->addWidget(production_info_panel_);
    production_splitter_->addWidget(camera_preview_);
    production_splitter_->setStretchFactor(0, 3);
    production_splitter_->setStretchFactor(1, 7);
    production_info_panel_->setMinimumWidth(280);
    production_splitter_->setSizes({360, 840});
    production_info_panel_->hide();
    readiness_layout->addLayout(camera_device_row);
    readiness_layout->addWidget(production_splitter_, 1);
    production_layout->addWidget(readiness_card, 1);
    pages_->addWidget(production_page);
    connect(inspect_button, &QPushButton::clicked, this, &MainWindow::runProductionInspection);
    connect(tray_button, &QPushButton::clicked, this, &MainWindow::runTrayInspection);
    connect(retest_button_, &QPushButton::clicked, this, &MainWindow::runProductionRetest);
    connect(barcode_input_, &QLineEdit::returnPressed, this, &MainWindow::runProductionInspection);
    connect(resume_button, &QPushButton::clicked, this, &MainWindow::resumeLivePreview);
    connect(production_details_toggle_, &QCheckBox::toggled, this, [this](bool visible) {
        if (!production_splitter_ || !production_info_panel_) {
            return;
        }
        production_info_panel_->setVisible(visible);
        if (visible) {
            production_splitter_->setSizes({360, 840});
        } else {
            production_splitter_->setSizes({0, production_splitter_->width()});
        }
    });
    connect(production_recipe_selector_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &MainWindow::updateProductionPreview);
    connect(production_recipe_selector_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &MainWindow::refreshProductionRuleSummary);
    connect(camera_device_selector_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &MainWindow::selectCameraDevice);
    connect(refresh_camera_devices_button, &QPushButton::clicked,
            this, &MainWindow::refreshCameraDevices);
    connect(production_navigation_button_, &QPushButton::clicked, this, [this] {
        production_navigation_expanded_ = !production_navigation_expanded_;
        sidebar_->setVisible(production_navigation_expanded_);
        top_bar_widget_->setVisible(production_navigation_expanded_);
        content_layout_->setContentsMargins(
            production_navigation_expanded_ ? 14 : 0,
            production_navigation_expanded_ ? 10 : 0,
            production_navigation_expanded_ ? 14 : 0,
            production_navigation_expanded_ ? 12 : 0);
        production_navigation_button_->setText(production_navigation_expanded_ ? "HIDE MENU" : "MENU");
    });

    auto* recipe_page = new QWidget(pages_);
    auto* recipe_layout = new QVBoxLayout(recipe_page);
    recipe_layout->setContentsMargins(0, 0, 0, 0);
    recipe_layout->setSpacing(18);
    recipe_layout->addWidget(makeSectionTitle("Recipe Library", recipe_page));
    recipe_notice_ = new QLabel(
        "Connecting to local recipe storage…",
        recipe_page);
    recipe_notice_->setObjectName("subtleMessage");
    recipe_notice_->setWordWrap(true);
    recipe_layout->addWidget(recipe_notice_);

    recipes_table_ = new QTableWidget(recipe_page);
    recipes_table_->setObjectName("recipesTable");
    recipes_table_->setColumnCount(5);
    recipes_table_->setHorizontalHeaderLabels({"Recipe", "Product", "Product ID", "Version", "Rules"});
    recipes_table_->horizontalHeader()->setStretchLastSection(true);
    recipes_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    recipes_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    recipes_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    recipes_table_->verticalHeader()->setVisible(false);
    recipe_layout->addWidget(recipes_table_, 1);

    auto* recipe_actions = new QHBoxLayout();
    auto* create_recipe_button = new QPushButton("New Recipe", recipe_page);
    create_recipe_button->setObjectName("createRecipeButton");
    create_recipe_button->setMinimumHeight(44);
    auto* import_recipe_button = new QPushButton("Import JSON", recipe_page);
    import_recipe_button->setObjectName("importRecipeButton");
    import_recipe_button->setMinimumHeight(44);
    auto* export_recipe_button = new QPushButton("Export Selected", recipe_page);
    export_recipe_button->setObjectName("exportRecipeButton");
    export_recipe_button->setMinimumHeight(44);
    auto* archive_recipe_button = new QPushButton("Delete Selected", recipe_page);
    archive_recipe_button->setToolTip("Deletes the checked recipe versions, or the highlighted row when none are checked.");
    archive_recipe_button->setObjectName("archiveRecipeButton");
    archive_recipe_button->setMinimumHeight(44);
    recipe_actions->addWidget(create_recipe_button);
    recipe_actions->addWidget(import_recipe_button);
    recipe_actions->addWidget(export_recipe_button);
    recipe_actions->addWidget(archive_recipe_button);
    recipe_actions->addStretch();
    recipe_layout->addLayout(recipe_actions);
    connect(create_recipe_button, &QPushButton::clicked, this, &MainWindow::createRecipe);
    connect(import_recipe_button, &QPushButton::clicked, this, &MainWindow::importRecipe);
    connect(export_recipe_button, &QPushButton::clicked, this, &MainWindow::exportSelectedRecipe);
    connect(archive_recipe_button, &QPushButton::clicked, this, &MainWindow::archiveSelectedRecipe);
    pages_->addWidget(recipe_page);

    auto* engineer_page = new QWidget(pages_);
    auto* engineer_layout = new QVBoxLayout(engineer_page);
    engineer_layout->setContentsMargins(0, 0, 0, 0);
    auto* engineer_tabs = new QTabWidget(engineer_page);
    engineer_tabs->setObjectName("engineerTabs");

    auto* vision_tab = new QWidget(engineer_tabs);
    auto* vision_layout = new QVBoxLayout(vision_tab);
    auto* vision_actions = new QHBoxLayout();
    vision_algorithm_selector_ = new QComboBox(vision_tab);
    vision_algorithm_selector_->setObjectName("visionAlgorithm");
    vision_algorithm_selector_->addItem("HSV color segmentation", "hsv_color_segmentation");
    vision_algorithm_selector_->addItem("Sampled background removal", "background_color_segmentation");
    vision_algorithm_selector_->addItem("Binary threshold", "binary_threshold");
    vision_algorithm_selector_->addItem("Canny edge detection", "canny_edge_detection");
    vision_algorithm_selector_->addItem("Morphology open", "morphology_open");
    vision_algorithm_selector_->addItem("Morphology close", "morphology_close");
    vision_algorithm_selector_->addItem("Contour detection", "contour_detection");
    vision_display_mode_ = new QComboBox(vision_tab);
    vision_display_mode_->setObjectName("visionDisplayMode");
    vision_display_mode_->addItem("Overlay", "overlay");
    vision_display_mode_->addItem("Binary mask", "mask");
    auto* load_image_button = new QPushButton("Load Test Image", vision_tab);
    load_image_button->setObjectName("loadVisionImageButton");
    auto* use_live_camera_button = new QPushButton("Use Live Camera", vision_tab);
    use_live_camera_button->setObjectName("useLiveCameraButton");
    use_live_camera_button->setToolTip("Return to the latest camera frame after loading a test image.");
    auto* run_vision_button = new QPushButton("Analyze Image", vision_tab);
    run_vision_button->setObjectName("runVisionButton");
    vision_live_feedback_ = new QCheckBox("Live feedback", vision_tab);
    vision_live_feedback_->setObjectName("visionLiveFeedback");
    vision_live_feedback_->setChecked(true);
    vision_actions->addWidget(new QLabel("OpenCV tool", vision_tab));
    vision_actions->addWidget(vision_algorithm_selector_, 1);
    vision_actions->addWidget(new QLabel("View", vision_tab));
    vision_actions->addWidget(vision_display_mode_);
    vision_actions->addWidget(vision_live_feedback_);
    vision_actions->addWidget(load_image_button);
    vision_actions->addWidget(use_live_camera_button);
    vision_actions->addWidget(run_vision_button);
    vision_layout->addLayout(vision_actions);

    vision_preview_ = new VisionPreview(vision_tab);
    vision_preview_->setObjectName("visionPreview");
    vision_preview_->setMinimumSize(360, 220);
    vision_preview_->setAlignment(Qt::AlignCenter);
    vision_preview_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    vision_preview_->setText("Load a test image or use the latest live camera frame.");
    vision_preview_->setImageClickHandler(
        [this](const QPoint& position) { selectVisionObjectAt(position); });
    vision_layout->addWidget(vision_preview_, 3);
    auto* quick_vision_actions = new QHBoxLayout();
    suggest_vision_button_ = new QPushButton("Suggest Settings…", vision_tab);
    suggest_vision_button_->setObjectName("suggestVisionSettingsButton");
    suggest_vision_button_->setToolTip(
        "Click one target and one background patch; receive an editable segmentation suggestion.");
    auto* capture_frame_button = new QPushButton("Capture Current Frame", vision_tab);
    capture_frame_button->setObjectName("captureVisionFrameButton");
    capture_frame_button->setToolTip(
        "Freeze the current live image so a moving object can be selected and analyzed.");
    auto* sample_background_button = new QPushButton("Sample Background…", vision_tab);
    sample_background_button->setObjectName("sampleBackgroundButton");
    sample_background_button->setToolTip(
        "Click a clear background area; the app samples a small neighborhood and separates foreground colors.");
    quick_vision_actions->addWidget(suggest_vision_button_);
    quick_vision_actions->addWidget(capture_frame_button);
    quick_vision_actions->addWidget(sample_background_button);
    quick_vision_actions->addStretch();
    vision_layout->addLayout(quick_vision_actions);
    vision_assist_status_ = new QLabel(
        "Smart assist is ready. Click Suggest Settings, then select a target and a separate background patch.",
        vision_tab);
    vision_assist_status_->setObjectName("visionAssistStatus");
    vision_assist_status_->setWordWrap(true);
    vision_assist_status_->setProperty("active", false);
    vision_layout->addWidget(vision_assist_status_);
    connect(suggest_vision_button_, &QPushButton::clicked,
            this, &MainWindow::beginVisionSuggestion);
    connect(capture_frame_button, &QPushButton::clicked, this, [this] {
        if (latest_camera_image_.isNull()) {
            vision_result_->setText("No live frame is available to capture yet.");
            return;
        }
        selected_vision_image_ = latest_camera_image_.copy();
        preview_click_mode_ = PreviewClickMode::SelectObject;
        displayed_blobs_.clear();
        has_selected_vision_blob_ = false;
        selected_blob_missed_frames_ = 0;
        vision_zoom_to_selection_ = false;
        vision_preview_->setImage(selected_vision_image_);
        vision_result_->setText(
            "Live frame captured. Select a contour or adjust segmentation; choose Use Live Camera to resume.");
        runVisionTest();
    });
    connect(sample_background_button, &QPushButton::clicked, this, [this] {
        const QImage source = !selected_vision_image_.isNull()
                                  ? selected_vision_image_ : latest_camera_image_;
        if (source.isNull()) {
            vision_result_->setText("Load an image or wait for a live frame before sampling the background.");
            return;
        }
        preview_click_mode_ = PreviewClickMode::SampleBackground;
        vision_result_->setText(
            "Background sampling: click a clear background area in the preview.");
    });

    auto* vision_details_scroll = new QScrollArea(vision_tab);
    vision_details_scroll->setObjectName("visionDetailsScroll");
    vision_details_scroll->setWidgetResizable(true);
    vision_details_scroll->setFrameShape(QFrame::NoFrame);
    auto* vision_details = new QWidget(vision_details_scroll);
    auto* vision_details_layout = new QVBoxLayout(vision_details);
    vision_details_layout->setContentsMargins(2, 2, 2, 2);
    vision_details_layout->setSpacing(6);
    vision_details_scroll->setWidget(vision_details);
    vision_layout->addWidget(vision_details_scroll, 2);

    auto* color_group = new QGroupBox("Color range", vision_tab);
    auto* color_layout = new QGridLayout(color_group);
    color_layout->setVerticalSpacing(6);
    color_layout->setHorizontalSpacing(10);
    hue_min_ = makeSpinBox(0, 179, 0, vision_tab);
    hue_min_->setObjectName("visionHueMin");
    hue_max_ = makeSpinBox(0, 179, 10, vision_tab);
    hue_max_->setObjectName("visionHueMax");
    saturation_min_ = makeSpinBox(0, 255, 100, vision_tab);
    saturation_max_ = makeSpinBox(0, 255, 255, vision_tab);
    value_min_ = makeSpinBox(0, 255, 100, vision_tab);
    value_max_ = makeSpinBox(0, 255, 255, vision_tab);
    const std::array<std::pair<QString, QWidget*>, 6> color_controls{{
        {"Hue min", hue_min_}, {"Hue max", hue_max_},
        {"Saturation min", saturation_min_}, {"Saturation max", saturation_max_},
        {"Value min", value_min_}, {"Value max", value_max_},
    }};
    for (std::size_t i = 0; i < color_controls.size(); ++i) {
        color_layout->addWidget(
            makeDialControl(color_controls[i].first, color_controls[i].second, vision_tab),
            static_cast<int>(i / 2), static_cast<int>(i % 2));
    }
    vision_details_layout->addWidget(color_group);

    auto* edge_group = new QGroupBox("Edge detection", vision_tab);
    auto* edge_layout = new QGridLayout(edge_group);
    edge_layout->setVerticalSpacing(6);
    edge_layout->setHorizontalSpacing(10);
    threshold_ = makeSpinBox(0, 255, 128, vision_tab);
    canny_low_ = makeSpinBox(0, 1024, 60, vision_tab);
    canny_high_ = makeSpinBox(1, 2048, 160, vision_tab);
    morphology_kernel_ = makeSpinBox(1, 31, 3, vision_tab);
    morphology_kernel_->setSingleStep(2);
    const std::array<std::pair<QString, QWidget*>, 4> edge_controls{{
        {"Gray threshold", threshold_}, {"Canny low", canny_low_},
        {"Canny high", canny_high_}, {"Morphology kernel", morphology_kernel_},
    }};
    for (std::size_t i = 0; i < edge_controls.size(); ++i) {
        edge_layout->addWidget(
            makeDialControl(edge_controls[i].first, edge_controls[i].second, vision_tab),
            static_cast<int>(i / 2), static_cast<int>(i % 2));
    }
    vision_details_layout->addWidget(edge_group);

    auto* analysis_group = new QGroupBox("Detection limits", vision_tab);
    auto* analysis_layout = new QGridLayout(analysis_group);
    analysis_layout->setVerticalSpacing(6);
    analysis_layout->setHorizontalSpacing(10);
    contour_area_ = new QDoubleSpinBox(vision_tab);
    contour_area_->setObjectName("visionContourArea");
    contour_area_->setRange(0.0, 100000000.0);
    contour_area_->setDecimals(1);
    contour_area_->setValue(50.0);
    max_objects_ = makeSpinBox(0, 100000, 0, vision_tab);
    max_objects_->setObjectName("visionMaxObjects");
    max_objects_->setSpecialValueText("Unlimited");
    const std::array<std::pair<QString, QWidget*>, 2> analysis_controls{{
        {"Minimum blob area (px²)", contour_area_},
        {"Maximum objects (0 = unlimited)", max_objects_},
    }};
    for (std::size_t i = 0; i < analysis_controls.size(); ++i) {
        analysis_layout->addWidget(
            makeDialControl(analysis_controls[i].first, analysis_controls[i].second, vision_tab),
            0, static_cast<int>(i));
    }
    vision_details_layout->addWidget(analysis_group);
    vision_invert_ = new QCheckBox("Invert foreground mask", vision_tab);
    vision_invert_->setObjectName("visionInvertMask");
    auto* segmentation_adjustments = new QHBoxLayout();
    background_tolerance_spin_ = makeSpinBox(1, 128, 24, vision_tab);
    background_tolerance_spin_->setObjectName("visionBackgroundTolerance");
    background_tolerance_spin_->setToolTip(
        "Maximum per-channel Lab color difference from the sampled background. "
        "Increase it for uneven backgrounds; decrease it if background areas are detected as objects.");
    QWidget* background_tolerance_control = makeDialControl(
        "Background tolerance (Lab)", background_tolerance_spin_, vision_tab);
    segmentation_adjustments->addWidget(vision_invert_);
    segmentation_adjustments->addWidget(background_tolerance_control);
    segmentation_adjustments->addStretch();
    vision_details_layout->addLayout(segmentation_adjustments);
    auto* roi_controls = new QHBoxLayout();
    roi_enabled_ = new QCheckBox("Limit to ROI", vision_tab);
    roi_enabled_->setObjectName("visionRoiEnabled");
    roi_visible_ = new QCheckBox("Show ROI overlay", vision_tab);
    roi_visible_->setObjectName("visionRoiVisible");
    roi_visible_->setChecked(true);
    roi_visible_->setToolTip(
        "Draw the selected recipe ROI on the Production preview, Engineer Lab preview, and saved inspection images.");
    roi_x_ = makeSpinBox(0, 100000, 0, vision_tab);
    roi_x_->setObjectName("visionRoiX");
    roi_y_ = makeSpinBox(0, 100000, 0, vision_tab);
    roi_y_->setObjectName("visionRoiY");
    roi_width_ = makeSpinBox(1, 100000, 640, vision_tab);
    roi_width_->setObjectName("visionRoiWidth");
    roi_height_ = makeSpinBox(1, 100000, 480, vision_tab);
    roi_height_->setObjectName("visionRoiHeight");
    roi_controls->addWidget(roi_enabled_);
    roi_controls->addWidget(roi_visible_);
    roi_controls->addWidget(new QLabel("X", vision_tab));
    roi_controls->addWidget(roi_x_);
    roi_controls->addWidget(new QLabel("Y", vision_tab));
    roi_controls->addWidget(roi_y_);
    roi_controls->addWidget(new QLabel("Width", vision_tab));
    roi_controls->addWidget(roi_width_);
    roi_controls->addWidget(new QLabel("Height", vision_tab));
    roi_controls->addWidget(roi_height_);
    roi_controls->addStretch();
    vision_details_layout->addLayout(roi_controls);
    auto* box_style_controls = new QHBoxLayout();
    box_color_selector_ = new QComboBox(vision_tab);
    box_color_selector_->setObjectName("visionBoxColor");
    const std::array<std::pair<QString, QString>, 6> box_colors{{
        {"Green", "#3cdc78"}, {"Blue", "#2080ff"}, {"Red", "#f04444"},
        {"Yellow", "#ffd020"}, {"Purple", "#a060e8"}, {"White", "#ffffff"}
    }};
    for (const auto& [name, color] : box_colors) {
        box_color_selector_->addItem(name, color);
    }
    box_fill_opacity_ = makeSpinBox(0, 100, 0, vision_tab);
    box_fill_opacity_->setObjectName("visionBoxFillOpacity");
    box_fill_opacity_->setSuffix("%");
    box_fill_opacity_->setToolTip(
        "0% draws an outline only; 100% fills the detected box with a solid color.");
    box_style_controls->addWidget(new QLabel("Detection box color", vision_tab));
    box_style_controls->addWidget(box_color_selector_);
    box_style_controls->addWidget(new QLabel("Fill opacity", vision_tab));
    box_style_controls->addWidget(box_fill_opacity_);
    box_style_controls->addStretch();
    vision_details_layout->addLayout(box_style_controls);
    auto* roi_help = new QLabel(
        "Limit to ROI changes which pixels are analyzed. Show ROI overlay only controls the outline; the outline does not change detection.",
        vision_tab);
    roi_help->setObjectName("subtleMessage");
    roi_help->setWordWrap(true);
    vision_details_layout->addWidget(roi_help);
    vision_settings_summary_ = new QLabel(vision_tab);
    vision_settings_summary_->setObjectName("visionLiveSettings");
    vision_settings_summary_->setWordWrap(true);
    vision_settings_summary_->setMaximumHeight(55);
    vision_details_layout->addWidget(vision_settings_summary_);
    objects_table_ = new QTableWidget(vision_tab);
    objects_table_->setObjectName("detectedObjectsTable");
    objects_table_->setColumnCount(7);
    objects_table_->setHorizontalHeaderLabels({"Detection", "X", "Y", "Bounds", "Area px²", "Corners", "Circularity"});
    objects_table_->horizontalHeader()->setStretchLastSection(true);
    objects_table_->setMaximumHeight(150);
    objects_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    objects_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    objects_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    objects_table_->verticalHeader()->setVisible(false);
    vision_details_layout->addWidget(objects_table_);
    auto* object_actions = new QHBoxLayout();
    auto* use_roi_button = new QPushButton("Use Selected Object as ROI", vision_tab);
    use_roi_button->setObjectName("useObjectRoiButton");
    auto* save_object_button = new QPushButton("Save Selected as Named Object…", vision_tab);
    save_object_button->setObjectName("saveNamedObjectButton");
    auto* save_region_button = new QPushButton("Save Current ROI as Named Region…", vision_tab);
    save_region_button->setObjectName("saveNamedRegionButton");
    auto* presence_rule_button = new QPushButton("Add Presence Rule", vision_tab);
    presence_rule_button->setObjectName("addPresenceRuleButton");
    auto* count_rule_button = new QPushButton("Add Count Rule…", vision_tab);
    count_rule_button->setObjectName("addCountRuleButton");
    auto* calibrate_scale_button = new QPushButton("Calibrate Physical Scale…", vision_tab);
    calibrate_scale_button->setObjectName("calibratePhysicalScaleButton");
    auto* mark_landmark_button = new QPushButton("Mark Landmark on Selected Object…", vision_tab);
    mark_landmark_button->setObjectName("markObjectLandmarkButton");
    auto* save_settings_button = new QPushButton("Save Vision Settings to Recipe", vision_tab);
    save_settings_button->setObjectName("saveVisionSettingsButton");
    auto* zoom_selected_button = new QPushButton("Zoom to Selected", vision_tab);
    zoom_selected_button->setObjectName("zoomSelectedObjectButton");
    auto* fit_image_button = new QPushButton("Fit Image", vision_tab);
    fit_image_button->setObjectName("fitVisionImageButton");
    object_tracking_lock_ = new QCheckBox("Hold focus through brief misses", vision_tab);
    object_tracking_lock_->setObjectName("holdSelectedObjectCheckBox");
    object_tracking_lock_->setChecked(true);
    object_tracking_lock_->setToolTip(
        "Keep the selected object's focus for up to eight analysis frames if detection briefly drops.");
    auto* zoom_controls = new QHBoxLayout();
    zoom_controls->addWidget(zoom_selected_button);
    zoom_controls->addWidget(fit_image_button);
    zoom_controls->addWidget(object_tracking_lock_);
    zoom_controls->addStretch();
    object_actions->addWidget(use_roi_button);
    object_actions->addWidget(save_object_button);
    object_actions->addWidget(save_region_button);
    object_actions->addWidget(presence_rule_button);
    object_actions->addWidget(count_rule_button);
    object_actions->addWidget(calibrate_scale_button);
    object_actions->addWidget(mark_landmark_button);
    object_actions->addWidget(save_settings_button);
    object_actions->addStretch();
    vision_details_layout->addLayout(object_actions);
    vision_details_layout->addLayout(zoom_controls);
    auto* definitions_layout = new QHBoxLayout();
    object_profiles_table_ = new QTableWidget(vision_tab);
    object_profiles_table_->setObjectName("namedObjectProfilesTable");
    object_profiles_table_->setColumnCount(5);
    object_profiles_table_->setHorizontalHeaderLabels(
        {"Named object", "Detection source", "Shape constraints", "Size / score gate", "Current detections"});
    object_profiles_table_->horizontalHeader()->setStretchLastSection(true);
    object_profiles_table_->setMaximumHeight(110);
    object_profiles_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    object_profiles_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    object_profiles_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    object_profiles_table_->verticalHeader()->setVisible(false);
    named_regions_table_ = new QTableWidget(vision_tab);
    named_regions_table_->setObjectName("namedRegionsTable");
    named_regions_table_->setColumnCount(6);
    named_regions_table_->setHorizontalHeaderLabels({"Named region", "X", "Y", "Width", "Height", "Reference px"});
    named_regions_table_->horizontalHeader()->setStretchLastSection(true);
    named_regions_table_->setMaximumHeight(110);
    named_regions_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    named_regions_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    named_regions_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    named_regions_table_->verticalHeader()->setVisible(false);
    definitions_layout->addWidget(object_profiles_table_, 3);
    definitions_layout->addWidget(named_regions_table_, 2);
    vision_details_layout->addLayout(definitions_layout);
    auto* definitions_actions = new QHBoxLayout();
    auto* edit_object_button = new QPushButton("Edit Selected Type…", vision_tab);
    edit_object_button->setObjectName("editNamedObjectButton");
    auto* remove_object_button = new QPushButton("Delete Selected Type", vision_tab);
    remove_object_button->setObjectName("removeNamedObjectButton");
    auto* remove_region_button = new QPushButton("Delete Selected Region", vision_tab);
    remove_region_button->setObjectName("removeNamedRegionButton");
    auto* definitions_help = new QLabel(
        "Select a saved row to edit or delete it. Saving a region with the same name updates its bounds.",
        vision_tab);
    definitions_help->setObjectName("subtleMessage");
    definitions_help->setWordWrap(true);
    definitions_actions->addWidget(edit_object_button);
    definitions_actions->addWidget(remove_object_button);
    definitions_actions->addWidget(remove_region_button);
    definitions_actions->addWidget(definitions_help, 1);
    vision_details_layout->addLayout(definitions_actions);
    vision_result_ = new QLabel("No analysis run yet.", vision_tab);
    vision_result_->setObjectName("visionResult");
    vision_result_->setWordWrap(true);
    vision_details_layout->addWidget(vision_result_);
    connect(load_image_button, &QPushButton::clicked, this, &MainWindow::loadVisionImage);
    connect(use_live_camera_button, &QPushButton::clicked, this, [this] {
        selected_vision_image_ = QImage();
        preview_click_mode_ = PreviewClickMode::SelectObject;
        displayed_blobs_.clear();
        has_selected_vision_blob_ = false;
        selected_blob_missed_frames_ = 0;
        vision_zoom_to_selection_ = false;
        if (latest_camera_image_.isNull()) {
            vision_result_->setText("Waiting for a live camera frame.");
            vision_preview_->setText("Waiting for camera frame");
            return;
        }
        vision_result_->setText("Using the latest live camera frame.");
        scheduleVisionUpdate();
    });
    connect(run_vision_button, &QPushButton::clicked, this, &MainWindow::runVisionTest);
    connect(objects_table_, &QTableWidget::itemSelectionChanged, this, &MainWindow::selectVisionObject);
    connect(zoom_selected_button, &QPushButton::clicked,
            this, &MainWindow::zoomToSelectedObject);
    connect(fit_image_button, &QPushButton::clicked, this, [this] {
        vision_zoom_to_selection_ = false;
        vision_preview_->fitImage();
    });
    connect(use_roi_button, &QPushButton::clicked, this, &MainWindow::useSelectedObjectAsRoi);
    connect(save_object_button, &QPushButton::clicked, this, &MainWindow::saveSelectedObjectProfile);
    connect(save_region_button, &QPushButton::clicked, this, &MainWindow::saveCurrentNamedRegion);
    connect(edit_object_button, &QPushButton::clicked, this, &MainWindow::editSelectedObjectProfile);
    connect(remove_object_button, &QPushButton::clicked,
            this, &MainWindow::removeSelectedObjectProfile);
    connect(remove_region_button, &QPushButton::clicked,
            this, &MainWindow::removeSelectedNamedRegion);
    connect(presence_rule_button, &QPushButton::clicked, this, [this] {
        addMeasurementRule("object_count", ">=", 1.0);
    });
    connect(count_rule_button, &QPushButton::clicked, this, [this] {
        QString metric = "object_count";
        QString prompt = "How many segmented objects must be present?";
        int suggested_count = has_vision_result_
                                  ? static_cast<int>(latest_vision_result_.blobs.size()) : 1;
        const int profile_row = object_profiles_table_ ? object_profiles_table_->currentRow() : -1;
        if (profile_row >= 0 && object_profiles_table_->item(profile_row, 0)) {
            const QString profile_name = object_profiles_table_->item(profile_row, 0)->text();
            metric = QString("object|%1|count").arg(profile_name);
            prompt = QString("How many “%1” objects must be present?").arg(profile_name);
            const auto count = latest_vision_result_.measurements.find(metric.toStdString());
            if (count != latest_vision_result_.measurements.end()) {
                suggested_count = static_cast<int>(count->second);
            } else {
                suggested_count = 1;
            }
        }
        bool ok = false;
        const int count = QInputDialog::getInt(this, "Expected Object Count",
                                               prompt, suggested_count,
                                               0, 100000, 1, &ok);
        if (ok) {
            addMeasurementRule(metric, "==", count);
        }
    });
    connect(calibrate_scale_button, &QPushButton::clicked,
            this, &MainWindow::startScaleCalibration);
    connect(mark_landmark_button, &QPushButton::clicked,
            this, &MainWindow::startLandmarkCapture);
    connect(save_settings_button, &QPushButton::clicked, this, &MainWindow::saveVisionSettings);
    engineer_tabs->addTab(vision_tab, "Vision Lab");

    teaching_page_ = new TeachingPage([this] { return latest_camera_image_; }, engineer_tabs);
    engineer_tabs->addTab(teaching_page_, "Object Teaching");

    auto* rules_tab = new QWidget(engineer_tabs);
    auto* rules_layout = new QVBoxLayout(rules_tab);
    auto* workspace = new QSplitter(Qt::Horizontal, rules_tab);
    workspace->setObjectName("recipeRulesWorkspaceSplitter");
    workspace->setChildrenCollapsible(false);
    rules_layout->addWidget(workspace, 1);

    auto* image_panel = new QWidget(workspace);
    auto* image_layout = new QVBoxLayout(image_panel);
    image_layout->setContentsMargins(0, 0, 0, 0);
    auto* image_actions = new QGridLayout();
    auto* load_rule_image_button = new QPushButton("Load Test Image", image_panel);
    load_rule_image_button->setObjectName("loadRecipeRulesImageButton");
    auto* use_rule_live_button = new QPushButton("Use Live Camera", image_panel);
    use_rule_live_button->setObjectName("useRecipeRulesLiveButton");
    auto* zoom_in_button = new QPushButton("Zoom +", image_panel);
    zoom_in_button->setObjectName("recipeZoomInButton");
    zoom_in_button->setToolTip("Zoom in (Ctrl + mouse wheel)");
    auto* zoom_out_button = new QPushButton("Zoom -", image_panel);
    zoom_out_button->setObjectName("recipeZoomOutButton");
    zoom_out_button->setToolTip("Zoom out (Ctrl + mouse wheel)");
    const auto zoom_icon = [](bool plus) {
        QPixmap pixmap(18, 18);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#dce6ef"), 1.5));
        painter.drawEllipse(QRectF(2, 2, 10, 10));
        painter.drawLine(QPointF(10.5, 10.5), QPointF(16, 16));
        painter.drawLine(QPointF(4.5, 7), QPointF(9.5, 7));
        if (plus) painter.drawLine(QPointF(7, 4.5), QPointF(7, 9.5));
        return QIcon(pixmap);
    };
    zoom_in_button->setIcon(zoom_icon(true));
    zoom_out_button->setIcon(zoom_icon(false));
    auto* fit_button = new QPushButton("Fit", image_panel);
    fit_button->setObjectName("recipeZoomFitButton");
    auto* hand_button = new QPushButton("Hand", image_panel);
    hand_button->setObjectName("recipePanButton");
    hand_button->setCheckable(true);
    hand_button->setToolTip("Click to toggle Hand. Hold the mouse wheel and drag to pan temporarily.");
    image_actions->addWidget(load_rule_image_button, 0, 0);
    image_actions->addWidget(use_rule_live_button, 0, 1);
    image_actions->addWidget(zoom_in_button, 1, 0);
    image_actions->addWidget(zoom_out_button, 1, 1);
    image_actions->addWidget(fit_button, 1, 2);
    image_actions->addWidget(hand_button, 1, 3);
    image_layout->addLayout(image_actions);
    recipe_rules_canvas_ = new industrialvision::ui::ImageSelectionCanvas(image_panel);
    recipe_rules_canvas_->setObjectName("recipeRulesCanvas");
    recipe_rules_canvas_->setMinimumSize(360, 240);
    recipe_rules_canvas_->setNavigationEnabled(true);
    image_layout->addWidget(recipe_rules_canvas_, 1);
    workspace->addWidget(image_panel);

    auto* config_scroll = new QScrollArea(workspace);
    config_scroll->setObjectName("recipeRulesControlsScroll");
    config_scroll->setWidgetResizable(true);
    config_scroll->setFrameShape(QFrame::NoFrame);
    config_scroll->setSizeAdjustPolicy(QAbstractScrollArea::AdjustIgnored);
    config_scroll->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    config_scroll->setMinimumWidth(260);
    auto* config_panel = new QWidget(config_scroll);
    auto* side_layout = new QVBoxLayout(config_panel);
    side_layout->setContentsMargins(8, 4, 8, 4);
    auto* rule_select_row = new QHBoxLayout();
    engineer_recipe_selector_ = new QComboBox(rules_tab);
    engineer_recipe_selector_->setObjectName("engineerRecipeSelector");
    rule_select_row->addWidget(new QLabel("Recipe version", rules_tab));
    rule_select_row->addWidget(engineer_recipe_selector_, 1);
    auto* refresh_rules_button = new QPushButton("Refresh", rules_tab);
    refresh_rules_button->setObjectName("refreshRecipeRulesButton");
    rule_select_row->addWidget(refresh_rules_button);
    rules_layout->insertLayout(0, rule_select_row);
    auto* segmentation_button = new QPushButton("Silhouette and Separation…", rules_tab);
    segmentation_button->setObjectName("presenceSegmentationButton");
    rule_select_row->addWidget(segmentation_button);
    connect(segmentation_button, &QPushButton::clicked, this, &MainWindow::editPresenceSegmentation);
    auto* config_layout = new QFormLayout();
    config_layout->setRowWrapPolicy(QFormLayout::WrapLongRows);

    presence_name_edit_ = new QLineEdit(config_panel);
    presence_name_edit_->setObjectName("presenceVisualName");
    presence_object_combo_ = new QComboBox(config_panel);
    presence_object_combo_->setObjectName("presenceVisualObject");
    presence_threshold_spin_ = new QDoubleSpinBox(config_panel);
    presence_threshold_spin_->setObjectName("presenceVisualThreshold");
    presence_threshold_spin_->setRange(0.10, 0.99);
    presence_threshold_spin_->setDecimals(2);
    presence_threshold_spin_->setValue(0.80);
    presence_tolerance_x_spin_ = new QSpinBox(config_panel);
    presence_tolerance_x_spin_->setObjectName("presenceVisualToleranceX");
    presence_tolerance_x_spin_->setRange(0, 10000);
    presence_tolerance_x_spin_->setValue(20);
    presence_tolerance_x_spin_->setSuffix(" px");
    presence_tolerance_y_spin_ = new QSpinBox(config_panel);
    presence_tolerance_y_spin_->setObjectName("presenceVisualToleranceY");
    presence_tolerance_y_spin_->setRange(0, 10000);
    presence_tolerance_y_spin_->setValue(20);
    presence_tolerance_y_spin_->setSuffix(" px");
    presence_search_margin_x_spin_ = new QSpinBox(config_panel);
    presence_search_margin_x_spin_->setObjectName("presenceVisualSearchMarginX");
    presence_search_margin_x_spin_->setRange(0, 10000);
    presence_search_margin_x_spin_->setValue(40);
    presence_search_margin_x_spin_->setSuffix(" px");
    presence_search_margin_y_spin_ = new QSpinBox(config_panel);
    presence_search_margin_y_spin_->setObjectName("presenceVisualSearchMarginY");
    presence_search_margin_y_spin_->setRange(0, 10000);
    presence_search_margin_y_spin_->setValue(40);
    presence_search_margin_y_spin_->setSuffix(" px");
    presence_state_combo_ = new QComboBox(config_panel);
    presence_state_combo_->setObjectName("presenceVisualState");
    presence_state_combo_->setVisible(false);
    presence_state_conditions_table_ = new QTableWidget(config_panel);
    presence_state_conditions_table_->setObjectName("presenceStateConditionsTable");
    presence_state_conditions_table_->setColumnCount(2);
    presence_state_conditions_table_->setHorizontalHeaderLabels({"State", "Condition"});
    presence_state_conditions_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    presence_state_conditions_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    presence_state_conditions_table_->setMaximumHeight(150);
    presence_state_conditions_table_->verticalHeader()->setVisible(false);
    presence_state_conditions_table_->horizontalHeader()->setStretchLastSection(true);
    presence_dirty_label_ = new QLabel(config_panel);
    presence_dirty_label_->setObjectName("presenceDirtyLabel");
    presence_enabled_check_ = new QCheckBox("Enabled", config_panel);
    presence_enabled_check_->setObjectName("presenceVisualEnabled");
    presence_enabled_check_->setChecked(true);
    presence_object_thumbnail_ = new QLabel(config_panel);
    presence_object_thumbnail_->setObjectName("presenceObjectThumbnail");
    presence_object_thumbnail_->setMinimumSize(120, 90);
    presence_object_thumbnail_->setAlignment(Qt::AlignCenter);
    presence_object_thumbnail_->setFrameShape(QFrame::Box);
    presence_object_thumbnail_->setText("No object selected");
    presence_test_result_ = new QLabel("Select or draw an ROI to configure inspection.", config_panel);
    presence_test_result_->setObjectName("presenceVisualTestResult");
    presence_test_result_->setWordWrap(true);

    auto* add_inspection_button = new QPushButton("Add Inspection", config_panel);
    add_inspection_button->setObjectName("presenceAddInspectionButton");
    presence_draw_button_ = new QPushButton("Draw / Move ROI", config_panel);
    presence_draw_button_->setObjectName("presenceDrawRoiButton");
    auto* place_object_button = new QPushButton("Place Taught Object", config_panel);
    place_object_button->setObjectName("presencePlaceObjectButton");
    presence_save_button_ = new QPushButton("Save Rule", config_panel);
    presence_save_button_->setObjectName("presenceSaveRuleButton");
    presence_test_button_ = new QPushButton("Test Selected Rule", config_panel);
    presence_test_button_->setObjectName("presenceTestRuleButton");
    presence_delete_button_ = new QPushButton("Delete Rule", config_panel);
    auto* test_complete_button = new QPushButton("Test Complete Recipe", config_panel);
    test_complete_button->setObjectName("testCompleteRecipeButton");
    presence_delete_button_->setObjectName("presenceDeleteRuleButton");

    config_layout->addRow(presence_dirty_label_);
    config_layout->addRow("Inspection name", presence_name_edit_);
    config_layout->addRow("Required object", presence_object_combo_);
    config_layout->addRow("Reference image (taught)", presence_object_thumbnail_);
    config_layout->addRow("State Conditions (optional)", presence_state_conditions_table_);
    config_layout->addRow("Similarity threshold (raw correlation)", presence_threshold_spin_);
    config_layout->addRow("Acceptance tolerance X (from ROI centre)", presence_tolerance_x_spin_);
    config_layout->addRow("Acceptance tolerance Y (from ROI centre)", presence_tolerance_y_spin_);
    config_layout->addRow("Surrounding search margin X", presence_search_margin_x_spin_);
    config_layout->addRow("Surrounding search margin Y", presence_search_margin_y_spin_);
    config_layout->addRow(presence_enabled_check_);
    config_layout->addRow(presence_draw_button_);
    config_layout->addRow(place_object_button);
    config_layout->addRow(presence_save_button_);
    config_layout->addRow(add_inspection_button);
    config_layout->addRow(presence_test_button_);
    config_layout->addRow(test_complete_button);
    config_layout->addRow(presence_delete_button_);
    config_layout->addRow(presence_test_result_);
    presence_rules_table_ = new QTableWidget(config_panel);
    presence_rules_table_->setObjectName("presenceRulesTable");
    presence_rules_table_->setColumnCount(9);
    presence_rules_table_->setHorizontalHeaderLabels(
        {"Inspection", "Taught object", "X", "Y", "Width", "Height",
         "Threshold", "Tolerance X/Y", "Enabled"});
    presence_rules_table_->horizontalHeader()->setStretchLastSection(true);
    presence_rules_table_->verticalHeader()->setDefaultSectionSize(26);
    presence_rules_table_->setMinimumHeight(
        presence_rules_table_->horizontalHeader()->sizeHint().height() +
        8 * presence_rules_table_->verticalHeader()->defaultSectionSize() +
        presence_rules_table_->horizontalScrollBar()->sizeHint().height() +
        2 * presence_rules_table_->frameWidth() + 24);
    presence_rules_table_->setMaximumHeight(presence_rules_table_->minimumHeight());
    presence_rules_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    presence_rules_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    presence_rules_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    presence_rules_table_->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    presence_rules_table_->horizontalHeader()->setStretchLastSection(true);
    presence_rules_table_->verticalHeader()->setVisible(false);
    side_layout->addWidget(new QLabel("Inspections", config_panel));
    side_layout->addWidget(presence_rules_table_);
    side_layout->addLayout(config_layout);

    complete_recipe_results_table_ = new QTableWidget(config_panel);
    complete_recipe_results_table_->setObjectName("completeRecipeResultsTable");
    complete_recipe_results_table_->setColumnCount(7);
    complete_recipe_results_table_->setHorizontalHeaderLabels(
        {"Inspection", "Object", "Similarity", "X / Y deviation", "Threshold",
         "Result", "Reason"});
    complete_recipe_results_table_->horizontalHeader()->setStretchLastSection(true);
    complete_recipe_results_table_->setMaximumHeight(150);
    complete_recipe_results_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    complete_recipe_results_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    complete_recipe_results_table_->setMinimumHeight(120);
    side_layout->addWidget(new QLabel("Complete recipe results", config_panel));
    side_layout->addWidget(complete_recipe_results_table_);

    auto* advanced = new QTabWidget(config_panel);
    advanced->setMinimumHeight(220);
    auto* advanced_tab = new QWidget(advanced);
    auto* advanced_layout = new QVBoxLayout(advanced_tab);
    rules_table_ = new QTableWidget(advanced_tab);
    rules_table_->setObjectName("inspectionRulesTable");
    rules_table_->setColumnCount(8);
    rules_table_->setHorizontalHeaderLabels(
        {"Inspection condition", "Operator", "Target", "Tolerance", "Required",
         "Matched condition", "Defect message", "Last evaluation"});
    rules_table_->horizontalHeader()->setStretchLastSection(true);
    rules_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    rules_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    rules_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    rules_table_->verticalHeader()->setVisible(false);
    advanced_layout->addWidget(rules_table_);
    auto* legacy_actions = new QGridLayout();
    auto* add_rule_button = new QPushButton("Add Advanced Rule", advanced_tab);
    add_rule_button->setObjectName("addRuleButton");
    auto* edit_rule_button = new QPushButton("Edit Selected", advanced_tab);
    edit_rule_button->setObjectName("editRuleButton");
    edit_rule_button_ = edit_rule_button;
    auto* remove_rule_button = new QPushButton("Remove Selected", advanced_tab);
    remove_rule_button->setObjectName("removeRuleButton");
    remove_rule_button_ = remove_rule_button;
    auto* test_rule_button = new QPushButton("Test Selected", advanced_tab);
    test_rule_button->setObjectName("testSelectedRuleButton");
    test_rule_button_ = test_rule_button;
    legacy_actions->addWidget(add_rule_button, 0, 0);
    legacy_actions->addWidget(edit_rule_button, 0, 1);
    legacy_actions->addWidget(remove_rule_button, 1, 0);
    legacy_actions->addWidget(test_rule_button, 1, 1);
    advanced_layout->addLayout(legacy_actions);
    advanced->addTab(advanced_tab, "Advanced Generic Measurement Rules");
    side_layout->addWidget(advanced);
    config_scroll->setWidget(config_panel);
    workspace->addWidget(config_scroll);
    workspace->setStretchFactor(0, 7);
    workspace->setStretchFactor(1, 3);
    workspace->setSizes({700, 500});

    connect(load_rule_image_button, &QPushButton::clicked, this, &MainWindow::loadVisionImage);
    connect(zoom_in_button, &QPushButton::clicked, recipe_rules_canvas_, &ImageSelectionCanvas::zoomIn);
    connect(zoom_out_button, &QPushButton::clicked, recipe_rules_canvas_, &ImageSelectionCanvas::zoomOut);
    connect(fit_button, &QPushButton::clicked, recipe_rules_canvas_, &ImageSelectionCanvas::fitImage);
    connect(hand_button, &QPushButton::toggled, recipe_rules_canvas_, &ImageSelectionCanvas::setPanMode);
    connect(refresh_rules_button, &QPushButton::clicked, this, &MainWindow::refreshRecipeRulesData);
    connect(use_rule_live_button, &QPushButton::clicked, this, [this] {
        if (recipe_rules_canvas_ && !latest_camera_image_.isNull()) {
            recipe_rules_canvas_->setImage(latest_camera_image_);
            recipe_rules_canvas_->setTeachMode(true);
        }
    });
    connect(presence_draw_button_, &QPushButton::clicked, this, [this, hand_button] {
        if (recipe_rules_canvas_) {
            hand_button->setChecked(false);
            recipe_rules_canvas_->clearSelection();
            recipe_rules_canvas_->setTeachMode(true);
            presence_test_result_->setText("Draw a rectangle for the fixed camera ROI.");
        }
    });
    connect(place_object_button, &QPushButton::clicked, this, [this, hand_button] {
        const QString object_id = presence_object_combo_->currentData().toString();
        if (object_id.isEmpty() || !recipe_rules_canvas_) {
            presence_test_result_->setText("HOLD — select a taught object first.");
            return;
        }
        const QString root = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                 .filePath("object-references");
        industrialvision::teaching::ReferenceStore store(root);
        industrialvision::teaching::ObjectLoad loaded = store.load(object_id);
        if (!loaded.ok || loaded.definition.references.empty()) {
            presence_test_result_->setText("ERROR — taught object reference is unavailable.");
            return;
        }
        const cv::Rect first = loaded.definition.references.front().roi;
        const cv::Mat first_crop = loaded.definition.references.front().crop;
        QRect footprint(first.x, first.y,
                        first_crop.cols > 0 ? first_crop.cols : first.width,
                        first_crop.rows > 0 ? first_crop.rows : first.height);
        if (footprint.width() <= 0 || footprint.height() <= 0) {
            footprint = QRect(0, 0, 100, 80);
        }
        const QRect current = recipe_rules_canvas_->selection();
        const QImage image = recipe_rules_canvas_->image();
        QPoint center = current.isEmpty() && !image.isNull()
                            ? QPoint(image.width() / 2, image.height() / 2)
                            : QPoint(current.center());
        QRect placed = footprint;
        placed.moveCenter(center);
        placed = placed.intersected(QRect(0, 0, image.width(), image.height()));
        if (placed.width() > 0 && placed.height() > 0) {
            hand_button->setChecked(false);
            recipe_rules_canvas_->setSelectionRect(placed);
            recipe_rules_canvas_->setTeachMode(true);
            presence_test_result_->setText(QString("Native reference footprint placed: %1×%2 px")
                                               .arg(placed.width()).arg(placed.height()));
        }
    });
    const auto mark_dirty = [this] {
        if (!presence_loading_) {
            markPresenceDirty(true);
        }
    };
    connect(presence_name_edit_, &QLineEdit::textEdited, this, mark_dirty);
    connect(presence_threshold_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, mark_dirty);
    for (QSpinBox* spin : {presence_tolerance_x_spin_, presence_tolerance_y_spin_,
                           presence_search_margin_x_spin_, presence_search_margin_y_spin_}) {
        connect(spin, qOverload<int>(&QSpinBox::valueChanged), this, mark_dirty);
    }
    connect(presence_enabled_check_, &QCheckBox::toggled, this, mark_dirty);
    connect(presence_state_combo_, qOverload<int>(&QComboBox::activated), this, mark_dirty);
    connect(presence_object_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, mark_dirty](int) {
        pending_required_state_id_.clear();
        pending_state_conditions_.clear();
        presence_segmentation_draft_ = {};
        refreshPresenceObjectPreview();
        mark_dirty();
    });
    connect(recipe_rules_canvas_, &industrialvision::ui::ImageSelectionCanvas::selectionChanged, this,
            [mark_dirty](const QRect&) { mark_dirty(); });
    connect(add_inspection_button, &QPushButton::clicked, this, [this, hand_button] {
        hand_button->setChecked(false);
        presence_creating_new_ = true;
        {
            const QSignalBlocker blocker(presence_rules_table_);
            presence_rules_table_->setCurrentCell(-1, -1);
            presence_rules_table_->clearSelection();
        }
        refreshRecipeRulesVisual();
        recipe_rules_canvas_->clearSelection();
        recipe_rules_canvas_->setTeachMode(true);
        presence_name_edit_->clear();
        pending_required_state_id_.clear();
        pending_state_conditions_.clear();
        presence_segmentation_draft_ = {};
        populatePresenceStates();
        markPresenceDirty(true);
        presence_test_result_->setText("New inspection: pick the taught object, then draw the ROI or press "
                                       "Place Taught Object, then Save Rule.");
    });
    connect(presence_save_button_, &QPushButton::clicked, this,
            &MainWindow::savePresenceRuleFromVisualEditor);
    connect(presence_test_button_, &QPushButton::clicked, this,
            &MainWindow::testSelectedPresenceRule);
    connect(test_complete_button, &QPushButton::clicked, this,
            &MainWindow::testCompleteRecipe);
    connect(presence_delete_button_, &QPushButton::clicked, this,
            &MainWindow::removePresenceRule);
    connect(recipe_rules_canvas_, &industrialvision::ui::ImageSelectionCanvas::selectionChanged,
            this, [this](const QRect& selection) {
                if (presence_test_result_ && !selection.isEmpty()) {
                    presence_test_result_->setText(QString("Fixed ROI: x=%1 y=%2 %3×%4 px")
                                                       .arg(selection.x()).arg(selection.y())
                                                       .arg(selection.width()).arg(selection.height()));
                }
            });
    connect(presence_rules_table_, &QTableWidget::itemSelectionChanged, this, [this] {
        if (presence_rules_table_->currentRow() >= 0) {
            presence_creating_new_ = false;
        }
        refreshRecipeRulesVisual();
    });
    connect(add_rule_button, &QPushButton::clicked, this, &MainWindow::addRule);
    connect(edit_rule_button, &QPushButton::clicked, this, &MainWindow::editRule);
    connect(remove_rule_button, &QPushButton::clicked, this, &MainWindow::removeRule);
    connect(test_rule_button, &QPushButton::clicked,
            this, &MainWindow::runSelectedRuleTest);
    edit_rule_button_->setEnabled(false);
    remove_rule_button_->setEnabled(false);
    test_rule_button_->setEnabled(false);
    connect(rules_table_, &QTableWidget::itemSelectionChanged, this, [this] {
        const bool selected = rules_table_->currentRow() >= 0;
        if (edit_rule_button_) edit_rule_button_->setEnabled(selected);
        if (remove_rule_button_) remove_rule_button_->setEnabled(selected);
        if (test_rule_button_) test_rule_button_->setEnabled(selected);
    });
    connect(engineer_recipe_selector_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &MainWindow::refreshEngineerRecipes);

    vision_update_timer_ = new QTimer(this);
    vision_update_timer_->setSingleShot(true);
    vision_update_timer_->setInterval(120);
    connect(vision_update_timer_, &QTimer::timeout, this, &MainWindow::runVisionTest);
    const std::array<QSpinBox*, 15> live_spin_boxes{{
        hue_min_, hue_max_, saturation_min_, saturation_max_, value_min_, value_max_,
        threshold_, canny_low_, canny_high_, morphology_kernel_, roi_x_, roi_y_,
        roi_width_, roi_height_, max_objects_
    }};
    for (QSpinBox* spin : live_spin_boxes) {
        if (spin) {
            connect(spin, qOverload<int>(&QSpinBox::valueChanged),
                    this, &MainWindow::scheduleVisionUpdate);
        }
    }
    connect(contour_area_, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, &MainWindow::scheduleVisionUpdate);
    connect(roi_enabled_, &QCheckBox::toggled, this, &MainWindow::scheduleVisionUpdate);
    connect(roi_visible_, &QCheckBox::toggled, this, &MainWindow::scheduleVisionUpdate);
    connect(vision_invert_, &QCheckBox::toggled, this, &MainWindow::scheduleVisionUpdate);
    connect(background_tolerance_spin_, qOverload<int>(&QSpinBox::valueChanged),
            this, &MainWindow::scheduleVisionUpdate);
    connect(vision_algorithm_selector_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &MainWindow::scheduleVisionUpdate);
    connect(box_color_selector_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &MainWindow::scheduleVisionUpdate);
    connect(box_fill_opacity_, qOverload<int>(&QSpinBox::valueChanged),
            this, &MainWindow::scheduleVisionUpdate);
    connect(vision_display_mode_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &MainWindow::scheduleVisionUpdate);
    connect(vision_live_feedback_, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled) {
            scheduleVisionUpdate();
        } else if (vision_update_timer_) {
            vision_update_timer_->stop();
        }
    });
    updateVisionSettingsSummary();
    engineer_tabs->addTab(rules_tab, "Recipe Rules");
    engineer_tabs->setCurrentWidget(teaching_page_);
    // Keep the Vision Lab implementation available for tests while its tab is hidden.
    engineer_tabs->setTabVisible(engineer_tabs->indexOf(vision_tab), false);
    engineer_layout->addWidget(engineer_tabs);
    pages_->addWidget(engineer_page);

    auto* history_page = new QWidget(pages_);
    auto* history_layout = new QVBoxLayout(history_page);
    history_layout->setContentsMargins(0, 0, 0, 0);
    history_layout->addWidget(makeSectionTitle("Engineering Test History", history_page));
    auto* history_notice = new QLabel(
        "Scanned test runs are stored with their serial, recipe version, result, and timestamp. These are not production-qualified results.",
        history_page);
    history_notice->setObjectName("subtleMessage");
    history_notice->setWordWrap(true);
    history_layout->addWidget(history_notice);
    history_table_ = new QTableWidget(history_page);
    history_table_->setObjectName("inspectionHistoryTable");
    history_table_->setColumnCount(9);
    history_table_->setHorizontalHeaderLabels(
        {"Date / Time", "Serial", "Recipe", "Version", "Test Result", "Score", "Details",
         "Part number", "Inspection ID"});
    history_table_->horizontalHeader()->setStretchLastSection(true);
    history_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    history_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    history_table_->verticalHeader()->setVisible(false);
    history_layout->addWidget(history_table_, 1);
    auto* open_evidence_button = new QPushButton("Open Selected Evidence Folder", history_page);
    open_evidence_button->setObjectName("openSelectedEvidenceFolderButton");
    open_evidence_button->setEnabled(false);
    history_layout->addWidget(open_evidence_button, 0, Qt::AlignLeft);
    const auto selected_evidence_folder = [this] {
        const int row = history_table_->currentRow();
        const auto* id = history_table_->item(row, 8);
        const auto* details = history_table_->item(row, 6);
        if (!id || !details) {
            return QString{};
        }
        const QString notes = details->text();
        const QString marker = "; image=";
        const QString end_marker = "/inspection_" + id->text() + ".png; original_image=";
        const qsizetype start = notes.indexOf(marker);
        const qsizetype end = notes.indexOf(end_marker, start + marker.size());
        if (start < 0 || end < 0) {
            return QString{};
        }
        const QString path = notes.mid(start + marker.size(), end - start - marker.size() + 1);
        return QDir::isAbsolutePath(path) ? QDir::cleanPath(path) : QString{};
    };
    connect(history_table_, &QTableWidget::currentCellChanged, this,
            [open_evidence_button, selected_evidence_folder] {
                open_evidence_button->setEnabled(!selected_evidence_folder().isEmpty());
            });
    connect(open_evidence_button, &QPushButton::clicked, this, [this, selected_evidence_folder] {
        const QString folder = selected_evidence_folder();
        if (!folder.isEmpty()) {
            openStorageFolder(this, folder);
        }
    });
    pages_->addWidget(history_page);
    auto* diagnostics_page = new QWidget(pages_);
    auto* diagnostics_layout = new QVBoxLayout(diagnostics_page);
    diagnostics_layout->setContentsMargins(0, 0, 0, 0);
    diagnostics_layout->setSpacing(14);
    diagnostics_layout->addWidget(makeSectionTitle("System Diagnostics", diagnostics_page));
    auto* diagnostics_help = new QLabel(
        "Live camera, image, recipe storage, and vision status. Refresh camera discovery after connecting or changing a camera.",
        diagnostics_page);
    diagnostics_help->setObjectName("subtleMessage");
    diagnostics_help->setWordWrap(true);
    diagnostics_layout->addWidget(diagnostics_help);
    auto* diagnostics_card = makeCard(diagnostics_page);
    auto* diagnostics_card_layout = new QVBoxLayout(diagnostics_card);
    diagnostics_card_layout->setContentsMargins(20, 18, 20, 18);
    diagnostics_camera_ = new QLabel(diagnostics_card);
    diagnostics_camera_->setObjectName("diagnosticsCameraStatus");
    diagnostics_frame_ = new QLabel(diagnostics_card);
    diagnostics_frame_->setObjectName("diagnosticsFrameStatus");
    diagnostics_storage_ = new QLabel(diagnostics_card);
    diagnostics_storage_->setObjectName("diagnosticsStorageStatus");
    diagnostics_vision_ = new QLabel(diagnostics_card);
    diagnostics_vision_->setObjectName("diagnosticsVisionStatus");
    diagnostics_runtime_ = new QLabel(diagnostics_card);
    diagnostics_runtime_->setObjectName("diagnosticsRuntimeStatus");
    for (QLabel* label : {diagnostics_camera_, diagnostics_frame_, diagnostics_storage_,
                          diagnostics_vision_, diagnostics_runtime_}) {
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        diagnostics_card_layout->addWidget(label);
    }
    auto* performance_enabled = new QCheckBox("Show live performance diagnostics", diagnostics_card);
    auto* performance = new QLabel(diagnostics_card);
    performance->setWordWrap(true);
    performance->hide();
    diagnostics_card_layout->addWidget(performance_enabled);
    diagnostics_card_layout->addWidget(performance);
    auto* performance_timer = new QTimer(diagnostics_card);
    performance_timer->setInterval(1000);
    connect(performance_enabled, &QCheckBox::toggled, diagnostics_card, [=](bool enabled) {
        performance->setVisible(enabled);
        if (enabled) {
            performance_timer->start();
        } else {
            performance_timer->stop();
        }
    });
    connect(performance_timer, &QTimer::timeout, diagnostics_card,
            [this, diagnostics_page, performance, previous = camera::CaptureCounts{},
             last_displayed = quint64{}, last_cpu = std::clock(),
             last_sample = std::chrono::steady_clock::now(), preview_fps = 0.0]() mutable {
        const auto counts = camera_capture_->counts();
        const auto now = std::chrono::steady_clock::now();
        const double seconds = std::chrono::duration<double>(now - last_sample).count();
        const auto cpu = std::clock();
        const double cpu_percent = 100.0 * (cpu - last_cpu) / CLOCKS_PER_SEC / seconds;
        const double acquire_fps = (counts.acquired - previous.acquired) / seconds;
        if (displayed_frames_ != last_displayed) {
            preview_fps = (displayed_frames_ - last_displayed) / seconds;
        }
        previous = counts;
        last_displayed = displayed_frames_;
        last_cpu = cpu;
        last_sample = now;
        if (!diagnostics_page->isVisible()) {
            return;
        }
        const auto read_memory = [](const QString& path, const QByteArray& key) {
            QFile file(path);
            if (file.open(QIODevice::ReadOnly)) {
                for (QByteArray line = file.readLine(); !line.isEmpty(); line = file.readLine()) {
                    if (line.startsWith(key)) {
                        return QString::number(line.mid(key.size()).simplified().split(' ').front().toDouble() / 1024,
                                               'f', 1) + " MiB";
                    }
                }
            }
            return QStringLiteral("unavailable");
        };
        QFile thermal("/sys/class/thermal/thermal_zone0/temp");
        bool temperature_valid = false;
        const double temperature = thermal.open(QIODevice::ReadOnly)
            ? thermal.readAll().trimmed().toDouble(&temperature_valid) / 1000 : 0;
        performance->setText(QString("Acquisition %1 FPS  •  Last active preview %2 FPS  •  Dropped before UI %3  •  Process CPU %4%\n"
                                     "RSS %5  •  System available %6  •  CPU temperature %7  •  Throttling unavailable\n"
                                     "Preview render %8 ms  •  Last inspection %9 ms")
                                 .arg(acquire_fps, 0, 'f', 1).arg(preview_fps, 0, 'f', 1)
                                 .arg(counts.dropped).arg(cpu_percent, 0, 'f', 1)
                                 .arg(read_memory("/proc/self/status", "VmRSS:"))
                                 .arg(read_memory("/proc/meminfo", "MemAvailable:"))
                                 .arg(temperature_valid ? QString::number(temperature, 'f', 1) + " °C" : "unavailable")
                                 .arg(last_preview_render_ms_, 0, 'f', 1)
                                 .arg(last_inspection_ms_, 0, 'f', 1));
        updateDiagnostics();
    });
    diagnostics_layout->addWidget(diagnostics_card);
    auto* diagnostics_actions = new QHBoxLayout();
    auto* refresh_diagnostics_button = new QPushButton("Refresh Diagnostics", diagnostics_page);
    refresh_diagnostics_button->setObjectName("refreshDiagnosticsButton");
    auto* refresh_diagnostic_cameras_button =
        new QPushButton("Refresh Camera Devices", diagnostics_page);
    refresh_diagnostic_cameras_button->setObjectName("diagnosticsRefreshCamerasButton");
    auto* open_vision_lab_button = new QPushButton("Open Vision Lab", diagnostics_page);
    open_vision_lab_button->setObjectName("diagnosticsOpenVisionButton");
    open_vision_lab_button->setVisible(false);
    auto* camera_settings_button = new QPushButton("Camera Settings", diagnostics_page);
    camera_settings_button->setObjectName("cameraSettingsButton");
    diagnostics_actions->addWidget(camera_settings_button);
    connect(camera_settings_button, &QPushButton::clicked, this, [this] {
        if (!pageAllowed(4) || inspection_in_progress_) {
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle("Camera Settings");
        auto* form = new QFormLayout(&dialog);
        auto* device = new QComboBox(&dialog);
        for (int i = 0; i < camera_device_selector_->count(); ++i) {
            device->addItem(camera_device_selector_->itemText(i), camera_device_selector_->itemData(i));
        }
        device->setCurrentIndex(camera_device_selector_->currentIndex());
        auto* profile = new QComboBox(&dialog);
        profile->setObjectName("cameraPerformanceProfile");
        profile->addItems({"Low Resource", "Balanced", "High Performance"});
        const QSettings saved;
        profile->setCurrentIndex(std::clamp(saved.value("camera/profile", defaultCameraProfile()).toInt(), 0, 2));
        auto* resolution = new QComboBox(&dialog);
        resolution->setObjectName("cameraCaptureResolution");
        auto* rotate = new QPushButton(&dialog);
        rotate->setObjectName("cameraRotateButton");
        int rotation = 0;
        const auto show_angle = [&] {
            rotate->setText(QString("Rotate 90° clockwise (%1°)").arg(rotation));
        };
        const auto load_device = [&] {
            const auto id = device->currentData().toString();
            auto modes = camera_capture_->usbResolutions(id.toStdString());
            if (modes.empty()) {
                modes.assign(camera_resolutions.begin(), camera_resolutions.end());
            }
            resolution->clear();
            const QSize requested = requestedCameraSize(saved, id, defaultCameraProfile() == 0 ? 1 : 5);
            for (const auto& mode : modes) {
                resolution->addItem(QString("%1×%2").arg(mode.width).arg(mode.height),
                                    QSize(mode.width, mode.height));
            }
            const int requested_index = resolution->findData(requested);
            if (requested_index >= 0) {
                resolution->setCurrentIndex(requested_index);
            }
            rotation = saved.value(cameraPreferenceKey(id, "rotation"), 0).toInt();
            show_angle();
        };
        connect(device, &QComboBox::currentIndexChanged, &dialog, load_device);
        connect(rotate, &QPushButton::clicked, &dialog, [&] {
            rotation = (rotation + 90) % 360;
            show_angle();
        });
        load_device();
        auto* fps = new QComboBox(&dialog);
        fps->addItems({"5", "10", "15", "20", "25", "30"});
        auto* preview = makeSpinBox(1, 30, saved.value("camera/preview_fps", defaultCameraProfile() == 0 ? 10 : 30).toInt(), &dialog);
        auto* threads = makeSpinBox(1, 8, saved.value("camera/threads", defaultCameraProfile() == 0 ? 2 : 4).toInt(), &dialog);
        auto* buffers = makeSpinBox(2, 8, saved.value("camera/buffers", defaultCameraProfile() == 0 ? 3 : 4).toInt(), &dialog);
        fps->setCurrentIndex(std::clamp(saved.value("camera/fps", defaultCameraProfile() == 0 ? 10 : 30).toInt() / 5 - 1, 0, 5));
        form->addRow("Camera", device);
        form->addRow("Profile", profile);
        form->addRow("Resolution", resolution);
        form->addRow("Orientation", rotate);
        form->addRow("Acquisition FPS", fps);
        form->addRow("Preview FPS limit", preview);
        form->addRow("OpenCV threads", threads);
        form->addRow("Camera buffers", buffers);
        auto* defaults = new QPushButton("Restore Profile Defaults", &dialog);
        defaults->setObjectName("restoreCameraProfileDefaults");
        const auto restore = [=] {
            const int index = profile->currentIndex();
            const auto mode = camera_resolutions[std::array{1, 4, 5}[index]];
            const QSize target(mode.width, mode.height);
            const int mode_index = resolution->findData(target);
            if (mode_index >= 0) {
                resolution->setCurrentIndex(mode_index);
            }
            fps->setCurrentIndex(std::array{1, 2, 5}[index]);
            preview->setValue(fps->currentText().toInt());
            threads->setValue(std::array{2, 3, 4}[index]);
            buffers->setValue(index == 0 ? 3 : 4);
        };
        connect(defaults, &QPushButton::clicked, &dialog, restore);
        connect(profile, &QComboBox::activated, &dialog, restore);
        form->addRow(defaults);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        buttons->button(QDialogButtonBox::Ok)->setText("Apply");
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted || !pageAllowed(4) || inspection_in_progress_) {
            return;
        }
        QSettings settings;
        settings.setValue("camera/profile", profile->currentIndex());
        settings.setValue("camera/fps", fps->currentText().toInt());
        settings.setValue("camera/preview_fps", preview->value());
        settings.setValue("camera/threads", threads->value());
        settings.setValue("camera/buffers", buffers->value());
        const auto id = device->currentData().toString();
        if (!id.isEmpty()) {
            settings.setValue("camera/device", id);
            settings.setValue(cameraPreferenceKey(id, "rotation"), rotation);
        }
        settings.setValue(cameraPreferenceKey(id, "resolution"), resolution->currentData());
        preview_fps_limit_ = preview->value();
        cv::setNumThreads(threads->value());
        camera_capture_->stop();
        latest_camera_image_ = {};
        if (camera_retry_timer_) {
            refreshCameraDevices();
        }
        updateDiagnostics();
    });
    diagnostics_actions->addWidget(refresh_diagnostics_button);
    diagnostics_actions->addWidget(refresh_diagnostic_cameras_button);
    diagnostics_actions->addWidget(open_vision_lab_button);
    diagnostics_actions->addStretch();
    diagnostics_layout->addLayout(diagnostics_actions);
    diagnostics_layout->addStretch();
    pages_->addWidget(diagnostics_page);
    connect(refresh_diagnostics_button, &QPushButton::clicked,
            this, &MainWindow::updateDiagnostics);
    connect(refresh_diagnostic_cameras_button, &QPushButton::clicked, this, [this] {
        refreshCameraDevices();
        updateDiagnostics();
    });
    connect(open_vision_lab_button, &QPushButton::clicked, this, [this] {
        navigateTo(2);
        if (auto* tabs = findChild<QTabWidget*>("engineerTabs")) {
            tabs->setCurrentIndex(0);
        }
        runVisionTest();
    });
    auto* administration_page = new QWidget(pages_);
    auto* administration_layout = new QVBoxLayout(administration_page);
    administration_layout->setContentsMargins(0, 0, 0, 0);
    administration_layout->addWidget(makeSectionTitle("Administration", administration_page));
    auto* admin_warning = new QLabel(
        "Local accounts only. Passwords and security answers are stored as plain text on this computer. "
        "Roles: Operator (Production, History), Engineer (adds Recipes, Engineer Lab, Diagnostics), "
        "Administrator (everything, including this page).",
        administration_page);
    admin_warning->setObjectName("subtleMessage");
    admin_warning->setWordWrap(true);
    administration_layout->addWidget(admin_warning);
    auto* language_toggle = new QCheckBox("Language / Idioma:  Español (Spanish interface)", administration_page);
    language_toggle->setObjectName("languageToggle");
    language_toggle->setChecked(i18n::language() == i18n::Language::Spanish);
    administration_layout->addWidget(language_toggle);
    connect(language_toggle, &QCheckBox::toggled, this, [](bool spanish) {
        i18n::setLanguage(spanish ? i18n::Language::Spanish : i18n::Language::English);
    });
    auto* storage_settings = new QGroupBox("Storage Locations", administration_page);
    auto* storage_form = new QFormLayout(storage_settings);
    const auto add_location = [&](const char* label, const char* name, const QString& path,
                                  const char* evidence_setting, bool editable) {
        auto* row = new QWidget(storage_settings);
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* location = new QLineEdit(row);
        location->setObjectName(name);
        location->setReadOnly(true);
        layout->addWidget(location, 1);
        const bool database = &path == &database_path_;
        if (editable) {
            auto* choose = new QPushButton("Choose Folder…", row);
            choose->setObjectName(QString::fromLatin1(name) + "Choose");
            layout->addWidget(choose);
            connect(choose, &QPushButton::clicked, this, [this, label, &path, evidence_setting, database] {
                if (!pageAllowed(5)) {
                    return;
                }
                const QString current = database ? QFileInfo(path).absolutePath() : path;
                const QString selected = QFileDialog::getExistingDirectory(
                    this, i18n::translate(label), QFileInfo(current).isDir() ? current : QString{});
                if (selected.isEmpty()) {
                    return;
                }
                if (database) {
                    if (!relocateDatabase(selected)) {
                        return;
                    }
                } else {
                    const QString folder = QFileInfo(selected).canonicalFilePath();
                    const QString& other = evidence_setting == passFolderSetting
                                               ? reject_image_directory_ : pass_image_directory_;
                    if (folder == other || folder == QFileInfo(other).canonicalFilePath()) {
                        QMessageBox::warning(this, "Storage Locations",
                                             "Choose different folders for PASS and REJECT evidence.");
                        return;
                    }
                    QTemporaryFile probe(QDir(folder).filePath(".industrialvision-write-XXXXXX"));
                    if (folder.isEmpty() || !probe.open()) {
                        QMessageBox::warning(this, "Storage Locations",
                                             i18n::translate("Cannot write to folder: %1").arg(selected));
                        return;
                    }
                    if (!saveStorageFolderSetting(evidence_setting, folder)) {
                        QMessageBox::warning(this, "Storage Locations", "Could not save storage settings.");
                        return;
                    }
                    (evidence_setting == passFolderSetting ? pass_image_directory_ : reject_image_directory_) = folder;
                }
                refreshStorageLocations();
            });
        }
        auto* open = new QPushButton("Open Folder", row);
        layout->addWidget(open);
        connect(open, &QPushButton::clicked, this, [this, &path, database] {
            openStorageFolder(this, database ? QFileInfo(path).absolutePath() : path);
        });
        storage_form->addRow(label, row);
    };
    add_location("PASS evidence", "passStoragePath", pass_image_directory_, passFolderSetting, true);
    add_location("REJECT evidence", "rejectStoragePath", reject_image_directory_, rejectFolderSetting, true);
    add_location("Database file", "databaseStoragePath", database_path_, nullptr,
                 database_path.isEmpty());
    add_location("Previous default evidence folder", "legacyStoragePath", legacy_image_directory_, nullptr, false);
    administration_layout->addWidget(storage_settings);
    QSettings settings;
    auto* evidence_size_settings = new QGroupBox("Evidence Image Size", administration_page);
    auto* evidence_size_form = new QFormLayout(evidence_size_settings);
    auto* evidence_scale = new QComboBox(evidence_size_settings);
    evidence_scale->setObjectName("evidenceImageScale");
    evidence_scale->addItem("Full size (100%)", 100);
    evidence_scale->addItem("25% smaller (75%)", 75);
    evidence_scale->addItem("50% smaller (50%)", 50);
    evidence_scale->addItem("Maximum saving (25%)", 25);
    evidence_scale->setCurrentIndex(
        evidence_scale->findData(settings.value(evidenceScaleSetting, 100).toInt()));
    evidence_size_form->addRow("Saved evidence resolution", evidence_scale);
    auto* evidence_scale_apply = new QPushButton("Apply Evidence Size", evidence_size_settings);
    evidence_scale_apply->setObjectName("applyEvidenceImageScale");
    evidence_size_form->addRow(evidence_scale_apply);
    connect(evidence_scale_apply, &QPushButton::clicked, this, [this, evidence_scale] {
        if (!pageAllowed(5)) {
            return;
        }
        QSettings application_settings;
        QSettings local_settings(application_settings.fileName(), application_settings.format());
        local_settings.setValue(evidenceScaleSetting, evidence_scale->currentData().toInt());
        local_settings.sync();
        QMessageBox::information(this, "Evidence Image Size",
                                 "Evidence image resolution setting saved for future inspections.");
    });
    administration_layout->addWidget(evidence_size_settings);
    auto* retention_settings = new QGroupBox("Inspection Retention", administration_page);
    auto* retention_form = new QFormLayout(retention_settings);
    auto* history_limit = new QSpinBox(retention_settings);
    history_limit->setObjectName("historyRetentionLimit");
    history_limit->setRange(0, 1000000);
    history_limit->setSpecialValueText("Disabled");
    history_limit->setSuffix(" records");
    history_limit->setValue(settings.value(historyLimitSetting, 100000).toInt());
    auto* history_purge = new QSpinBox(retention_settings);
    history_purge->setObjectName("historyRetentionPurge");
    history_purge->setRange(1, 100000);
    history_purge->setSuffix(" records");
    history_purge->setValue(settings.value(historyPurgeSetting, 1000).toInt());
    retention_form->addRow("Maximum saved records", history_limit);
    retention_form->addRow("Records to erase at the limit", history_purge);
    auto* retention_apply = new QPushButton("Apply Retention", retention_settings);
    retention_apply->setObjectName("applyInspectionRetention");
    retention_form->addRow(retention_apply);
    connect(retention_apply, &QPushButton::clicked, this, [this, history_limit, history_purge] {
        if (!pageAllowed(5)) {
            return;
        }
        QSettings application_settings;
        QSettings local_settings(application_settings.fileName(), application_settings.format());
        local_settings.setValue(historyLimitSetting, history_limit->value());
        local_settings.setValue(historyPurgeSetting, history_purge->value());
        local_settings.sync();
        applyInspectionRetention();
    });
    administration_layout->addWidget(retention_settings);
    auto* gpio_settings = new QGroupBox("GPIO Output Action", administration_page);
    auto* gpio_form = new QFormLayout(gpio_settings);
    auto* gpio_enabled = new QCheckBox("Pulse a GPIO line after inspection", gpio_settings);
    gpio_enabled->setObjectName("gpioOutputEnabled");
    gpio_enabled->setChecked(settings.value(gpioEnabledSetting, false).toBool());
    auto* gpio_chip = new QLineEdit(settings.value(gpioChipSetting, "gpiochip0").toString(), gpio_settings);
    gpio_chip->setObjectName("gpioOutputChip");
    gpio_chip->setPlaceholderText("gpiochip0");
    auto* gpio_pin = new QSpinBox(gpio_settings);
    gpio_pin->setObjectName("gpioOutputPin");
    gpio_pin->setRange(0, 255);
    gpio_pin->setValue(settings.value(gpioPinSetting, 0).toInt());
    auto* gpio_pulse = new QSpinBox(gpio_settings);
    gpio_pulse->setObjectName("gpioOutputPulseMs");
    gpio_pulse->setRange(10, 10000);
    gpio_pulse->setValue(settings.value(gpioPulseSetting, 250).toInt());
    gpio_pulse->setSuffix(" ms");
    gpio_form->addRow(gpio_enabled);
    gpio_form->addRow("GPIO chip", gpio_chip);
    gpio_form->addRow("Output line/pin", gpio_pin);
    gpio_form->addRow("Pulse duration", gpio_pulse);
    auto* gpio_apply = new QPushButton("Apply GPIO Output", gpio_settings);
    gpio_apply->setObjectName("applyGpioOutput");
    gpio_form->addRow(gpio_apply);
    connect(gpio_apply, &QPushButton::clicked, this, [this, gpio_enabled, gpio_chip, gpio_pin, gpio_pulse] {
        if (!pageAllowed(5)) {
            return;
        }
        QSettings application_settings;
        QSettings local_settings(application_settings.fileName(), application_settings.format());
        local_settings.setValue(gpioEnabledSetting, gpio_enabled->isChecked());
        local_settings.setValue(gpioChipSetting, gpio_chip->text().trimmed());
        local_settings.setValue(gpioPinSetting, gpio_pin->value());
        local_settings.setValue(gpioPulseSetting, gpio_pulse->value());
        local_settings.sync();
        QMessageBox::information(this, "GPIO Output",
                                 "GPIO settings saved. Output requires gpioset and the selected chip/line on this device.");
    });
    administration_layout->addWidget(gpio_settings);
    auto* marker_settings = new QGroupBox("Engineering overlays", administration_page);
    auto* marker_form = new QFormLayout(marker_settings);
    auto* label_size = new QSpinBox(marker_settings);
    label_size->setObjectName("overlayLabelSize");
    label_size->setRange(8, 36);
    label_size->setSuffix(" px");
    auto* box_width = new QSpinBox(marker_settings);
    box_width->setObjectName("overlayBoxWidth");
    box_width->setRange(1, 12);
    box_width->setSuffix(" px");
    const ImageSelectionCanvas::MarkerAppearance defaults;
    const QSettings overlay_settings;
    label_size->setValue(overlay_settings.value("ui/overlay_label_px", defaults.label_pixels).toInt());
    box_width->setValue(overlay_settings.value("ui/overlay_box_px", defaults.stroke_pixels).toInt());
    marker_form->addRow("Label font size", label_size);
    marker_form->addRow("Bounding box line width", box_width);
    administration_layout->addWidget(marker_settings);
    const auto apply_marker_appearance = [this, label_size, box_width] {
        const ImageSelectionCanvas::MarkerAppearance appearance{label_size->value(), box_width->value()};
        for (auto* canvas : findChildren<ImageSelectionCanvas*>()) {
            canvas->setMarkerAppearance(appearance);
        }
    };
    apply_marker_appearance();
    connect(label_size, &QSpinBox::valueChanged, this, [apply_marker_appearance](int value) {
        QSettings().setValue("ui/overlay_label_px", value);
        apply_marker_appearance();
    });
    connect(box_width, &QSpinBox::valueChanged, this, [apply_marker_appearance](int value) {
        QSettings().setValue("ui/overlay_box_px", value);
        apply_marker_appearance();
    });
    scan_linkage_enabled_check_ = new QCheckBox(
        "Enable part-number and serial-number scan linkage in Production", administration_page);
    scan_linkage_enabled_check_->setObjectName("scanLinkageEnabled");
    scan_linkage_enabled_check_->setChecked(
        QSettings().value("production/scan_linkage_enabled", false).toBool());
    scan_linkage_enabled_check_->setToolTip(
        "When enabled, scan a serial-only trigger or scan a part number followed by its serial number.");
    administration_layout->addWidget(scan_linkage_enabled_check_);
    connect(scan_linkage_enabled_check_, &QCheckBox::toggled, this, [this](bool enabled) {
        QSettings().setValue("production/scan_linkage_enabled", enabled);
        production_part_number_.clear();
        production_scan_recipe_index_ = -1;
        refreshProductionRuleSummary();
        updateProductionPreview();
        refreshInspectionOverview();
    });
    inspection_linkage_status_ = new QLabel(administration_page);
    inspection_linkage_status_->setObjectName("inspectionLinkageStatus");
    inspection_linkage_status_->setWordWrap(true);
    administration_layout->addWidget(inspection_linkage_status_);

    auto* inspections_title = makeSectionTitle("Inspections", administration_page);
    administration_layout->addWidget(inspections_title);
    auto* inspections_description = new QLabel(
        "Each row is one complete inspection: its part numbers, serial format, checks (rules) and the "
        "taught objects those checks use. Select a row to see its checks and object images. "
        "Clone an inspection to start a new part number from a similar one.",
        administration_page);
    inspections_description->setObjectName("subtleMessage");
    inspections_description->setWordWrap(true);
    administration_layout->addWidget(inspections_description);
    inspections_table_ = new QTableWidget(administration_page);
    inspections_table_->setObjectName("inspectionsTable");
    inspections_table_->setColumnCount(7);
    inspections_table_->setHorizontalHeaderLabels(
        {"Inspection", "Product", "Version", "Part numbers (priority)", "Serial format", "Checks", "Objects"});
    inspections_table_->horizontalHeader()->setStretchLastSection(false);
    inspections_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    inspections_table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    inspections_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    inspections_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    inspections_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    inspections_table_->verticalHeader()->setVisible(false);
    inspections_table_->setMinimumHeight(130);
    inspections_table_->setMaximumHeight(180);
    administration_layout->addWidget(inspections_table_);

    auto* inspection_detail_row = new QHBoxLayout();
    auto* checks_column = new QVBoxLayout();
    checks_column->addWidget(new QLabel("Checks in the selected inspection", administration_page));
    inspection_checks_list_ = new QListWidget(administration_page);
    inspection_checks_list_->setObjectName("inspectionChecksList");
    inspection_checks_list_->setMinimumHeight(110);
    inspection_checks_list_->setMaximumHeight(160);
    checks_column->addWidget(inspection_checks_list_);
    auto* objects_column = new QVBoxLayout();
    objects_column->addWidget(new QLabel("Objects used (taught reference images)", administration_page));
    inspection_objects_list_ = new QListWidget(administration_page);
    inspection_objects_list_->setObjectName("inspectionObjectsList");
    inspection_objects_list_->setIconSize(QSize(72, 72));
    inspection_objects_list_->setMinimumHeight(110);
    inspection_objects_list_->setMaximumHeight(160);
    objects_column->addWidget(inspection_objects_list_);
    inspection_detail_row->addLayout(checks_column, 1);
    inspection_detail_row->addLayout(objects_column, 1);
    administration_layout->addLayout(inspection_detail_row);

    auto* inspection_actions = new QHBoxLayout();
    auto* clone_inspection_button = new QPushButton("Clone Inspection…", administration_page);
    clone_inspection_button->setObjectName("cloneInspectionButton");
    clone_inspection_button->setToolTip(
        "Copy the selected inspection's checks, objects and settings under a new recipe ID and part number.");
    inspection_actions->addWidget(clone_inspection_button);
    auto* change_inspection_recipe = new QPushButton("Change Inspection Recipe…", administration_page);
    change_inspection_recipe->setObjectName("changeInspectionRecipeButton");
    auto* remove_inspection = new QPushButton("Remove Inspection…", administration_page);
    remove_inspection->setObjectName("removeInspectionButton");
    inspection_actions->addWidget(change_inspection_recipe);
    inspection_actions->addWidget(remove_inspection);
    inspection_actions->addStretch();
    connect(change_inspection_recipe, &QPushButton::clicked, this, &MainWindow::changeInspectionRecipe);
    connect(remove_inspection, &QPushButton::clicked, this, &MainWindow::removeInspection);
    administration_layout->addLayout(inspection_actions);
    connect(inspections_table_, &QTableWidget::currentCellChanged, this,
            [this] { refreshInspectionDetails(); });
    connect(clone_inspection_button, &QPushButton::clicked, this, &MainWindow::cloneInspection);

    administration_layout->addWidget(makeSectionTitle("Scan mappings", administration_page));
    auto* linkage_description = new QLabel(
        "Map a part number followed by a serial, or configure a serial-only trigger. "
        "Changes create a new recipe version.",
        administration_page);
    linkage_description->setObjectName("scanLinkageDescription");
    linkage_description->setWordWrap(true);
    administration_layout->addWidget(linkage_description);
    scan_linkage_table_ = new QTableWidget(administration_page);
    scan_linkage_table_->setObjectName("scanLinkageTable");
    scan_linkage_table_->setColumnCount(4);
    scan_linkage_table_->setHorizontalHeaderLabels(
        {"Recipe", "Part-number pattern", "Priority", "Serial pattern"});
    scan_linkage_table_->horizontalHeader()->setStretchLastSection(true);
    scan_linkage_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    scan_linkage_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    scan_linkage_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    scan_linkage_table_->verticalHeader()->setVisible(false);
    scan_linkage_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    scan_linkage_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    scan_linkage_table_->setMaximumHeight(120);
    administration_layout->addWidget(scan_linkage_table_);
    auto* linkage_actions = new QHBoxLayout();
    auto* add_linkage_button = new QPushButton("Add Mapping", administration_page);
    auto* edit_linkage_button = new QPushButton("Edit Mapping", administration_page);
    auto* remove_linkage_button = new QPushButton("Remove Mapping", administration_page);
    add_linkage_button->setObjectName("addScanLinkageButton");
    edit_linkage_button->setObjectName("editScanLinkageButton");
    remove_linkage_button->setObjectName("removeScanLinkageButton");
    linkage_actions->addWidget(add_linkage_button);
    linkage_actions->addWidget(edit_linkage_button);
    linkage_actions->addWidget(remove_linkage_button);
    auto* serial_only_button = new QPushButton("Serial-only Trigger", administration_page);
    serial_only_button->setObjectName("serialOnlyTriggerButton");
    linkage_actions->addWidget(serial_only_button);
    connect(serial_only_button, &QPushButton::clicked, this, [this] { configureSerialOnlyTrigger(); });
    linkage_actions->addStretch();
    administration_layout->addLayout(linkage_actions);
    connect(add_linkage_button, &QPushButton::clicked, this, &MainWindow::addScanLinkageMapping);
    connect(edit_linkage_button, &QPushButton::clicked, this, &MainWindow::editScanLinkageMapping);
    connect(remove_linkage_button, &QPushButton::clicked, this, &MainWindow::removeScanLinkageMapping);
    users_table_ = new QTableWidget(administration_page);
    users_table_->setObjectName("usersTable");
    users_table_->setColumnCount(3);
    users_table_->setHorizontalHeaderLabels({"Username", "Display name", "Role"});
    users_table_->horizontalHeader()->setStretchLastSection(true);
    users_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    users_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    users_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    users_table_->verticalHeader()->setVisible(false);
    users_table_->setMinimumHeight(140);
    administration_layout->addWidget(users_table_, 1);
    auto* user_actions = new QHBoxLayout();
    auto* add_user_button = new QPushButton("Add User", administration_page);
    add_user_button->setObjectName("addUserButton");
    auto* role_user_button = new QPushButton("Change Role", administration_page);
    role_user_button->setObjectName("changeUserRoleButton");
    auto* remove_user_button = new QPushButton("Remove User", administration_page);
    remove_user_button->setObjectName("removeUserButton");
    add_user_button->setMinimumHeight(32);
    role_user_button->setMinimumHeight(32);
    remove_user_button->setMinimumHeight(32);
    user_actions->addWidget(add_user_button);
    user_actions->addWidget(role_user_button);
    user_actions->addWidget(remove_user_button);
    user_actions->addStretch();
    administration_layout->addLayout(user_actions);
    connect(add_user_button, &QPushButton::clicked, this, &MainWindow::addUser);
    connect(role_user_button, &QPushButton::clicked, this, &MainWindow::changeUserRole);
    connect(remove_user_button, &QPushButton::clicked, this, &MainWindow::removeUser);
    auto* clear_history_button = new QPushButton("Clear Inspection History", administration_page);
    clear_history_button->setObjectName("clearInspectionHistoryButton");
    clear_history_button->setToolTip(
        "Delete saved inspection history records. Evidence image files are retained.");
    administration_layout->insertWidget(administration_layout->indexOf(storage_settings) + 1, clear_history_button);
    connect(clear_history_button, &QPushButton::clicked,
            this, &MainWindow::clearInspectionHistory);
    auto* administration_scroll = new QScrollArea(pages_);
    administration_scroll->setObjectName("administrationScroll");
    administration_scroll->setWidgetResizable(true);
    administration_scroll->setFrameShape(QFrame::NoFrame);
    administration_scroll->setWidget(administration_page);
    administration_scroll->viewport()->setAutoFillBackground(false);
    administration_scroll->viewport()->setObjectName("administrationViewport");
    administration_page->setObjectName("administrationPage");
    pages_->addWidget(administration_scroll);

    initializeRecipeStorage(database_path);
    refreshRecipes();
    refreshScanLinkageMappings();
    applyIndustrialTheme();
    navigateTo(0);

    camera_capture_ = new camera::CameraManager(this);
    connect(camera_capture_, &camera::CameraManager::frameReady,
            this, [this](const QImage& image, quint64 sequence, qint64 timestamp_ns) {
                const int rotation = camera_capture_->settings().rotation_degrees;
                latest_camera_image_ = rotation == 0 ? image : image.transformed(QTransform().rotate(rotation));
                last_camera_sequence_ = sequence;
                last_camera_timestamp_ns_ = timestamp_ns;
                last_camera_frame_received_ = std::chrono::steady_clock::now();
                if (camera_preview_ && !production_frame_frozen_ &&
                    last_camera_frame_received_ - last_preview_display_ >=
                        std::chrono::microseconds(1000000 / preview_fps_limit_ - 2000)) {
                    last_preview_display_ = last_camera_frame_received_;
                    ++displayed_frames_;
                    updateProductionPreview();
                    last_preview_render_ms_ = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - last_preview_display_).count();
                }
                if (!camera_status_->property("ready").toBool()) {
                    camera_status_->setText(
                        QString("LIVE  •  ENGINEERING TEST MODE  •  NOT PRODUCTION-QUALIFIED  •  %1")
                            .arg(QString::fromStdString(camera_capture_->selectedCamera())));
                    camera_status_->setProperty("ready", true);
                    camera_status_->style()->unpolish(camera_status_);
                    camera_status_->style()->polish(camera_status_);
                }
                if (pages_ && pages_->currentIndex() == 2 &&
                    vision_live_feedback_ && vision_live_feedback_->isChecked() &&
                    selected_vision_image_.isNull()) {
                    scheduleVisionUpdate();
                }

            });
    connect(camera_capture_, &camera::CameraManager::captureError,
            this, [this](const QString& message) {
                camera_capture_->stop();
                latest_camera_image_ = {};
                camera_preview_->setFrame({});
                camera_status_->setText("CAMERA UNAVAILABLE  •  " + message +
                                        "  •  Retrying automatically");
                camera_status_->setProperty("ready", false);
                camera_status_->style()->unpolish(camera_status_);
                camera_status_->style()->polish(camera_status_);
                if (pages_ && pages_->currentIndex() == 4) {
                    updateDiagnostics();
                }
            });
    if (start_camera) {
        const QSettings settings;
        const bool low = defaultCameraProfile() == 0;
        preview_fps_limit_ = std::clamp(settings.value("camera/preview_fps", low ? 10 : 30).toInt(), 1, 30);
        cv::setNumThreads(std::clamp(settings.value("camera/threads", low ? 2 : 4).toInt(), 1, 8));
        camera_status_->setText("CAMERA UNAVAILABLE  •  Searching for CAM-0 or USB microscope…");
        camera_retry_timer_ = new QTimer(this);
        camera_retry_timer_->setInterval(3000);
        connect(camera_retry_timer_, &QTimer::timeout, this, [this] {
            if (camera_capture_ && !camera_capture_->isRunning() &&
                !camera_device_selector_->view()->isVisible()) {
                refreshCameraDevices();
            }
        });
        camera_retry_timer_->start();
        QTimer::singleShot(250, this, &MainWindow::refreshCameraDevices);
    } else {
        camera_status_->setText("CAMERA DISABLED  •  UI test mode");
    }
    refreshProductionRecipes();
    refreshUsers();
    applyPermissions();
}

int MainWindow::currentPageIndex() const {
    return pages_ ? pages_->currentIndex() : -1;
}

void MainWindow::setVisionLabVisible(bool visible) {
    if (auto* tabs = findChild<QTabWidget*>("engineerTabs")) {
        tabs->setTabVisible(0, visible);
    }
}

bool MainWindow::pageAllowed(int page_index) const {
    if (!require_login_) {
        return true;
    }
    // Pages: 0 Production, 1 Recipes, 2 Engineer, 3 History, 4 Diagnostics, 5 Administration.
    if (page_index == 0) {
        return true;
    }
    if (current_role_ == "Administrator") {
        return true;
    }
    if (current_role_ == "Engineer") {
        return page_index != 5;
    }
    if (current_role_ == "Operator") {
        return page_index == 0 || page_index == 3;
    }
    return false;
}

void MainWindow::applyPermissions() {
    const QStringList ids = {
        "navProduction", "navRecipes", "navEngineer", "navHistory", "navDiagnostics", "navAdministration"
    };
    for (int index = 0; index < ids.size(); ++index) {
        if (auto* button = findChild<QPushButton*>(ids[index])) {
            const bool allowed = pageAllowed(index);
            button->setEnabled(allowed);
            button->setToolTip(allowed ? QString{} : QStringLiteral("Locked: your role does not have access."));
        }
    }
    if (session_label_) {
        session_label_->setText(current_username_.isEmpty()
                                    ? QString{}
                                    : QString("Signed in: %1 (%2)").arg(current_username_, current_role_));
    }
}

bool MainWindow::signIn() {
    if (!require_login_) {
        return true;
    }
    if (!user_repository_) {
        QMessageBox::critical(this, "Sign-in unavailable",
                              i18n::translate("The local account database could not be opened.") + "\n" +
                                  recipe_notice_->text());
        return false;
    }
    LoginDialog dialog(*user_repository_);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    current_username_ = dialog.user().username;
    current_role_ = dialog.user().role.trimmed();
    for (const QString& role : {QStringLiteral("Operator"), QStringLiteral("Engineer"),
                                QStringLiteral("Administrator")}) {
        if (current_role_.compare(role, Qt::CaseInsensitive) == 0) {
            current_role_ = role;
            break;
        }
    }
    applyPermissions();
    navigateTo(0);
    refreshUsers();
    return true;
}

void MainWindow::signOut() {
    if (!require_login_) {
        return;
    }
    hide();
    current_username_.clear();
    current_role_.clear();
    applyPermissions();
    if (!signIn()) {
        qApp->quit();
        return;
    }
    showMaximized();
}

void MainWindow::navigateTo(int page_index) {
    if (!pages_ || page_index < 0 || page_index >= pages_->count()) {
        return;
    }
    if (!pageAllowed(page_index)) {
        QMessageBox::information(this, "Access restricted",
                                 "Your account does not have access to this section.");
        return;
    }
    if (page_index == 2) {
        findChild<QTabWidget*>("engineerTabs")->setCurrentWidget(teaching_page_);
    }
    pages_->setCurrentIndex(page_index);
    if (page_index == 0) {
        QTimer::singleShot(0, this, [this] {
            if (pages_->currentIndex() == 0 && !camera_device_selector_->hasFocus() &&
                !camera_device_selector_->view()->isVisible()) {
                barcode_input_->setFocus(Qt::OtherFocusReason);
            }
        });
        production_navigation_expanded_ = false;
        sidebar_->hide();
        top_bar_widget_->hide();
        content_layout_->setContentsMargins(0, 0, 0, 0);
        production_navigation_button_->setText("MENU");
    } else {
        production_navigation_expanded_ = true;
        sidebar_->show();
        top_bar_widget_->show();
        content_layout_->setContentsMargins(14, 10, 14, 12);
        production_navigation_button_->setText("HIDE MENU");
    }
    if (page_index == 3) {
        refreshHistory();
    } else if (page_index == 4) {
        updateDiagnostics();
    } else if (page_index == 5) {
        // Recipes and taught objects are edited on other pages, so rebuild this page's view when it opens.
        refreshInspectionOverview();
        refreshUsers();
    }

    const QStringList names = {
        "navProduction", "navRecipes", "navEngineer", "navHistory", "navDiagnostics", "navAdministration"
    };
    for (int index = 0; index < names.size(); ++index) {
        if (auto* button = findChild<QPushButton*>(names[index])) {
            button->setChecked(index == page_index);
        }
    }
}

void MainWindow::initializeRecipeStorage(const QString& database_path) {
    const QSettings settings;
    const QString storage_directory =
        database_path.isEmpty() || database_path == QStringLiteral(":memory:")
            ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
            : QFileInfo(database_path).absolutePath();
    if (!storage_directory.isEmpty()) {
        legacy_image_directory_ = QDir(storage_directory).filePath("inspection-images");
        if (teaching_page_) {
            teaching_page_->setStorageRoot(QDir(storage_directory).filePath("object-references"));
        }
    }
    pass_image_directory_ = legacy_image_directory_.isEmpty() ? QString{} :
                            QDir(legacy_image_directory_).filePath("PASS");
    reject_image_directory_ = legacy_image_directory_.isEmpty() ? QString{} :
                              QDir(legacy_image_directory_).filePath("REJECT");
    database_path_ = database_path;
    if (database_path.isEmpty()) {
        pass_image_directory_ = settings.value(passFolderSetting, pass_image_directory_).toString();
        reject_image_directory_ = settings.value(rejectFolderSetting, reject_image_directory_).toString();
        const QString folder = settings.value(databaseFolderSetting).toString();
        if (!folder.isEmpty()) {
            database_path_ = QDir(folder).filePath(databaseFileName);
            if (!QFileInfo(database_path_).isFile()) {
                refreshStorageLocations();
                recipe_notice_->setText(i18n::translate("Database file is unavailable: %1").arg(database_path_));
                return;
            }
        } else if (!storage_directory.isEmpty()) {
            database_path_ = QDir(storage_directory).filePath(databaseFileName);
        }
    }
    refreshStorageLocations();
    const QString& path = database_path_;
    if (path.isEmpty() || (path != QStringLiteral(":memory:") &&
                           !QDir().mkpath(QFileInfo(path).absolutePath()))) {
        recipe_notice_->setText("RECIPE STORAGE UNAVAILABLE  •  Cannot create the database directory.");
        return;
    }

    database_ = std::make_unique<database::DatabaseManager>(path.toStdString());
    if (!database_->open() || !database_->initializeSchema()) {
        recipe_notice_->setText(
            QString("RECIPE STORAGE ERROR  •  %1").arg(QString::fromStdString(database_->lastError())));
        return;
    }

    recipe_repository_ = std::make_unique<database::RecipeRepository>(*database_);
    user_repository_ = std::make_unique<database::UserRepository>(*database_);
    result_repository_ = std::make_unique<database::ResultRepository>(*database_);
    std::vector<database::RecipeRecord> saved_versions;
    if (!recipe_repository_->listVersions(saved_versions, true)) {
        recipe_notice_->setText(
            QString("RECIPE STORAGE ERROR  •  %1").arg(QString::fromStdString(database_->lastError())));
        return;
    }

    try {
        for (const auto& saved : saved_versions) {
            const auto imported = recipe_manager_.importRecipeJson(saved.definition_json);
            if (!imported.has_value()) {
                throw std::runtime_error(
                    "Duplicate saved recipe version: " + saved.recipe_id + " " + saved.version);
            }
            if (!saved.archived) {
                recipe_rows_.push_back(*imported);
            }
        }
    } catch (const std::exception& error) {
        recipe_notice_->setText(
            QString("RECIPE DATA ERROR  •  %1").arg(QString::fromUtf8(error.what())));
        return;
    }

    recipe_notice_->setText(
        QString("Versioned recipes are stored locally in %1").arg(QDir::toNativeSeparators(path)));
}

void MainWindow::refreshStorageLocations() {
    const auto show = [this](const char* name, const QString& path) {
        if (auto* field = findChild<QLineEdit*>(name)) {
            field->setText(QDir::toNativeSeparators(path));
            field->setCursorPosition(0);
            field->setToolTip(field->text());
        }
    };
    show("databaseStoragePath", database_path_);
    show("passStoragePath", pass_image_directory_);
    show("rejectStoragePath", reject_image_directory_);
    show("legacyStoragePath", legacy_image_directory_);
}

bool MainWindow::relocateDatabase(const QString& folder) {
    const auto fail = [this](const QString& message) {
        QMessageBox::warning(this, "Database Location", message);
        return false;
    };
    if (!database_ || !database_->isOpen() || !result_repository_) {
        return fail(i18n::translate("The current database is unavailable."));
    }
    const QString canonical_folder = QFileInfo(folder).canonicalFilePath();
    if (canonical_folder.isEmpty()) {
        return fail(i18n::translate("Cannot write to folder: %1").arg(folder));
    }
    const QFileInfo current(database_path_);
    const QString destination = QDir(canonical_folder).filePath(databaseFileName);
    if (canonical_folder == current.dir().canonicalPath()) {
        return true;
    }
    if (QFileInfo::exists(destination)) {
        return fail(i18n::translate("A database already exists at %1. Choose a different folder.").arg(destination));
    }
    if (QMessageBox::question(
            this, "Database Location",
            i18n::translate("Copy the database to %1 and continue using the new copy? The original will be kept.")
                .arg(destination),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return false;
    }

    QTemporaryFile staging(QDir(canonical_folder).filePath(".industrialvision-db-XXXXXX"));
    if (!staging.open()) {
        return fail(staging.errorString());
    }
    staging.close();
    database::DatabaseManager copy(staging.fileName().toStdString());
    if (!database_->backupTo(copy)) {
        return fail(QString::fromStdString(copy.lastError()));
    }
    copy.close();
    if (!QFile::rename(staging.fileName(), destination)) {
        return fail(i18n::translate("Could not create database file: %1").arg(destination));
    }
    auto replacement = std::make_unique<database::DatabaseManager>(destination.toStdString());
    if (!replacement->open()) {
        QFile::remove(destination);
        return fail(QString::fromStdString(replacement->lastError()));
    }
    if (!saveStorageFolderSetting(databaseFolderSetting, canonical_folder)) {
        replacement->close();
        QFile::remove(destination);
        return fail(i18n::translate("Could not save storage settings."));
    }
    recipe_repository_ = std::make_unique<database::RecipeRepository>(*replacement);
    user_repository_ = std::make_unique<database::UserRepository>(*replacement);
    result_repository_ = std::make_unique<database::ResultRepository>(*replacement);
    database_ = std::move(replacement);
    database_path_ = destination;
    recipe_notice_->setText(i18n::translate("Versioned recipes are stored locally in %1").arg(destination));
    return true;
}

void MainWindow::refreshRecipeRulesData() {
    if (presence_dirty_label_ && presence_dirty_label_->text().startsWith("●")) {
        const int answer = QMessageBox::question(
            this, "Discard unsaved inspection edits?",
            "Refreshing may discard unsaved inspection edits. Continue?",
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            return;
        }
    }

    QString previous_recipe;
    QString previous_rule;
    if (engineer_recipe_selector_ && engineer_recipe_selector_->currentData().toInt() >= 0) {
        const int index = engineer_recipe_selector_->currentData().toInt();
        if (static_cast<std::size_t>(index) < recipe_rows_.size()) {
            const auto& recipe = recipe_rows_[static_cast<std::size_t>(index)];
            previous_recipe = QString::fromStdString(recipe.recipe_id + "@" + recipe.version);
        }
    }
    if (presence_rules_table_) {
        const int row = presence_rules_table_->currentRow();
        const int index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
        if (row >= 0 && index >= 0 &&
            static_cast<std::size_t>(index) < recipe_rows_.size() &&
            static_cast<std::size_t>(row) < recipe_rows_[static_cast<std::size_t>(index)].presence_rules.size()) {
            previous_rule = QString::fromStdString(
                recipe_rows_[static_cast<std::size_t>(index)].presence_rules[static_cast<std::size_t>(row)].id);
        }
    }

    std::vector<database::RecipeRecord> saved_versions;
    if (!recipe_repository_ || !recipe_repository_->listVersions(saved_versions, true)) {
        QMessageBox::critical(this, "Refresh failed",
                              recipe_repository_ && database_
                                  ? QString::fromStdString(database_->lastError())
                                  : "Recipe storage is unavailable.");
        return;
    }
    try {
        recipe_manager_ = inspection::RecipeManager{};
        recipe_rows_.clear();
        for (const auto& saved : saved_versions) {
            const auto imported = recipe_manager_.importRecipeJson(saved.definition_json);
            if (!imported.has_value()) {
                throw std::runtime_error("Duplicate saved recipe version");
            }
            if (!saved.archived) {
                recipe_rows_.push_back(*imported);
            }
        }
        refreshRecipes();
        if (engineer_recipe_selector_ && !previous_recipe.isEmpty()) {
            for (int i = 0; i < engineer_recipe_selector_->count(); ++i) {
                const int recipe_index = engineer_recipe_selector_->itemData(i).toInt();
                if (static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) continue;
                const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
                if (QString::fromStdString(recipe.recipe_id + "@" + recipe.version) == previous_recipe) {
                    engineer_recipe_selector_->setCurrentIndex(i);
                    break;
                }
            }
        }
        if (!previous_rule.isEmpty() && presence_rules_table_) {
            const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
            if (recipe_index >= 0 && static_cast<std::size_t>(recipe_index) < recipe_rows_.size()) {
                const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
                for (std::size_t i = 0; i < recipe.presence_rules.size(); ++i) {
                    if (QString::fromStdString(recipe.presence_rules[i].id) == previous_rule) {
                        presence_rules_table_->selectRow(static_cast<int>(i));
                        break;
                    }
                }
            }
        }
        refreshObjectDefinitions();
        if (presence_dirty_label_) presence_dirty_label_->setText("Saved");
        QMessageBox::information(this, "Recipe rules refreshed",
                                 "Recipes, rules, taught objects, and states refreshed.");
    } catch (const std::exception& error) {
        QMessageBox::critical(this, "Refresh failed", QString::fromUtf8(error.what()));
    }
}

void MainWindow::refreshRecipes(int selected_recipe_index) {
    if (!recipes_table_) {
        return;
    }

    recipes_table_->setRowCount(0);
    for (std::size_t row = 0; row < recipe_rows_.size(); ++row) {
        const auto& recipe = recipe_rows_[row];
        recipes_table_->insertRow(static_cast<int>(row));
        auto* id_item = new QTableWidgetItem(QString::fromStdString(recipe.recipe_id));
        id_item->setFlags(id_item->flags() | Qt::ItemIsUserCheckable);
        id_item->setCheckState(Qt::Unchecked);
        recipes_table_->setItem(static_cast<int>(row), 0, id_item);
        recipes_table_->setItem(static_cast<int>(row), 1, new QTableWidgetItem(QString::fromStdString(recipe.product_name)));
        recipes_table_->setItem(static_cast<int>(row), 2, new QTableWidgetItem(QString::fromStdString(recipe.product_id)));
        recipes_table_->setItem(static_cast<int>(row), 3, new QTableWidgetItem(QString::fromStdString(recipe.version)));
        recipes_table_->setItem(static_cast<int>(row), 4, new QTableWidgetItem(QString::number(recipe.rules.size())));
    }
    if (engineer_recipe_selector_) {
        const QSignalBlocker blocker(engineer_recipe_selector_);
        const int selected = selected_recipe_index >= 0
                                 ? selected_recipe_index
                                 : engineer_recipe_selector_->currentData().toInt();
        engineer_recipe_selector_->clear();
        for (std::size_t offset = 0; offset < recipe_rows_.size(); ++offset) {
            const std::size_t i = recipe_rows_.size() - 1 - offset;
            const auto& recipe = recipe_rows_[i];
            const QString label = QString("%1  •  %2  •  v%3")
                .arg(QString::fromStdString(recipe.recipe_id),
                     QString::fromStdString(recipe.product_name),
                     QString::fromStdString(recipe.version));
            engineer_recipe_selector_->addItem(label, static_cast<int>(i));
        }
        if (!recipe_rows_.empty()) {
            const int index = selected >= 0
                                  ? engineer_recipe_selector_->findData(selected)
                                  : 0;
            engineer_recipe_selector_->setCurrentIndex(index >= 0 ? index : 0);
        }
    }
    refreshEngineerRecipes();
    refreshProductionRecipes();
    refreshScanLinkageMappings();
}

void MainWindow::refreshProductionRecipes() {
    if (!production_recipe_selector_) {
        return;
    }
    const QSignalBlocker blocker(production_recipe_selector_);
    production_recipe_selector_->setVisible(false);
    production_recipe_selector_->setEnabled(false);
    production_recipe_selector_->clear();
    for (std::size_t offset = 0; offset < recipe_rows_.size(); ++offset) {
        const std::size_t i = recipe_rows_.size() - 1 - offset;
        const auto& recipe = recipe_rows_[i];
        if (!inspectionActive(recipe) || !isLatestRecipeVersion(recipe_rows_, i)) {
            continue;
        }
        const auto enabled_presence = static_cast<std::size_t>(std::count_if(
            recipe.presence_rules.begin(), recipe.presence_rules.end(),
            [](const inspection::PresenceRule& rule) { return rule.enabled; }));
        const QString label = QString("%1  •  v%2  •  %3 inspections")
            .arg(QString::fromStdString(recipe.recipe_id),
                 QString::fromStdString(recipe.version))
            .arg(recipe.rules.size() + enabled_presence);
        production_recipe_selector_->addItem(label, static_cast<int>(i));
    }
    if (!recipe_rows_.empty()) {
        production_recipe_selector_->setCurrentIndex(0);
    }
    refreshProductionRuleSummary();
    updateProductionPreview();
}

void MainWindow::refreshHistory() {
    if (!history_table_) {
        return;
    }
    history_table_->setRowCount(0);
    if (!result_repository_) {
        return;
    }
    std::vector<database::InspectionResultRecord> records;
    if (!result_repository_->listRecent(records)) {
        QMessageBox::critical(this, "History load failed", QString::fromStdString(database_->lastError()));
        return;
    }
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto& record = records[i];
        const int row = static_cast<int>(i);
        history_table_->insertRow(row);
        history_table_->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(record.created_at)));
        history_table_->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(
            record.serial_number.empty() ? record.barcode : record.serial_number)));
        history_table_->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(record.recipe_id)));
        history_table_->setItem(row, 3, centeredItem(QString::fromStdString(record.recipe_version)));
        history_table_->setItem(row, 4, centeredItem(QString::fromStdString(record.status)));
        history_table_->setItem(row, 5, centeredItem(QString::number(record.score, 'f', 0)));
        history_table_->setItem(row, 6, new QTableWidgetItem(QString::fromStdString(record.notes)));
        history_table_->setItem(row, 7, new QTableWidgetItem(QString::fromStdString(record.part_number)));
        history_table_->setItem(row, 8, new QTableWidgetItem(QString::fromStdString(record.inspection_id)));
    }
}

void MainWindow::refreshPresenceRules() {
    if (!presence_rules_table_ || !engineer_recipe_selector_) {
        return;
    }
    const QSignalBlocker blocker(presence_rules_table_);
    presence_rules_table_->setRowCount(0);
    const int recipe_index = engineer_recipe_selector_->currentData().toInt();
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        return;
    }
    const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    presence_rules_table_->setRowCount(static_cast<int>(recipe.presence_rules.size()));
    for (std::size_t i = 0; i < recipe.presence_rules.size(); ++i) {
        const auto& rule = recipe.presence_rules[i];
        const int row = static_cast<int>(i);
        presence_rules_table_->setItem(row, 0,
            new QTableWidgetItem(rule.display_name.empty()
                                     ? QString::fromStdString(rule.id)
                                     : QString::fromStdString(rule.display_name)));
        presence_rules_table_->setItem(row, 1,
            new QTableWidgetItem(rule.object_name.empty()
                                     ? QString::fromStdString(rule.object_id)
                                     : QString::fromStdString(rule.object_name)));
        presence_rules_table_->setItem(row, 2, centeredItem(QString::number(rule.x)));
        presence_rules_table_->setItem(row, 3, centeredItem(QString::number(rule.y)));
        presence_rules_table_->setItem(row, 4, centeredItem(QString::number(rule.width)));
        presence_rules_table_->setItem(row, 5, centeredItem(QString::number(rule.height)));
        presence_rules_table_->setItem(row, 6,
            centeredItem(QString::number(rule.threshold, 'f', 2)));
        presence_rules_table_->setItem(row, 7,
            centeredItem(QString("%1 / %2").arg(rule.tolerance_x).arg(rule.tolerance_y)));
        presence_rules_table_->setItem(row, 8, centeredItem(rule.enabled ? "Yes" : "No"));
    }
    refreshRecipeRulesVisual();
}

void MainWindow::refreshRecipeRulesVisual() {
    if (!recipe_rules_canvas_ || !presence_object_combo_ || !presence_rules_table_) {
        return;
    }
    struct LoadingGuard {
        bool& flag;
        explicit LoadingGuard(bool& f) : flag(f) { flag = true; }
        ~LoadingGuard() { flag = false; }
    } loading_guard(presence_loading_);

    const QImage source = !selected_vision_image_.isNull()
                              ? selected_vision_image_
                              : latest_camera_image_;
    if (!source.isNull() && (recipe_rules_canvas_->image().isNull() ||
                             recipe_rules_canvas_->image().size() != source.size())) {
        recipe_rules_canvas_->setImage(source);
        recipe_rules_canvas_->setTeachMode(true);
    }

    const QString root = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath("object-references");
    industrialvision::teaching::ReferenceStore store(root);
    const auto listing = store.list();

    const QString previous_object = presence_object_combo_->currentData().toString();
    const int previous_row = presence_rules_table_->currentRow();
    {
        const QSignalBlocker blocker(presence_object_combo_);
        presence_object_combo_->clear();
        for (const auto& object : listing.objects) {
            presence_object_combo_->addItem(QStringLiteral("%1 — %2 references")
                                                .arg(object.name)
                                                .arg(object.reference_count),
                                            object.id);
        }
        int selected_object = -1;
        if (previous_object.isEmpty() && previous_row >= 0 && engineer_recipe_selector_) {
            const int recipe_index = engineer_recipe_selector_->currentData().toInt();
            if (recipe_index >= 0 && static_cast<std::size_t>(recipe_index) < recipe_rows_.size()) {
                const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
                if (static_cast<std::size_t>(previous_row) < recipe.presence_rules.size()) {
                    selected_object = presence_object_combo_->findData(
                        QString::fromStdString(recipe.presence_rules[static_cast<std::size_t>(previous_row)].object_id));
                }
            }
        } else {
            selected_object = presence_object_combo_->findData(previous_object);
        }
        if (selected_object >= 0) {
            presence_object_combo_->setCurrentIndex(selected_object);
        }
    }

    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        presence_object_thumbnail_->setText("Select a recipe");
        return;
    }
    const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];

    {
        const QSignalBlocker blocker(presence_rules_table_);
        if (!pending_select_rule_id_.empty()) {
            for (std::size_t i = 0; i < recipe.presence_rules.size(); ++i) {
                if (recipe.presence_rules[i].id == pending_select_rule_id_) {
                    presence_creating_new_ = false;
                    presence_rules_table_->selectRow(static_cast<int>(i));
                    break;
                }
            }
            pending_select_rule_id_.clear();
        }
        if (presence_rules_table_->currentRow() < 0 && !recipe.presence_rules.empty() && !presence_creating_new_) {
            presence_rules_table_->selectRow(0);
        }
    }

    std::vector<industrialvision::ui::ImageSelectionCanvas::Marker> markers;
    for (std::size_t i = 0; i < recipe.presence_rules.size(); ++i) {
        const auto& rule = recipe.presence_rules[i];
        markers.push_back({{rule.x, rule.y, rule.width, rule.height},
                           i == static_cast<std::size_t>(presence_rules_table_->currentRow())
                               ? QColor("#00e5ff")
                               : QColor(rule.enabled ? "#78dba5" : "#8fa3b8"),
                           QString::fromStdString(rule.display_name), false, {}});
    }
    recipe_rules_canvas_->setMarkers(markers);

    const int row = presence_rules_table_->currentRow();
    if (!presence_creating_new_ && row >= 0 && static_cast<std::size_t>(row) < recipe.presence_rules.size()) {
        const QSignalBlocker object_blocker(presence_object_combo_);
        const auto& rule = recipe.presence_rules[static_cast<std::size_t>(row)];
        const QSignalBlocker name_blocker(presence_name_edit_);
        const QSignalBlocker threshold_blocker(presence_threshold_spin_);
        const QSignalBlocker tolerance_x_blocker(presence_tolerance_x_spin_);
        const QSignalBlocker tolerance_y_blocker(presence_tolerance_y_spin_);
        const QSignalBlocker search_margin_x_blocker(presence_search_margin_x_spin_);
        const QSignalBlocker search_margin_y_blocker(presence_search_margin_y_spin_);
        const QSignalBlocker enabled_blocker(presence_enabled_check_);
        presence_name_edit_->setText(QString::fromStdString(rule.display_name));
        presence_threshold_spin_->setValue(rule.threshold);
        presence_tolerance_x_spin_->setValue(rule.tolerance_x);
        presence_tolerance_y_spin_->setValue(rule.tolerance_y);
        presence_search_margin_x_spin_->setValue(rule.search_margin_x >= 0
                                                     ? rule.search_margin_x
                                                     : rule.tolerance_x);
        presence_search_margin_y_spin_->setValue(rule.search_margin_y >= 0
                                                     ? rule.search_margin_y
                                                     : rule.tolerance_y);
        presence_enabled_check_->setChecked(rule.enabled);
        presence_segmentation_draft_ = rule.segmentation;
        const int object_index = presence_object_combo_->findData(QString::fromStdString(rule.object_id));
        if (object_index >= 0) {
            presence_object_combo_->setCurrentIndex(object_index);
        } else {
            presence_object_combo_->setCurrentIndex(-1);
            presence_test_result_->setText("The taught object reference is missing or deleted. Reassign another object.");
        }
        recipe_rules_canvas_->setSelectionRect({rule.x, rule.y, rule.width, rule.height});
        pending_required_state_id_ = QString::fromStdString(rule.required_state_id);
        pending_state_conditions_.clear();
        for (const auto& condition : rule.state_conditions) {
            pending_state_conditions_.push_back(condition);
        }
        markPresenceDirty(false);
    }
    refreshPresenceObjectPreview();
}

void MainWindow::refreshPresenceObjectPreview() {
    populatePresenceStates();
    const QString root = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath("object-references");
    industrialvision::teaching::ReferenceStore store(root);
    const QString object_id = presence_object_combo_->currentData().toString();
    if (object_id.isEmpty()) {
        presence_object_thumbnail_->setText("No object selected");
    } else {
        industrialvision::teaching::ObjectLoad loaded = store.load(object_id);
        if (!loaded.ok || loaded.definition.references.empty()) {
            presence_object_thumbnail_->setText("Object reference unavailable");
        } else {
            const auto& reference = loaded.definition.references.front();
            QString error;
            cv::Mat source = store.loadImage(object_id, reference.source_file, &error);
            if (!source.empty()) {
                cv::Mat rgb;
                cv::cvtColor(source, rgb, cv::COLOR_BGR2RGB);
                QImage thumbnail(rgb.data, rgb.cols, rgb.rows,
                                 static_cast<int>(rgb.step), QImage::Format_RGB888);
                presence_object_thumbnail_->setPixmap(
                    QPixmap::fromImage(thumbnail.copy()).scaled(
                        presence_object_thumbnail_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            } else {
                presence_object_thumbnail_->setText(error.isEmpty()
                                                        ? "No preview available"
                                                        : error);
            }
        }
    }
}

inspection::RecipeInspectionResult MainWindow::evaluatePresenceRules(
    const inspection::RecipeVersion& recipe, const cv::Mat& bgr,
    const std::string& only_rule_id) const {
    const QString root = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath("object-references");
    return inspection::evaluateRecipe(recipe, bgr, root, only_rule_id);
}

void MainWindow::savePresenceRuleFromVisualEditor() {
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Select a recipe version before saving a presence rule.");
        return;
    }
    if (!recipe_rules_canvas_ || recipe_rules_canvas_->selection().isEmpty()) {
        QMessageBox::information(this, "Draw an inspection ROI",
                                 "Draw or select a fixed camera ROI before saving the rule.");
        return;
    }
    const QString name = presence_name_edit_->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, "Inspection name required", "Enter a name for this presence rule.");
        return;
    }
    const QString object_id = presence_object_combo_->currentData().toString();
    if (object_id.isEmpty()) {
        QMessageBox::warning(this, "Object required", "Select a taught object for this ROI.");
        return;
    }

    const QString root = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath("object-references");
    industrialvision::teaching::ReferenceStore store(root);
    industrialvision::teaching::ObjectLoad loaded = store.load(object_id);
    if (!loaded.ok || loaded.definition.references.empty()) {
        QMessageBox::warning(this, "Object unavailable",
                             QString("Cannot load taught object: %1").arg(loaded.error));
        return;
    }

    const QRect selection = recipe_rules_canvas_->selection();

    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    inspection::PresenceRule rule;
    const int row = (!presence_creating_new_ && presence_rules_table_) ? presence_rules_table_->currentRow() : -1;
    if (row >= 0 && static_cast<std::size_t>(row) < recipe.presence_rules.size()) {
        rule = recipe.presence_rules[static_cast<std::size_t>(row)];
    } else {
        rule.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    }
    pending_select_rule_id_ = rule.id;
    rule.display_name = name.toStdString();
    rule.object_id = object_id.toStdString();
    rule.object_name = loaded.definition.name.toStdString();
    rule.x = selection.x();
    rule.y = selection.y();
    rule.width = selection.width();
    rule.height = selection.height();
    rule.threshold = presence_threshold_spin_->value();
    rule.tolerance_x = presence_tolerance_x_spin_->value();
    rule.tolerance_y = presence_tolerance_y_spin_->value();
    rule.search_margin_x = presence_search_margin_x_spin_->value();
    rule.search_margin_y = presence_search_margin_y_spin_->value();
    rule.enabled = presence_enabled_check_->isChecked();
    rule.segmentation = presence_segmentation_draft_;
    rule.state_conditions.clear();
    rule.required_state_id.clear();
    rule.required_state_name.clear();
    if (presence_state_conditions_table_) {
        for (int i = 0; i < presence_state_conditions_table_->rowCount(); ++i) {
            auto* condition = qobject_cast<QComboBox*>(
                presence_state_conditions_table_->cellWidget(i, 1));
            auto* state_item = presence_state_conditions_table_->item(i, 0);
            if (!condition || !state_item) {
                continue;
            }
            inspection::StateCondition saved;
            saved.state_id = condition->property("stateId").toString().toStdString();
            saved.state_name = condition->property("stateName").toString().toStdString();
            saved.condition = condition->currentData().toString().toStdString();
            rule.state_conditions.push_back(std::move(saved));
        }
    }

    if (row >= 0 && static_cast<std::size_t>(row) < recipe.presence_rules.size()) {
        recipe.presence_rules[static_cast<std::size_t>(row)] = std::move(rule);
    } else {
        recipe.presence_rules.push_back(std::move(rule));
    }
    saveEngineerRecipe(std::move(recipe));
    markPresenceDirty(false);
    presence_test_result_->setText("Rule saved in a new immutable recipe version.");
}

void MainWindow::editPresenceSegmentation() {
    const int recipe_index = engineer_recipe_selector_->currentData().toInt();
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Select a recipe before editing a silhouette.");
        return;
    }
    const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    const int row = presence_creating_new_ ? -1 : presence_rules_table_->currentRow();
    const std::string current_id = row >= 0 && static_cast<std::size_t>(row) < recipe.presence_rules.size()
                                       ? recipe.presence_rules[static_cast<std::size_t>(row)].id
                                       : std::string{};
    const QString root = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath("object-references");
    const auto loaded = teaching::ReferenceStore(root).load(presence_object_combo_->currentData().toString());
    if (!loaded.ok || loaded.definition.references.empty()) {
        QMessageBox::information(this, "Object required", "Select a taught object with reference images.");
        return;
    }

    auto draft = presence_segmentation_draft_;
    QDialog dialog(this);
    dialog.setObjectName("presenceSegmentationDialog");
    dialog.setWindowTitle("Silhouette and Separation");
    dialog.resize(740, 730);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel("Click around the object's outline on each reference. The matched pose places this "
                            "outline on the inspection image.", &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* form = new QFormLayout();
    layout->addLayout(form);
    auto* reference = new QComboBox(&dialog);
    reference->setObjectName("segmentationReference");
    for (const auto& example : loaded.definition.references) {
        reference->addItem(example.label, example.id);
    }
    form->addRow("Taught reference", reference);
    auto* canvas = new ImageSelectionCanvas(&dialog);
    canvas->setObjectName("segmentationReferenceCanvas");
    canvas->setNavigationEnabled(true);
    canvas->setPointInputEnabled(true);
    layout->addWidget(canvas, 1);
    auto* actions = new QHBoxLayout();
    layout->addLayout(actions);
    auto* undo = new QPushButton("Undo Point", &dialog);
    auto* clear = new QPushButton("Clear Silhouette", &dialog);
    actions->addWidget(undo);
    actions->addWidget(clear);
    auto* mark_landmark = new QPushButton("Mark Landmark", &dialog);
    mark_landmark->setObjectName("markPresenceLandmarkButton");
    mark_landmark->setCheckable(true);
    auto* calibrate_mm = new QPushButton("Calibrate mm…", &dialog);
    calibrate_mm->setObjectName("calibratePresenceDistanceButton");
    calibrate_mm->setCheckable(true);
    actions->addWidget(mark_landmark);
    actions->addWidget(calibrate_mm);
    actions->addStretch();
    auto* landmark_name = new QLineEdit(QString::fromStdString(draft.landmark_name), &dialog);
    landmark_name->setObjectName("presenceLandmarkName");
    landmark_name->setMaxLength(64);
    landmark_name->setPlaceholderText("e.g. CPA tip");
    auto* landmark_row = new QHBoxLayout();
    auto* clear_landmark = new QPushButton("Clear Landmark", &dialog);
    landmark_row->addWidget(landmark_name, 1);
    landmark_row->addWidget(clear_landmark);
    form->addRow("Landmark name", landmark_row);
    std::vector<cv::Point> calibration_points;

    auto* comparison = new QComboBox(&dialog);
    comparison->setObjectName("segmentationComparisonRule");
    comparison->addItem("No separation check", QString{});
    for (const auto& candidate : recipe.presence_rules) {
        if (candidate.enabled && candidate.id != current_id) {
            comparison->addItem(QString::fromStdString(candidate.display_name.empty()
                                                           ? candidate.id : candidate.display_name),
                                QString::fromStdString(candidate.id));
        }
    }
    const auto peer_id = QString::fromStdString(draft.comparison_rule_id);
    if (!peer_id.isEmpty() && comparison->findData(peer_id) < 0) {
        comparison->addItem("Comparison inspection unavailable", peer_id);
    }
    comparison->setCurrentIndex(comparison->findData(peer_id));
    auto* gap = new QDoubleSpinBox(&dialog);
    gap->setObjectName("segmentationMinimumGap");
    gap->setRange(0.0, 100000.0);
    gap->setDecimals(4);
    auto* maximum_enabled = new QCheckBox("Maximum distance", &dialog);
    maximum_enabled->setObjectName("segmentationMaximumEnabled");
    maximum_enabled->setChecked(draft.maximum_gap_px.has_value());
    auto* maximum = new QDoubleSpinBox(&dialog);
    maximum->setObjectName("segmentationMaximumGap");
    maximum->setRange(0.0, 100000.0);
    maximum->setDecimals(4);
    auto* method = new QComboBox(&dialog);
    method->setObjectName("presenceDistanceMethod");
    method->addItem("Closest silhouette edges");
    method->addItem("Named landmarks");
    method->setCurrentIndex(draft.point_distance ? 1 : 0);
    const auto factor = [&] { return draft.mm_per_pixel > 0.0 ? draft.mm_per_pixel : 1.0; };
    const auto update_units = [&] {
        const QString suffix = draft.mm_per_pixel > 0.0 ? " mm" : " px";
        gap->setSuffix(suffix);
        maximum->setSuffix(suffix);
    };
    update_units();
    gap->setValue(draft.minimum_gap_px * factor());
    maximum->setValue(draft.maximum_gap_px.value_or(draft.minimum_gap_px) * factor());
    auto* checks = new QFormLayout();
    checks->addRow("Measure between", method);
    checks->addRow("Compare with", comparison);
    auto* fail_if_missing = new QCheckBox("Fail if either component is not detected", &dialog);
    fail_if_missing->setChecked(draft.fail_if_missing);
    checks->addRow(fail_if_missing);
    checks->addRow("Minimum distance", gap);
    checks->addRow(maximum_enabled, maximum);
    layout->addLayout(checks);
    QImage limit_image;
    auto* photo_actions = new QHBoxLayout();
    auto* load_limit_image = new QPushButton("Load Limit Photo…", &dialog);
    load_limit_image->setObjectName("loadLimitPhotoButton");
    photo_actions->addWidget(load_limit_image);
    auto* photo_minimum = new QPushButton("Use Current Frame as Minimum", &dialog);
    photo_minimum->setObjectName("useFrameAsMinimumButton");
    auto* photo_maximum = new QPushButton("Use Current Frame as Maximum", &dialog);
    photo_maximum->setObjectName("useFrameAsMaximumButton");
    photo_actions->addWidget(photo_minimum);
    photo_actions->addWidget(photo_maximum);
    auto* clear_scale = new QPushButton("Use Pixels", &dialog);
    clear_scale->setEnabled(draft.mm_per_pixel > 0.0);
    photo_actions->addWidget(clear_scale);
    layout->addLayout(photo_actions);
    auto* help = new QLabel(&dialog);
    help->setWordWrap(true);
    layout->addWidget(help);
    auto* measurement_label = new QLabel(&dialog);
    measurement_label->setWordWrap(true);
    layout->addWidget(measurement_label);
    const auto update_comparison = [&] {
        const bool configured = comparison->currentIndex() > 0;
        gap->setEnabled(configured);
        fail_if_missing->setEnabled(configured);
        maximum_enabled->setEnabled(configured);
        maximum->setEnabled(configured && maximum_enabled->isChecked());
        photo_minimum->setEnabled(configured && !current_id.empty());
        photo_maximum->setEnabled(configured && !current_id.empty());
        help->setText(method->currentIndex() == 0
            ? "0 px rejects contact or overlap. Draw a silhouette for the comparison inspection too."
            : "Name and mark one landmark in each inspection. Mark the same physical point on every reference.");
    };
    connect(comparison, &QComboBox::currentIndexChanged, &dialog, update_comparison);
    connect(method, &QComboBox::currentIndexChanged, &dialog, update_comparison);
    connect(maximum_enabled, &QCheckBox::toggled, &dialog, update_comparison);
    update_comparison();

    const auto reference_id = [reference] { return reference->currentData().toString().toStdString(); };
    const auto refresh = [&] {
        std::vector<ImageSelectionCanvas::Marker> markers;
        const auto found = draft.reference_contours.find(reference_id());
        const bool has_contour = found != draft.reference_contours.end() && !found->second.empty();
        undo->setEnabled(has_contour);
        clear->setEnabled(has_contour);
        if (has_contour) {
            markers.push_back(silhouetteMarker(found->second, QColor("#00e5ff")));
        }
        const auto anchor = draft.reference_landmarks.find(reference_id());
        clear_landmark->setEnabled(anchor != draft.reference_landmarks.end());
        if (anchor != draft.reference_landmarks.end()) {
            markers.push_back(silhouetteMarker({anchor->second}, QColor("#ffc552"), landmark_name->text().trimmed()));
        }
        if (!calibration_points.empty()) {
            markers.push_back(silhouetteMarker(calibration_points, QColor("#78dba5")));
        }
        canvas->setMarkers(std::move(markers));
    };
    const auto show_reference = [&](int index) {
        calibration_points.clear();
        mark_landmark->setChecked(false);
        calibrate_mm->setChecked(false);
        canvas->setImage(bgrToImage(loaded.definition.references.at(static_cast<std::size_t>(index)).crop));
        refresh();
    };
    connect(reference, &QComboBox::currentIndexChanged, &dialog, show_reference);
    connect(clear_landmark, &QPushButton::clicked, &dialog, [&] {
        draft.reference_landmarks.erase(reference_id());
        refresh();
    });
    connect(clear_scale, &QPushButton::clicked, &dialog, [&] {
        const double previous_factor = factor();
        draft.mm_per_pixel = 0.0;
        draft.calibration_frame_size = {};
        calibrate_mm->setChecked(false);
        update_units();
        gap->setValue(gap->value() / previous_factor);
        maximum->setValue(maximum->value() / previous_factor);
        clear_scale->setEnabled(false);
        measurement_label->clear();
    });
    connect(landmark_name, &QLineEdit::textChanged, &dialog, refresh);
    connect(mark_landmark, &QPushButton::toggled, &dialog, [&](bool active) {
        if (active) {
            calibrate_mm->setChecked(false);
            measurement_label->setText("Click the named landmark on the reference.");
        }
    });
    connect(calibrate_mm, &QPushButton::toggled, &dialog, [&](bool active) {
        calibration_points.clear();
        refresh();
        if (active) {
            mark_landmark->setChecked(false);
            measurement_label->setText("Click the two ends of a known length on the reference, in the plane of the parts.");
        }
    });
    connect(canvas, &ImageSelectionCanvas::imagePointClicked, &dialog, [&](const QPoint& point) {
        const cv::Point vertex(point.x(), point.y());
        if (mark_landmark->isChecked()) {
            draft.reference_landmarks[reference_id()] = vertex;
            mark_landmark->setChecked(false);
            measurement_label->clear();
        } else if (calibrate_mm->isChecked()) {
            if (calibration_points.empty()) {
                calibration_points.push_back(vertex);
            } else if (calibration_points.front() != vertex) {
                calibration_points.push_back(vertex);
                refresh();
                bool ok = false;
                const double known = QInputDialog::getDouble(&dialog, "Calibrate millimetres",
                    "Known distance (mm)", 10.0, 0.001, 100000.0, 3, &ok);
                if (ok) {
                    const double previous_factor = factor();
                    const double minimum = gap->value();
                    const double upper = maximum->value();
                    const bool already_calibrated = draft.mm_per_pixel > 0.0;
                    draft.mm_per_pixel = known / cv::norm(calibration_points[0] - calibration_points[1]);
                    draft.calibration_frame_size = loaded.definition.references.at(
                        static_cast<std::size_t>(reference->currentIndex())).source_size;
                    update_units();
                    if (!already_calibrated) {
                        gap->setValue(minimum * factor() / previous_factor);
                        maximum->setValue(upper * factor() / previous_factor);
                    }
                    clear_scale->setEnabled(true);
                    measurement_label->setText("Millimetre calibration applied. Use the same camera geometry and image size.");
                }
                calibrate_mm->setChecked(false);
            }
        } else {
            auto& points = draft.reference_contours[reference_id()];
            if (points.size() < 1024 && (points.empty() || points.back() != vertex)) {
                points.push_back(vertex);
            }
        }
        refresh();
    });
    connect(load_limit_image, &QPushButton::clicked, &dialog, [&] {
        const QString file = QFileDialog::getOpenFileName(&dialog, i18n::translate("Load Limit Photo"),
                                                         {}, "Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff)");
        if (file.isEmpty()) {
            return;
        }
        QImage image(file);
        if (image.isNull()) {
            measurement_label->setText("Could not read the limit photo.");
            return;
        }
        limit_image = std::move(image);
        measurement_label->setText(QString("Limit photo: %1").arg(QFileInfo(file).fileName()));
        photo_minimum->setText("Use Photo as Minimum");
        photo_maximum->setText("Use Photo as Maximum");
    });
    const auto use_frame = [&](bool as_maximum) {
        const QImage frame = !limit_image.isNull() ? limit_image
            : !selected_vision_image_.isNull() ? selected_vision_image_ : latest_camera_image_;
        if (frame.isNull() || current_id.empty()) {
            measurement_label->setText("Save the inspection and load or capture a test image first.");
            return;
        }
        auto test_recipe = recipe;
        auto& rule = test_recipe.presence_rules.at(static_cast<std::size_t>(row));
        rule.segmentation = draft;
        rule.segmentation.comparison_rule_id = comparison->currentData().toString().toStdString();
        rule.segmentation.point_distance = method->currentIndex() == 1;
        rule.segmentation.landmark_name = landmark_name->text().trimmed().toStdString();
        rule.segmentation.minimum_gap_px = 0.0;
        rule.segmentation.maximum_gap_px.reset();
        try {
            const auto bgr = camera::OpenCvFrameConverter::toBgr(frame.convertToFormat(QImage::Format_RGB888));
            const auto result = evaluatePresenceRules(test_recipe, bgr, rule.id);
            if (result.presence_results.empty() || !result.presence_results.front().separation_px) {
                measurement_label->setText(result.presence_results.empty()
                    ? QString("No distance could be measured.")
                    : QString::fromStdString(result.presence_results.front().reason));
                return;
            }
            const double value = *result.presence_results.front().separation_px * factor();
            if (method->currentIndex() == 0 && value <= 0.0) {
                measurement_label->setText("The silhouettes touch or overlap. Use a frame with an acceptable separation.");
                return;
            }
            if (as_maximum) {
                maximum_enabled->setChecked(true);
                maximum->setValue(std::ceil(value * 10000.0) / 10000.0);
            } else {
                gap->setValue(std::floor(value * 10000.0) / 10000.0);
            }
            measurement_label->setText(QString("Measured distance: %1%2").arg(value, 0, 'f', 4).arg(gap->suffix()));
        } catch (const std::exception& error) {
            measurement_label->setText(QString::fromUtf8(error.what()));
        }
    };
    connect(photo_minimum, &QPushButton::clicked, &dialog, [&] { use_frame(false); });
    connect(photo_maximum, &QPushButton::clicked, &dialog, [&] { use_frame(true); });
    connect(undo, &QPushButton::clicked, &dialog, [&] {
        draft.reference_contours.at(reference_id()).pop_back();
        refresh();
    });
    connect(clear, &QPushButton::clicked, &dialog, [&] {
        draft.reference_contours.erase(reference_id());
        refresh();
    });
    show_reference(reference->currentIndex());

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, [&] {
        for (int index = 0; index < reference->count(); ++index) {
            const auto id = reference->itemData(index).toString().toStdString();
            const auto found = draft.reference_contours.find(id);
            if (found != draft.reference_contours.end() && !found->second.empty() &&
                (found->second.size() < 3 || std::abs(cv::contourArea(found->second)) < 1.0)) {
                reference->setCurrentIndex(index);
                QMessageBox::warning(&dialog, "Incomplete silhouette",
                                     "Mark at least three points around the object, or clear the silhouette.");
                return;
            }
        }
        for (auto it = draft.reference_contours.begin(); it != draft.reference_contours.end();) {
            if (it->second.empty() || reference->findData(QString::fromStdString(it->first)) < 0) {
                it = draft.reference_contours.erase(it);
            } else {
                ++it;
            }
        }
        draft.comparison_rule_id = comparison->currentData().toString().toStdString();
        draft.fail_if_missing = !draft.comparison_rule_id.empty() && fail_if_missing->isChecked();
        draft.point_distance = method->currentIndex() == 1;
        draft.landmark_name = landmark_name->text().trimmed().toStdString();
        if ((!draft.reference_landmarks.empty() && draft.landmark_name.empty()) ||
            (!draft.comparison_rule_id.empty() && draft.point_distance && draft.reference_landmarks.empty())) {
            QMessageBox::warning(&dialog, "Named landmark required", "Enter a landmark name and mark its location on the reference.");
            return;
        }
        if (!draft.comparison_rule_id.empty() && !draft.point_distance && draft.reference_contours.empty()) {
            QMessageBox::warning(&dialog, "Silhouette required", "Mark a silhouette before adding a separation check.");
            return;
        }
        if (!draft.comparison_rule_id.empty() && maximum_enabled->isChecked() && maximum->value() < gap->value()) {
            QMessageBox::warning(&dialog, "Invalid distance range", "The maximum distance must be at least the minimum.");
            return;
        }
        draft.minimum_gap_px = comparison->currentIndex() > 0 ? gap->value() / factor() : 0.0;
        draft.maximum_gap_px = comparison->currentIndex() > 0 && maximum_enabled->isChecked()
                                   ? std::optional<double>(maximum->value() / factor()) : std::nullopt;
        dialog.accept();
    });
    if (dialog.exec() == QDialog::Accepted) {
        presence_segmentation_draft_ = std::move(draft);
        markPresenceDirty(true);
    }
}

void MainWindow::testSelectedPresenceRule() {
    if (!recipe_rules_canvas_ || !presence_rules_table_) {
        return;
    }
    const QImage source = !selected_vision_image_.isNull()
                              ? selected_vision_image_
                              : latest_camera_image_;
    if (source.isNull()) {
        presence_test_result_->setText("HOLD — load an image or freeze a live frame.");
        return;
    }

    QRect selection = recipe_rules_canvas_->selection();
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        presence_test_result_->setText("ERROR — select a recipe first.");
        return;
    }

    inspection::PresenceRule draft;
    const int row = presence_rules_table_->currentRow();
    auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    if (row >= 0 && static_cast<std::size_t>(row) < recipe.presence_rules.size()) {
        draft = recipe.presence_rules[static_cast<std::size_t>(row)];
        if (selection.isEmpty()) {
            selection = QRect(draft.x, draft.y, draft.width, draft.height);
            recipe_rules_canvas_->setSelectionRect(selection);
        }
    }

    if (selection.isEmpty()) {
        presence_test_result_->setText("HOLD — draw or select an inspection ROI.");
        return;
    }
    const QString object_id = presence_object_combo_->currentData().toString();
    if (object_id.isEmpty()) {
        presence_test_result_->setText("HOLD — select a taught object.");
        return;
    }

    draft.id = draft.id.empty() ? QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString() : draft.id;
    draft.display_name = presence_name_edit_->text().trimmed().isEmpty()
                             ? (draft.display_name.empty() ? draft.id : draft.display_name)
                             : presence_name_edit_->text().trimmed().toStdString();
    draft.object_id = object_id.toStdString();
    draft.x = selection.x();
    draft.y = selection.y();
    draft.width = selection.width();
    draft.height = selection.height();
    draft.threshold = presence_threshold_spin_->value();
    draft.tolerance_x = presence_tolerance_x_spin_->value();
    draft.tolerance_y = presence_tolerance_y_spin_->value();
    draft.search_margin_x = presence_search_margin_x_spin_->value();
    draft.search_margin_y = presence_search_margin_y_spin_->value();
    draft.enabled = true;
    draft.segmentation = presence_segmentation_draft_;
    draft.required_state_id = presence_state_combo_->currentData().toString().toStdString();
    draft.required_state_name = draft.required_state_id.empty() ? std::string{}
                                                                : presence_state_combo_->currentText().toStdString();
    draft.object_name = presence_object_combo_->currentText().section(" — ", 0, 0).toStdString();

    try {
        const cv::Mat bgr = camera::OpenCvFrameConverter::toBgr(
            source.convertToFormat(QImage::Format_RGB888));
        inspection::RecipeVersion test_recipe = recipe;
        if (row >= 0 && static_cast<std::size_t>(row) < test_recipe.presence_rules.size()) {
            test_recipe.presence_rules[static_cast<std::size_t>(row)] = draft;
        } else {
            test_recipe.presence_rules.push_back(draft);
        }
        const auto evaluation = evaluatePresenceRules(test_recipe, bgr, draft.id);
        if (evaluation.presence_results.empty()) {
            presence_test_result_->setText("HOLD — no presence rule was evaluated.");
            return;
        }
        const auto& result = evaluation.presence_results.front();
        const QString status =
            result.outcome == inspection::InspectionOutcome::Pass ? "PASS" :
            result.outcome == inspection::InspectionOutcome::Fail ? "FAIL" :
            result.outcome == inspection::InspectionOutcome::Hold ? "HOLD" : "ERROR";
        presence_test_result_->setText(
            QString("Inspection: %1\nRequired object: %2 (reference %3, %4×%5 px)\n"
                    "Result: %6\nSimilarity: %7 (raw correlation) / required %8\n"
                    "Position deviation from ROI centre: X %9 px, Y %10 px — allowed ±%11 / ±%12 px\n"
                    "Search area: %13×%14 at (%15,%16), margin ±%17 / ±%18 px\n"
                    "State: required %19, recognized %20\n"
                    "Reason: %21\nProcessing time: %22 ms")
                .arg(QString::fromStdString(result.rule_name))
                .arg(QString::fromStdString(result.object_name.empty() ? result.object_id : result.object_name),
                     QString::fromStdString(result.reference_label.empty() ? "n/a" : result.reference_label))
                .arg(result.reference_width).arg(result.reference_height)
                .arg(status)
                .arg(result.similarity, 0, 'f', 3)
                .arg(result.required_threshold, 0, 'f', 3)
                .arg(result.offset_x).arg(result.offset_y)
                .arg(result.tolerance_x).arg(result.tolerance_y)
                .arg(result.search_width).arg(result.search_height)
                .arg(result.search_x).arg(result.search_y)
                .arg(result.search_margin_x).arg(result.search_margin_y)
                .arg(result.required_state.empty() ? QStringLiteral("none") : QString::fromStdString(result.required_state))
                .arg(result.recognized_state.empty() ? QStringLiteral("n/a") : QString::fromStdString(result.recognized_state))
                .arg(QString::fromStdString(result.reason))
                .arg(result.elapsed_ms, 0, 'f', 0));

        std::vector<industrialvision::ui::ImageSelectionCanvas::Marker> markers;
        markers.push_back({{draft.x, draft.y, draft.width, draft.height},
                           status == "PASS" ? QColor("#78dba5") :
                           status == "FAIL" ? QColor("#ff8b7a") :
                           status == "HOLD" ? QColor("#f6c75b") : QColor("#aab4c0"),
                           QString("%1 — %2").arg(QString::fromStdString(draft.display_name), status),
                           false, {}});
        if (result.search_width > 0) {
            markers.push_back({{result.search_x, result.search_y, result.search_width, result.search_height},
                               QColor("#8fa3b8"), "Search area", true, {}});
        }
        if (!result.silhouette.empty()) {
            markers.push_back(silhouetteMarker(result.silhouette, QColor("#4db7ff"), "Silhouette"));
        } else if (result.detected_width > 0 && result.detected_height > 0) {
            markers.push_back({{result.detected_x, result.detected_y,
                                result.detected_width, result.detected_height},
                               QColor("#4db7ff"), "Detected footprint", true, {}});
        }
        addLandmarkMarkers(markers, result);
        recipe_rules_canvas_->setMarkers(markers);
    } catch (const std::exception& error) {
        presence_test_result_->setText(QString("ERROR — %1").arg(QString::fromUtf8(error.what())));
    }
}

void MainWindow::markPresenceDirty(bool dirty) {
    if (!presence_dirty_label_) {
        return;
    }
    presence_dirty_label_->setText(dirty ? QStringLiteral("● Unsaved changes — press Save Rule to create a new recipe version")
                                         : QStringLiteral("Saved"));
    presence_dirty_label_->setStyleSheet(dirty ? "color:#f6c75b;font-weight:600;" : "color:#78dba5;");
}

void MainWindow::populatePresenceStates() {
    if (!presence_state_conditions_table_ || !presence_object_combo_) {
        return;
    }
    presence_state_conditions_table_->setRowCount(0);
    const QString object_id = presence_object_combo_->currentData().toString();
    if (!object_id.isEmpty()) {
        const QString root = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                 .filePath("object-references");
        const auto loaded = industrialvision::teaching::ReferenceStore(root).load(object_id);
        if (loaded.ok) {
            for (const auto& state : loaded.definition.states) {
                const int row = presence_state_conditions_table_->rowCount();
                presence_state_conditions_table_->insertRow(row);
                presence_state_conditions_table_->setItem(row, 0,
                    new QTableWidgetItem(state.name));
                auto* condition = new QComboBox(presence_state_conditions_table_);
                condition->setObjectName("presenceStateCondition_" + state.id);
                condition->addItem("IGNORE", "IGNORE");
                condition->addItem("ACCEPT", "ACCEPT");
                condition->addItem("REJECT", "REJECT");
                QString condition_value = "IGNORE";
                for (const auto& saved : pending_state_conditions_) {
                    if (saved.state_id == state.id.toStdString()) {
                        condition_value = QString::fromStdString(saved.condition);
                        break;
                    }
                }
                if (!pending_state_conditions_.empty() &&
                    pending_required_state_id_.isEmpty() == false &&
                    state.id == pending_required_state_id_) {
                    condition_value = "ACCEPT";
                }
                const int condition_index = condition->findData(condition_value);
                condition->setCurrentIndex(condition_index >= 0 ? condition_index : 0);
                presence_state_conditions_table_->setCellWidget(row, 1, condition);
                condition->setProperty("stateId", state.id);
                condition->setProperty("stateName", state.name);
                connect(condition, qOverload<int>(&QComboBox::currentIndexChanged),
                        this, [this](int) { markPresenceDirty(true); });
            }
        }
    }
}

void MainWindow::testCompleteRecipe() {
    if (!complete_recipe_results_table_) {
        return;
    }
    complete_recipe_results_table_->setRowCount(0);
    const QImage source = !selected_vision_image_.isNull()
                              ? selected_vision_image_
                              : latest_camera_image_;
    if (source.isNull()) {
        presence_test_result_->setText("HOLD — load an image or freeze a live frame.");
        return;
    }
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        presence_test_result_->setText("ERROR — select a recipe first.");
        return;
    }

    try {
        const cv::Mat bgr = camera::OpenCvFrameConverter::toBgr(
            source.convertToFormat(QImage::Format_RGB888));
        const auto evaluation = evaluatePresenceRules(
            recipe_rows_[static_cast<std::size_t>(recipe_index)], bgr);

        std::vector<industrialvision::ui::ImageSelectionCanvas::Marker> markers;
        for (const auto& rule_result : evaluation.presence_results) {
            const int row = complete_recipe_results_table_->rowCount();
            complete_recipe_results_table_->insertRow(row);
            const QString outcome =
                rule_result.outcome == inspection::InspectionOutcome::Pass ? "PASS" :
                rule_result.outcome == inspection::InspectionOutcome::Fail ? "FAIL" :
                rule_result.outcome == inspection::InspectionOutcome::Hold ? "HOLD" : "ERROR";
            const QColor color =
                outcome == "PASS" ? QColor("#78dba5") :
                outcome == "FAIL" ? QColor("#ff8b7a") :
                outcome == "HOLD" ? QColor("#f6c75b") : QColor("#aab4c0");
            complete_recipe_results_table_->setItem(row, 0,
                new QTableWidgetItem(QString::fromStdString(rule_result.rule_name)));
            complete_recipe_results_table_->setItem(row, 1,
                new QTableWidgetItem(QString::fromStdString(
                    rule_result.object_name.empty() ? rule_result.object_id : rule_result.object_name)));
            complete_recipe_results_table_->setItem(row, 2,
                centeredItem(rule_result.similarity >= 0
                                 ? QString::number(rule_result.similarity, 'f', 3)
                                 : "N/A"));
            complete_recipe_results_table_->setItem(row, 3,
                centeredItem(QString("%1 / %2 px")
                                 .arg(rule_result.offset_x)
                                 .arg(rule_result.offset_y)));
            complete_recipe_results_table_->setItem(row, 4,
                centeredItem(rule_result.required_threshold >= 0
                                 ? QString::number(rule_result.required_threshold, 'f', 3)
                                 : "N/A"));
            complete_recipe_results_table_->setItem(row, 5, centeredItem(outcome));
            complete_recipe_results_table_->setItem(row, 6,
                new QTableWidgetItem(QString::fromStdString(rule_result.reason)));

            markers.push_back({{rule_result.x, rule_result.y, rule_result.width, rule_result.height},
                               color,
                               QString("%1 — %2").arg(QString::fromStdString(rule_result.rule_name), outcome),
                               false, {}});
            if (!rule_result.silhouette.empty()) {
                markers.push_back(silhouetteMarker(rule_result.silhouette, color, "Silhouette"));
            } else if (rule_result.detected_width > 0 && rule_result.detected_height > 0) {
                markers.push_back({{rule_result.detected_x, rule_result.detected_y,
                                    rule_result.detected_width, rule_result.detected_height},
                                   QColor("#4db7ff"), "Detected", true, {}});
            }
            addLandmarkMarkers(markers, rule_result);
        }
        if (recipe_rules_canvas_) {
            recipe_rules_canvas_->setMarkers(markers);
        }

        const QString overall =
            evaluation.overall == inspection::InspectionOutcome::Pass ? "PASS" :
            evaluation.overall == inspection::InspectionOutcome::Fail ? "FAIL" :
            evaluation.overall == inspection::InspectionOutcome::Hold ? "HOLD" : "ERROR";
        presence_test_result_->setText(
            QString("Complete recipe: %1 — %2 enabled, %3 evaluated, "
                    "%4 PASS, %5 FAIL, %6 HOLD, %7 ERROR — %8 ms")
                .arg(overall)
                .arg(evaluation.enabled_rule_count)
                .arg(evaluation.evaluated_rule_count)
                .arg(evaluation.pass_count)
                .arg(evaluation.fail_count)
                .arg(evaluation.hold_count)
                .arg(evaluation.error_count)
                .arg(evaluation.elapsed_ms, 0, 'f', 1));
    } catch (const std::exception& error) {
        presence_test_result_->setText(QString("ERROR — %1").arg(QString::fromUtf8(error.what())));
    }
}

void MainWindow::refreshEngineerRecipes() {
    if (!engineer_recipe_selector_ || !rules_table_) {
        return;
    }
    const bool has_generic_selection = rules_table_->currentRow() >= 0;
    if (edit_rule_button_) edit_rule_button_->setEnabled(has_generic_selection);
    if (remove_rule_button_) remove_rule_button_->setEnabled(has_generic_selection);
    if (test_rule_button_) test_rule_button_->setEnabled(has_generic_selection);
    const int recipe_index = engineer_recipe_selector_->currentData().toInt();
    rules_table_->setRowCount(0);
    refreshPresenceRules();
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        refreshObjectDefinitions();
        return;
    }
    const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    applyPipelineConfig(pipelineConfigForRecipe(recipe));
    roi_visible_->setChecked(recipeParameter(recipe, "vision.roi.visible", 1) != 0);
    refreshObjectDefinitions();
    for (std::size_t i = 0; i < recipe.rules.size(); ++i) {
        const auto& rule = recipe.rules[i];
        const int row = static_cast<int>(i);
        rules_table_->insertRow(row);
        rules_table_->setItem(row, 0, new QTableWidgetItem(measurementDescription(rule.metric)));
        rules_table_->setItem(row, 1, centeredItem(QString::fromStdString(rule.comparator)));
        rules_table_->setItem(row, 2, centeredItem(QString::number(rule.value, 'g', 8)));
        rules_table_->setItem(row, 3, centeredItem(QString::number(rule.tolerance, 'g', 8)));
        rules_table_->setItem(row, 4, centeredItem(rule.required ? "Yes" : "No"));
        rules_table_->setItem(row, 5, centeredItem(
            rule.expect_match ? "PASS if matched" : "REJECT if matched"));
        rules_table_->setItem(row, 6, new QTableWidgetItem(QString::fromStdString(rule.defect_message)));
        rules_table_->setItem(row, 7, centeredItem("Not tested"));
    }
    scheduleVisionUpdate();
}

void MainWindow::refreshObjectDefinitions() {
    if (!object_profiles_table_ || !named_regions_table_) {
        return;
    }
    const auto selected_name = [](QTableWidget* table) -> QString {
        const int row = table->currentRow();
        return row >= 0 && table->item(row, 0) ? table->item(row, 0)->text() : QString();
    };
    const QString selected_profile = selected_name(object_profiles_table_);
    const QString selected_region = selected_name(named_regions_table_);
    object_profiles_table_->setRowCount(0);
    named_regions_table_->setRowCount(0);
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        return;
    }
    const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    for (std::size_t i = 0; i < recipe.object_profiles.size(); ++i) {
        const auto& profile = recipe.object_profiles[i];
        const int row = static_cast<int>(i);
        object_profiles_table_->insertRow(row);
        object_profiles_table_->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(profile.name)));
        object_profiles_table_->setItem(
            row, 1, new QTableWidgetItem(profile.use_pipeline_mask
                                             ? "Current OpenCV tool mask"
                                             : QString("HSV H:%1–%2 S:%3–%4 V:%5–%6")
                                                   .arg(profile.hue_min).arg(profile.hue_max)
                                                   .arg(profile.saturation_min).arg(profile.saturation_max)
                                                   .arg(profile.value_min).arg(profile.value_max)));
        QString shape = "Any contour";
        if (profile.min_corner_count == 3 && profile.max_corner_count == 3) {
            shape = "Triangle • 3 corners";
        } else if (profile.min_corner_count == 4 && profile.max_corner_count == 4) {
            shape = "Quadrilateral • 4 corners";
        } else if (profile.min_corner_count >= 5 && profile.min_circularity >= 0.65) {
            shape = "Circle-like • ≥5 corners";
        }
        shape += QString(" • AR %1–%2 • C %3–%4")
                     .arg(profile.min_aspect_ratio, 0, 'g', 3)
                     .arg(profile.max_aspect_ratio, 0, 'g', 3)
                     .arg(profile.min_circularity, 0, 'g', 3)
                     .arg(profile.max_circularity, 0, 'g', 3);
        object_profiles_table_->setItem(row, 2, new QTableWidgetItem(shape));
        object_profiles_table_->setItem(
            row, 3, new QTableWidgetItem(profile.use_pipeline_mask
                                             ? QString("%1–%2 px² • mask")
                                                   .arg(profile.min_contour_area, 0, 'g', 5)
                                                   .arg(profile.max_contour_area, 0, 'g', 5)
                                             : QString("%1–%2 px² • score ≥%3%")
                                                   .arg(profile.min_contour_area, 0, 'g', 5)
                                                   .arg(profile.max_contour_area, 0, 'g', 5)
                                                   .arg(profile.min_confidence, 0, 'g', 3)));
        const std::string identity = recipe.recipe_id + "@" + recipe.version;
        const auto count = latest_vision_result_.measurements.find("object|" + profile.name + "|count");
        QString detection_summary = "—";
        if (has_vision_result_ && latest_vision_recipe_identity_ == identity &&
            count != latest_vision_result_.measurements.end()) {
            detection_summary = QString("%1 objects").arg(static_cast<int>(count->second));
            int matched_landmarks = 0;
            for (const auto& landmark : profile.landmarks) {
                const auto found = latest_vision_result_.measurements.find(
                    "object|" + profile.name + "|landmark|" + landmark.name + "|found_count");
                if (found != latest_vision_result_.measurements.end()) {
                    matched_landmarks += static_cast<int>(found->second);
                }
            }
            if (!profile.landmarks.empty()) {
                detection_summary += QString(" • %1 point matches").arg(matched_landmarks);
            }
        }
        object_profiles_table_->setItem(row, 4, centeredItem(detection_summary));
    }
    for (std::size_t i = 0; i < recipe.named_regions.size(); ++i) {
        const auto& region = recipe.named_regions[i];
        const int row = static_cast<int>(i);
        named_regions_table_->insertRow(row);
        named_regions_table_->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(region.name)));
        named_regions_table_->setItem(row, 1, centeredItem(QString::number(region.bounds.x)));
        named_regions_table_->setItem(row, 2, centeredItem(QString::number(region.bounds.y)));
        named_regions_table_->setItem(row, 3, centeredItem(QString::number(region.bounds.width)));
        named_regions_table_->setItem(row, 4, centeredItem(QString::number(region.bounds.height)));
        named_regions_table_->setItem(
            row, 5, centeredItem(region.reference_width > 0 && region.reference_height > 0
                                     ? QString("%1 × %2").arg(region.reference_width).arg(region.reference_height)
                                     : "current image"));
    }
    const auto restore_selection = [](QTableWidget* table, const QString& name) {
        if (name.isEmpty()) {
            return;
        }
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->item(row, 0) && table->item(row, 0)->text() == name) {
                table->selectRow(row);
                return;
            }
        }
    };
    restore_selection(object_profiles_table_, selected_profile);
    restore_selection(named_regions_table_, selected_region);
}

void MainWindow::removeSelectedObjectProfile() {
    const int row = object_profiles_table_ ? object_profiles_table_->currentRow() : -1;
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (row < 0 || !object_profiles_table_->item(row, 0)) {
        QMessageBox::information(this, "Select an object type", "Select a saved object type row first.");
        return;
    }
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Select a recipe version before deleting an object type.");
        return;
    }
    const QString name = object_profiles_table_->item(row, 0)->text();
    if (QMessageBox::question(
            this, "Delete Object Type",
            QString("Delete '%1' and the recipe rules that use this object type?")
                .arg(name)) != QMessageBox::Yes) {
        return;
    }

    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    const auto target = std::find_if(
        recipe.object_profiles.begin(), recipe.object_profiles.end(),
        [&name](const vision::ObjectProfile& profile) {
            return QString::fromStdString(profile.name) == name;
        });
    if (target == recipe.object_profiles.end()) {
        QMessageBox::critical(this, "Object type not found",
                              "The selected object type is no longer in the recipe.");
        return;
    }
    const std::string deleted_name = name.toStdString();
    const std::string object_prefix = "object|" + deleted_name + "|";
    const std::string overlap_marker = "|" + deleted_name + "|";
    const auto references_object = [&object_prefix, &overlap_marker](
                                       const inspection::InspectionRule& rule) {
        if (rule.metric.rfind(object_prefix, 0) == 0) {
            return true;
        }
        return rule.metric.rfind("overlap|", 0) == 0 &&
               rule.metric.find(overlap_marker) != std::string::npos;
    };
    recipe.object_profiles.erase(target);
    recipe.rules.erase(
        std::remove_if(recipe.rules.begin(), recipe.rules.end(), references_object),
        recipe.rules.end());
    if (recipe.rule_operator == inspection::LogicalOperator::Not && recipe.rules.size() != 1) {
        recipe.rule_operator = inspection::LogicalOperator::And;
    }
    saveEngineerRecipe(std::move(recipe));
}

void MainWindow::removeSelectedNamedRegion() {
    const int row = named_regions_table_ ? named_regions_table_->currentRow() : -1;
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (row < 0 || !named_regions_table_->item(row, 0)) {
        QMessageBox::information(this, "Select a region", "Select a saved region row first.");
        return;
    }
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Select a recipe version before deleting a region.");
        return;
    }
    const QString name = named_regions_table_->item(row, 0)->text();
    if (QMessageBox::question(
            this, "Delete Named Region",
            QString("Delete '%1' and the recipe rules that use this region?")
                .arg(name)) != QMessageBox::Yes) {
        return;
    }

    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    const auto target = std::find_if(
        recipe.named_regions.begin(), recipe.named_regions.end(),
        [&name](const vision::NamedRegion& region) {
            return QString::fromStdString(region.name) == name;
        });
    if (target == recipe.named_regions.end()) {
        QMessageBox::critical(this, "Region not found",
                              "The selected region is no longer in the recipe.");
        return;
    }
    recipe.named_regions.erase(target);
    const std::string region_marker = "|inside|" + name.toStdString() + "|";
    recipe.rules.erase(
        std::remove_if(recipe.rules.begin(), recipe.rules.end(),
                       [&region_marker](const inspection::InspectionRule& rule) {
                           return rule.metric.rfind("object|", 0) == 0 &&
                                  rule.metric.find(region_marker) != std::string::npos;
                       }),
        recipe.rules.end());
    if (recipe.rule_operator == inspection::LogicalOperator::Not && recipe.rules.size() != 1) {
        recipe.rule_operator = inspection::LogicalOperator::And;
    }
    saveEngineerRecipe(std::move(recipe));
}

vision::PipelineConfig MainWindow::currentPipelineConfig() const {
    vision::PipelineConfig config;
    config.algorithm = vision_algorithm_selector_->currentData().toString().toStdString();
    config.threshold = threshold_->value();
    config.hue_min = hue_min_->value();
    config.hue_max = hue_max_->value();
    config.saturation_min = saturation_min_->value();
    config.saturation_max = saturation_max_->value();
    config.value_min = value_min_->value();
    config.value_max = value_max_->value();
    config.canny_low = canny_low_->value();
    config.canny_high = canny_high_->value();
    config.morphology_kernel = morphology_kernel_->value();
    config.min_contour_area = contour_area_->value();
    config.max_objects = max_objects_->value();
    config.invert = vision_invert_->isChecked();
    config.background_sampled = background_sampled_;
    config.background_lab_l = background_lab_l_;
    config.background_lab_a = background_lab_a_;
    config.background_lab_b = background_lab_b_;
    config.background_tolerance = background_tolerance_spin_->value();
    const QColor box_color(box_color_selector_->currentData().toString());
    if (box_color.isValid()) {
        config.box_color_red = box_color.red();
        config.box_color_green = box_color.green();
        config.box_color_blue = box_color.blue();
    }
    config.box_fill_opacity = box_fill_opacity_->value();
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index >= 0 && static_cast<std::size_t>(recipe_index) < recipe_rows_.size()) {
        const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        config.object_profiles = recipe.object_profiles;
        config.named_regions = recipe.named_regions;
        config.units_per_pixel = recipeDoubleParameter(
            recipe, "vision.scale.units_per_pixel", 0.0);
        const auto unit = recipe.parameters.find("vision.scale.unit");
        if (unit != recipe.parameters.end()) {
            config.measurement_unit = unit->second;
        }
        config.calibration_reference_width = recipeParameter(
            recipe, "vision.scale.reference_width", 0);
    }
    if (roi_enabled_->isChecked()) {
        config.rois.push_back({roi_x_->value(), roi_y_->value(),
                               roi_width_->value(), roi_height_->value(), true});
    }
    return config;
}

vision::PipelineConfig MainWindow::pipelineConfigForRecipe(
    const inspection::RecipeVersion& recipe) const {
    vision::PipelineConfig config;
    const auto algorithm = recipe.parameters.find("vision.algorithm");
    if (algorithm != recipe.parameters.end()) {
        config.algorithm = algorithm->second;
    }
    config.threshold = recipeParameter(recipe, "vision.threshold", config.threshold);
    config.hue_min = recipeParameter(recipe, "vision.hue_min", config.hue_min);
    config.hue_max = recipeParameter(recipe, "vision.hue_max", config.hue_max);
    config.saturation_min = recipeParameter(recipe, "vision.saturation_min", config.saturation_min);
    config.saturation_max = recipeParameter(recipe, "vision.saturation_max", config.saturation_max);
    config.value_min = recipeParameter(recipe, "vision.value_min", config.value_min);
    config.value_max = recipeParameter(recipe, "vision.value_max", config.value_max);
    config.canny_low = recipeParameter(recipe, "vision.canny_low", config.canny_low);
    config.canny_high = recipeParameter(recipe, "vision.canny_high", config.canny_high);
    config.morphology_kernel = recipeParameter(recipe, "vision.morphology_kernel", config.morphology_kernel);
    config.min_contour_area = recipeDoubleParameter(recipe, "vision.min_contour_area",
                                                    config.min_contour_area);
    config.max_objects = recipeParameter(recipe, "vision.max_objects", config.max_objects);
    config.invert = recipeParameter(recipe, "vision.invert", 0) != 0;
    config.background_sampled = recipeParameter(recipe, "vision.background.sampled", 0) != 0;
    config.background_lab_l = recipeDoubleParameter(recipe, "vision.background.lab_l", 0.0);
    config.background_lab_a = recipeDoubleParameter(recipe, "vision.background.lab_a", 0.0);
    config.background_lab_b = recipeDoubleParameter(recipe, "vision.background.lab_b", 0.0);
    config.background_tolerance = recipeParameter(
        recipe, "vision.background.tolerance", config.background_tolerance);
    const auto box_color = recipe.parameters.find("vision.box.color");
    if (box_color != recipe.parameters.end()) {
        const QColor parsed_color(QString::fromStdString(box_color->second));
        if (parsed_color.isValid()) {
            config.box_color_red = parsed_color.red();
            config.box_color_green = parsed_color.green();
            config.box_color_blue = parsed_color.blue();
        }
    }
    config.box_fill_opacity = recipeParameter(
        recipe, "vision.box.fill_opacity", config.box_fill_opacity);
    config.units_per_pixel = recipeDoubleParameter(recipe, "vision.scale.units_per_pixel", 0.0);
    const auto unit = recipe.parameters.find("vision.scale.unit");
    if (unit != recipe.parameters.end()) {
        config.measurement_unit = unit->second;
    }
    config.calibration_reference_width = recipeParameter(
        recipe, "vision.scale.reference_width", 0);
    config.object_profiles = recipe.object_profiles;
    config.named_regions = recipe.named_regions;
    const bool roi_enabled = recipeParameter(recipe, "vision.roi.enabled", 0) != 0;
    if (roi_enabled) {
        config.rois.push_back({
            recipeParameter(recipe, "vision.roi.x", 0),
            recipeParameter(recipe, "vision.roi.y", 0),
            recipeParameter(recipe, "vision.roi.width", 1),
            recipeParameter(recipe, "vision.roi.height", 1),
            true
        });
    }
    return config;
}

void MainWindow::storePipelineConfig(inspection::RecipeVersion& recipe) const {
    const auto config = currentPipelineConfig();
    recipe.parameters["vision.algorithm"] = config.algorithm;
    recipe.parameters["vision.threshold"] = std::to_string(config.threshold);
    recipe.parameters["vision.hue_min"] = std::to_string(config.hue_min);
    recipe.parameters["vision.hue_max"] = std::to_string(config.hue_max);
    recipe.parameters["vision.saturation_min"] = std::to_string(config.saturation_min);
    recipe.parameters["vision.saturation_max"] = std::to_string(config.saturation_max);
    recipe.parameters["vision.value_min"] = std::to_string(config.value_min);
    recipe.parameters["vision.value_max"] = std::to_string(config.value_max);
    recipe.parameters["vision.canny_low"] = std::to_string(config.canny_low);
    recipe.parameters["vision.canny_high"] = std::to_string(config.canny_high);
    recipe.parameters["vision.morphology_kernel"] = std::to_string(config.morphology_kernel);
    recipe.parameters["vision.min_contour_area"] = std::to_string(config.min_contour_area);
    recipe.parameters["vision.max_objects"] = std::to_string(config.max_objects);
    recipe.parameters["vision.invert"] = config.invert ? "1" : "0";
    recipe.parameters["vision.background.sampled"] = config.background_sampled ? "1" : "0";
    recipe.parameters["vision.background.lab_l"] = std::to_string(config.background_lab_l);
    recipe.parameters["vision.background.lab_a"] = std::to_string(config.background_lab_a);
    recipe.parameters["vision.background.lab_b"] = std::to_string(config.background_lab_b);
    recipe.parameters["vision.background.tolerance"] = std::to_string(config.background_tolerance);
    const QColor box_color(config.box_color_red, config.box_color_green, config.box_color_blue);
    recipe.parameters["vision.box.color"] = box_color.name().toStdString();
    recipe.parameters["vision.box.fill_opacity"] = std::to_string(config.box_fill_opacity);
    recipe.parameters["vision.roi.enabled"] = config.rois.empty() ? "0" : "1";
    recipe.parameters["vision.roi.visible"] = roi_visible_->isChecked() ? "1" : "0";
    if (!config.rois.empty()) {
        const auto& roi = config.rois.front();
        recipe.parameters["vision.roi.x"] = std::to_string(roi.x);
        recipe.parameters["vision.roi.y"] = std::to_string(roi.y);
        recipe.parameters["vision.roi.width"] = std::to_string(roi.width);
        recipe.parameters["vision.roi.height"] = std::to_string(roi.height);
    }
}

void MainWindow::applyPipelineConfig(const vision::PipelineConfig& config) {
    const int algorithm_index = vision_algorithm_selector_->findData(
        QString::fromStdString(config.algorithm));
    if (algorithm_index >= 0) {
        vision_algorithm_selector_->setCurrentIndex(algorithm_index);
    }
    threshold_->setValue(config.threshold);
    hue_min_->setValue(config.hue_min);
    hue_max_->setValue(config.hue_max);
    saturation_min_->setValue(config.saturation_min);
    saturation_max_->setValue(config.saturation_max);
    value_min_->setValue(config.value_min);
    value_max_->setValue(config.value_max);
    canny_low_->setValue(config.canny_low);
    canny_high_->setValue(std::max(config.canny_low + 1, config.canny_high));
    morphology_kernel_->setValue(config.morphology_kernel % 2 == 0
                                     ? config.morphology_kernel + 1
                                     : config.morphology_kernel);
    contour_area_->setValue(config.min_contour_area);
    max_objects_->setValue(std::max(0, config.max_objects));
    vision_invert_->setChecked(config.invert);
    background_sampled_ = config.background_sampled;
    background_lab_l_ = config.background_lab_l;
    background_lab_a_ = config.background_lab_a;
    background_lab_b_ = config.background_lab_b;
    background_tolerance_spin_->setValue(
        std::clamp(config.background_tolerance, 1, 128));
    const QString box_color_name = QColor(config.box_color_red, config.box_color_green,
                                          config.box_color_blue).name();
    const int box_color_index = box_color_selector_->findData(box_color_name);
    if (box_color_index >= 0) {
        box_color_selector_->setCurrentIndex(box_color_index);
    }
    box_fill_opacity_->setValue(std::clamp(config.box_fill_opacity, 0, 100));
    const bool has_roi = !config.rois.empty();
    roi_enabled_->setChecked(has_roi);
    if (has_roi) {
        const auto& roi = config.rois.front();
        roi_x_->setValue(roi.x);
        roi_y_->setValue(roi.y);
        roi_width_->setValue(roi.width);
        roi_height_->setValue(roi.height);
    }
}

void MainWindow::saveVisionSettings() {
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Create or select a recipe before saving vision settings.");
        return;
    }
    saveEngineerRecipe(recipe_rows_[static_cast<std::size_t>(recipe_index)]);
}

void MainWindow::selectVisionObject() {
    const int row = objects_table_ ? objects_table_->currentRow() : -1;
    if (!has_vision_result_ || row < 0 ||
        static_cast<std::size_t>(row) >= displayed_blobs_.size()) {
        has_selected_vision_blob_ = false;
        selected_blob_missed_frames_ = 0;
        if (has_vision_result_ && vision_preview_) {
            vision_preview_->setImage(bgrToImage(latest_vision_display_));
        }
        return;
    }
    const auto& blob = displayed_blobs_[static_cast<std::size_t>(row)];
    selected_vision_blob_ = blob;
    has_selected_vision_blob_ = true;
    selected_blob_missed_frames_ = 0;
    cv::Mat overlay = latest_vision_display_.empty()
                          ? latest_vision_result_.overlay.clone()
                          : latest_vision_display_.clone();
    cv::rectangle(overlay, cv::Rect(blob.x, blob.y, blob.width, blob.height),
                  cv::Scalar(40, 100, 255), 4);
    vision_preview_->setImage(bgrToImage(overlay));
}

void MainWindow::zoomToSelectedObject() {
    if (!has_selected_vision_blob_ || !vision_preview_) {
        if (vision_result_) {
            vision_result_->setText("Select a detected object before zooming.");
        }
        return;
    }
    const auto& blob = selected_vision_blob_;
    vision_zoom_to_selection_ = true;
    vision_preview_->zoomTo(QRect(blob.x, blob.y, blob.width, blob.height));
}

int MainWindow::activeProductionRecipeIndex() const {
    if (recipe_rows_.empty()) {
        return -1;
    }
    if (scan_linkage_enabled_check_ && scan_linkage_enabled_check_->isChecked()) {
        const int scanned = production_scan_recipe_index_;
        return scanned >= 0 && static_cast<std::size_t>(scanned) < recipe_rows_.size() &&
                       inspectionActive(recipe_rows_[static_cast<std::size_t>(scanned)])
                   ? scanned : -1;
    }
    return latestActiveInspection(recipe_rows_);
}

void MainWindow::refreshProductionRuleSummary() {
    if (!production_recipe_summary_) {
        return;
    }
    if (latestActiveInspection(recipe_rows_) < 0) {
        production_recipe_summary_->setText("No active inspection recipe");
        return;
    }
    std::size_t inspection_count = 0;
    for (std::size_t i = 0; i < recipe_rows_.size(); ++i) {
        inspection_count += inspectionActive(recipe_rows_[i]) && isLatestRecipeVersion(recipe_rows_, i) ? 1 : 0;
    }
    const bool linkage = scan_linkage_enabled_check_ && scan_linkage_enabled_check_->isChecked();
    const int index = activeProductionRecipeIndex();
    if (index < 0) {
        production_recipe_summary_->setText(
            QString("Scan linkage ON — scan a part number or a serial-only trigger (%1 configured).")
                .arg(inspection_count));
        return;
    }
    const auto& recipe = recipe_rows_[static_cast<std::size_t>(index)];
    std::size_t enabled = 0;
    for (const auto& rule : recipe.presence_rules) {
        enabled += rule.enabled ? 1 : 0;
    }
    const QString readiness = enabled + recipe.rules.size() == 0
                                  ? QStringLiteral("NOT READY — no enabled inspections")
                                  : QStringLiteral("READY");
    QString text =
        QString("%1: %2 v%3 — %4 object inspection(s) enabled, %5 advanced measurement rule(s) — %6")
            .arg(linkage ? QString("Part %1 → inspection").arg(production_part_number_)
                         : QStringLiteral("Active recipe"),
                 QString::fromStdString(recipe.recipe_id), QString::fromStdString(recipe.version))
            .arg(enabled).arg(recipe.rules.size()).arg(readiness);
    if (!linkage && inspection_count > 1) {
        text += QString("\n⚠ Scan linkage is OFF: every scan runs the most recently saved recipe. "
                        "Enable it in Administration to select the inspection by scan pattern (%1 configured).")
                    .arg(inspection_count);
    }
    production_recipe_summary_->setText(text);
}

void MainWindow::updateProductionPreview() {
    if (!camera_preview_ || latest_camera_image_.isNull() || production_frame_frozen_) {
        return;
    }
    QImage preview = latest_camera_image_;
    const int recipe_index = activeProductionRecipeIndex();
    if (recipe_index >= 0 && static_cast<std::size_t>(recipe_index) < recipe_rows_.size()) {
        const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        const bool roi_visible = recipeParameter(recipe, "vision.roi.visible", 1) != 0;
        const bool roi_enabled = recipeParameter(recipe, "vision.roi.enabled", 0) != 0;
        if (roi_visible && roi_enabled) {
            drawRoiOverlay(preview,
                           vision::ROI{recipeParameter(recipe, "vision.roi.x", 0),
                                       recipeParameter(recipe, "vision.roi.y", 0),
                                       recipeParameter(recipe, "vision.roi.width", 1),
                                       recipeParameter(recipe, "vision.roi.height", 1), true},
                           QString::fromStdString(recipe.product_name));
        }
        for (const auto& presence_rule : recipe.presence_rules) {
            if (!presence_rule.enabled) {
                continue;
            }
            drawRoiOverlay(preview,
                           vision::ROI{presence_rule.x, presence_rule.y,
                                       presence_rule.width, presence_rule.height, true},
                           QString("%1 • %2")
                               .arg(QString::fromStdString(presence_rule.display_name),
                                    QString::fromStdString(presence_rule.object_name)));
        }
    }
    camera_preview_->setFrame(preview);
}

void MainWindow::updateDiagnostics() {
    if (!diagnostics_camera_) {
        return;
    }
    if (camera_capture_ && camera_capture_->isRunning()) {
        diagnostics_camera_->setText(
            QString("Camera: RUNNING  •  %1  •  %2  •  Requested %3×%4 at %5 FPS")
                .arg(camera_capture_->settings().use_libcamera ? "libcamera" : "V4L2")
                .arg(QString::fromStdString(camera_capture_->selectedCamera()))
                .arg(camera_capture_->settings().capture_resolution.width)
                .arg(camera_capture_->settings().capture_resolution.height)
                .arg(camera_capture_->settings().fps));
    } else {
        const QString selected = camera_device_selector_ && camera_device_selector_->currentIndex() >= 0
                                     ? camera_device_selector_->currentText()
                                     : QStringLiteral("none selected");
        diagnostics_camera_->setText(QString("Camera: NOT RUNNING  •  %1").arg(selected));
    }
    diagnostics_frame_->setText(
        latest_camera_image_.isNull()
            ? QStringLiteral("Latest frame: none received")
            : QString("Latest frame: %1 × %2 px  •  sequence %3  •  %4")
                  .arg(latest_camera_image_.width())
                  .arg(latest_camera_image_.height())
                  .arg(last_camera_sequence_)
                  .arg(last_camera_timestamp_ns_ > 0
                           ? QDateTime::fromMSecsSinceEpoch(last_camera_timestamp_ns_ / 1000000)
                                 .toString(Qt::ISODateWithMs)
                           : QStringLiteral("timestamp unavailable")));
    diagnostics_storage_->setText(
        database_ && database_->isOpen()
            ? QStringLiteral("Recipe/history database: OPEN")
            : QString("Recipe/history database: UNAVAILABLE  •  %1")
                  .arg(recipe_notice_ ? recipe_notice_->text() : QStringLiteral("not initialized")));
    diagnostics_vision_->setText(
        has_vision_result_ && vision_result_
            ? QString("Latest vision analysis: %1").arg(vision_result_->text())
            : QStringLiteral("Latest vision analysis: not run"));
    diagnostics_runtime_->setText(
        QString("Runtime: Qt %1  •  OpenCV %2  •  %3")
            .arg(qVersion(), QString::fromStdString(cv::getVersionString()),
                 QSysInfo::currentCpuArchitecture()));
}

void MainWindow::selectVisionObjectAt(const QPoint& image_position) {
    if (preview_click_mode_ == PreviewClickMode::SampleSuggestionTarget ||
        preview_click_mode_ == PreviewClickMode::SampleSuggestionBackground) {
        suggestVisionSettingsAt(image_position);
        return;
    }
    if (preview_click_mode_ == PreviewClickMode::SampleBackground) {
        sampleBackgroundAt(image_position);
        return;
    }
    if (preview_click_mode_ == PreviewClickMode::CalibrateFirstPoint) {
        calibration_first_point_ = image_position;
        preview_click_mode_ = PreviewClickMode::CalibrateSecondPoint;
        vision_result_->setText("Scale calibration: click the second end of the known reference length.");
        return;
    }
    if (preview_click_mode_ == PreviewClickMode::CalibrateSecondPoint) {
        const QImage source = !selected_vision_image_.isNull()
                                  ? selected_vision_image_ : latest_camera_image_;
        const double pixel_distance = std::hypot(
            image_position.x() - calibration_first_point_.x(),
            image_position.y() - calibration_first_point_.y());
        preview_click_mode_ = PreviewClickMode::SelectObject;
        if (source.isNull() || pixel_distance < 1.0) {
            QMessageBox::warning(this, "Invalid calibration",
                                 "Choose two distinct points in the current image.");
            return;
        }
        const int recipe_index = engineer_recipe_selector_->currentData().toInt();
        if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
            QMessageBox::warning(this, "Select a recipe",
                                 "Select a recipe version before calibrating the physical scale.");
            return;
        }
        auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        recipe.parameters["vision.scale.units_per_pixel"] =
            std::to_string(pending_calibration_length_ / pixel_distance);
        recipe.parameters["vision.scale.unit"] = pending_calibration_unit_.toStdString();
        recipe.parameters["vision.scale.reference_width"] = std::to_string(source.width());
        saveEngineerRecipe(std::move(recipe));
        return;
    }
    if (preview_click_mode_ == PreviewClickMode::CaptureLandmark) {
        const cv::Rect object_bounds(pending_landmark_object_.x, pending_landmark_object_.y,
                                     pending_landmark_object_.width, pending_landmark_object_.height);
        if (!object_bounds.contains(cv::Point(image_position.x(), image_position.y()))) {
            vision_result_->setText("Landmark capture: click inside the selected object's bounding box.");
            return;
        }
        const QImage source = !selected_vision_image_.isNull()
                                  ? selected_vision_image_ : latest_camera_image_;
        if (source.isNull()) {
            preview_click_mode_ = PreviewClickMode::SelectObject;
            QMessageBox::warning(this, "Image unavailable",
                                 "Load an image or wait for a camera frame before marking a landmark.");
            return;
        }
        const int recipe_index = engineer_recipe_selector_->currentData().toInt();
        if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
            preview_click_mode_ = PreviewClickMode::SelectObject;
            return;
        }
        auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        const auto profile = std::find_if(
            recipe.object_profiles.begin(), recipe.object_profiles.end(),
            [this](const vision::ObjectProfile& value) {
                return value.name == pending_landmark_profile_;
            });
        if (profile == recipe.object_profiles.end()) {
            preview_click_mode_ = PreviewClickMode::SelectObject;
            QMessageBox::warning(this, "Object type unavailable",
                                 "The selected named object no longer exists in this recipe.");
            return;
        }
        const QImage rgb = source.convertToFormat(QImage::Format_RGB888);
        const cv::Mat bgr = camera::OpenCvFrameConverter::toBgr(rgb);
        cv::Mat gray;
        cv::cvtColor(bgr, gray, cv::COLOR_BGR2GRAY);
        constexpr int patch_radius = 10;
        const int left = std::max(object_bounds.x, image_position.x() - patch_radius);
        const int top = std::max(object_bounds.y, image_position.y() - patch_radius);
        const int right = std::min(object_bounds.x + object_bounds.width,
                                   image_position.x() + patch_radius + 1);
        const int bottom = std::min(object_bounds.y + object_bounds.height,
                                    image_position.y() + patch_radius + 1);
        const cv::Rect patch_bounds(left, top, right - left, bottom - top);
        if (patch_bounds.width < 3 || patch_bounds.height < 3) {
            preview_click_mode_ = PreviewClickMode::SelectObject;
            QMessageBox::warning(this, "Landmark patch too small",
                                 "Mark a point farther from the detected object's edge.");
            return;
        }
        const cv::Mat patch = gray(patch_bounds).clone();
        vision::LandmarkTemplate landmark;
        landmark.name = pending_landmark_name_;
        landmark.relative_x = static_cast<double>(image_position.x() - object_bounds.x) /
                              object_bounds.width;
        landmark.relative_y = static_cast<double>(image_position.y() - object_bounds.y) /
                              object_bounds.height;
        landmark.reference_object_width = object_bounds.width;
        landmark.reference_object_height = object_bounds.height;
        landmark.patch_width = patch.cols;
        landmark.patch_height = patch.rows;
        landmark.grayscale_patch.assign(patch.datastart, patch.dataend);
        const auto existing = std::find_if(
            profile->landmarks.begin(), profile->landmarks.end(),
            [&landmark](const vision::LandmarkTemplate& current) {
                return current.name == landmark.name;
            });
        if (existing != profile->landmarks.end()) {
            *existing = std::move(landmark);
        } else {
            profile->landmarks.push_back(std::move(landmark));
        }
        preview_click_mode_ = PreviewClickMode::SelectObject;
        saveEngineerRecipe(std::move(recipe));
        return;
    }
    if (!has_vision_result_ || !objects_table_) {
        return;
    }
    int selected_row = -1;
    double smallest_area = std::numeric_limits<double>::max();
    bool selected_contour_hit = false;
    for (std::size_t i = 0; i < displayed_blobs_.size(); ++i) {
        const auto& blob = displayed_blobs_[i];
        if (!cv::Rect(blob.x, blob.y, blob.width, blob.height)
                 .contains(cv::Point(image_position.x(), image_position.y()))) {
            continue;
        }
        bool contour_hit = false;
        if (!latest_vision_result_.mask.empty() &&
            image_position.x() >= 0 && image_position.y() >= 0 &&
            latest_vision_result_.mask.cols > image_position.x() &&
            latest_vision_result_.mask.rows > image_position.y()) {
            const cv::Rect hit_area(image_position.x() - 3, image_position.y() - 3, 7, 7);
            const cv::Rect clipped_hit_area =
                hit_area & cv::Rect(0, 0, latest_vision_result_.mask.cols,
                                    latest_vision_result_.mask.rows);
            contour_hit = cv::countNonZero(latest_vision_result_.mask(clipped_hit_area)) > 0;
        }
        if ((contour_hit && !selected_contour_hit) ||
            (contour_hit == selected_contour_hit && blob.area < smallest_area)) {
            smallest_area = blob.area;
            selected_row = static_cast<int>(i);
            selected_contour_hit = contour_hit;
        }
    }
    if (selected_row < 0) {
        return;
    }
    objects_table_->selectRow(selected_row);
    selectVisionObject();
}

void MainWindow::sampleBackgroundAt(const QPoint& image_position) {
    const QImage source = !selected_vision_image_.isNull()
                              ? selected_vision_image_ : latest_camera_image_;
    preview_click_mode_ = PreviewClickMode::SelectObject;
    if (source.isNull() || image_position.x() < 0 || image_position.y() < 0 ||
        image_position.x() >= source.width() || image_position.y() >= source.height()) {
        vision_result_->setText("Background sampling failed: the selected image point is unavailable.");
        return;
    }

    const cv::Mat bgr = camera::OpenCvFrameConverter::toBgr(
        source.convertToFormat(QImage::Format_RGB888));
    constexpr int sample_radius = 12;
    const int left = std::max(0, image_position.x() - sample_radius);
    const int top = std::max(0, image_position.y() - sample_radius);
    const int right = std::min(bgr.cols, image_position.x() + sample_radius + 1);
    const int bottom = std::min(bgr.rows, image_position.y() + sample_radius + 1);
    cv::Mat lab;
    cv::cvtColor(bgr(cv::Rect(left, top, right - left, bottom - top)), lab,
                 cv::COLOR_BGR2Lab);
    cv::Scalar mean;
    cv::Scalar deviation;
    cv::meanStdDev(lab, mean, deviation);
    background_lab_l_ = mean[0];
    background_lab_a_ = mean[1];
    background_lab_b_ = mean[2];
    background_tolerance_spin_->setValue(std::clamp(
        static_cast<int>(std::ceil(8.0 + 2.5 * std::max({deviation[0], deviation[1], deviation[2]}))),
        12, 64));
    background_sampled_ = true;
    const int algorithm_index = vision_algorithm_selector_->findData(
        QStringLiteral("background_color_segmentation"));
    if (algorithm_index >= 0) {
        vision_algorithm_selector_->setCurrentIndex(algorithm_index);
    }
    vision_result_->setText(
        QString("Background sampled from a %1 × %1 px neighborhood. Foreground colors are now segmented automatically.")
            .arg(sample_radius * 2 + 1));
    runVisionTest();
}

void MainWindow::beginVisionSuggestion() {
    if (preview_click_mode_ == PreviewClickMode::SampleSuggestionTarget ||
        preview_click_mode_ == PreviewClickMode::SampleSuggestionBackground) {
        preview_click_mode_ = PreviewClickMode::SelectObject;
        suggest_vision_button_->setText("Suggest Settings…");
        vision_assist_status_->setProperty("active", false);
        vision_assist_status_->setText(
            "Suggestion cancelled. Click Suggest Settings to start again.");
        vision_assist_status_->style()->unpolish(vision_assist_status_);
        vision_assist_status_->style()->polish(vision_assist_status_);
        return;
    }
    if (selected_vision_image_.isNull()) {
        if (latest_camera_image_.isNull()) {
            vision_result_->setText(
                "No image is available. Load a test image or wait for a camera frame first.");
            vision_assist_status_->setText(
                "No image available. Load a test image or wait for a camera frame, then try Suggest Settings again.");
            return;
        }
        selected_vision_image_ = latest_camera_image_.copy();
        vision_preview_->setImage(selected_vision_image_);
    }
    if (vision_update_timer_) {
        vision_update_timer_->stop();
    }
    preview_click_mode_ = PreviewClickMode::SampleSuggestionTarget;
    suggest_vision_button_->setText("Cancel Suggestion");
    vision_assist_status_->setProperty("active", true);
    vision_assist_status_->setText(
        "Step 1 of 2 — click inside the object to detect. The preview is frozen during sampling.");
    vision_assist_status_->style()->unpolish(vision_assist_status_);
    vision_assist_status_->style()->polish(vision_assist_status_);
    vision_result_->setText(vision_assist_status_->text());
}

void MainWindow::suggestVisionSettingsAt(const QPoint& image_position) {
    const QImage source = !selected_vision_image_.isNull()
                              ? selected_vision_image_ : latest_camera_image_;
    if (source.isNull() || image_position.x() < 0 || image_position.y() < 0 ||
        image_position.x() >= source.width() || image_position.y() >= source.height()) {
        preview_click_mode_ = PreviewClickMode::SelectObject;
        vision_assist_status_->setText(
            "Suggestion stopped: the selected image point is unavailable. Try again.");
        suggest_vision_button_->setText("Suggest Settings…");
        vision_result_->setText(vision_assist_status_->text());
        return;
    }
    if (preview_click_mode_ == PreviewClickMode::SampleSuggestionTarget) {
        suggestion_target_position_ = image_position;
        preview_click_mode_ = PreviewClickMode::SampleSuggestionBackground;
        vision_assist_status_->setText(
            "Step 2 of 2 — target selected. Now click a clear background patch, away from the target.");
        vision_result_->setText(vision_assist_status_->text());
        return;
    }

    preview_click_mode_ = PreviewClickMode::SelectObject;
    const cv::Mat bgr = camera::OpenCvFrameConverter::toBgr(
        source.convertToFormat(QImage::Format_RGB888));
    constexpr int sample_radius = 5;
    const auto patchForPoint = [bgr](const QPoint& point) {
        const int left = std::max(0, point.x() - sample_radius);
        const int top = std::max(0, point.y() - sample_radius);
        const int right = std::min(bgr.cols, point.x() + sample_radius + 1);
        const int bottom = std::min(bgr.rows, point.y() + sample_radius + 1);
        return cv::Rect(left, top, right - left, bottom - top);
    };
    const cv::Rect target_patch = patchForPoint(suggestion_target_position_);
    const cv::Rect background_patch = patchForPoint(image_position);
    if (target_patch.empty() || background_patch.empty() ||
        (target_patch & background_patch).area() > 0) {
        vision_assist_status_->setText(
            "Those samples overlap. Click Suggest Settings to start again, then choose separate target and background areas.");
        suggest_vision_button_->setText("Suggest Settings…");
        vision_result_->setText(vision_assist_status_->text());
        return;
    }

    cv::Mat target_lab;
    cv::Mat background_lab;
    cv::cvtColor(bgr(target_patch), target_lab, cv::COLOR_BGR2Lab);
    cv::cvtColor(bgr(background_patch), background_lab, cv::COLOR_BGR2Lab);
    cv::Scalar background_mean;
    cv::Scalar background_deviation;
    cv::meanStdDev(background_lab, background_mean, background_deviation);

    cv::Mat target_hsv;
    cv::cvtColor(bgr(target_patch), target_hsv, cv::COLOR_BGR2HSV);
    cv::Scalar target_hsv_mean;
    cv::Scalar target_hsv_deviation;
    cv::meanStdDev(target_hsv, target_hsv_mean, target_hsv_deviation);
    double hue_sin = 0.0;
    double hue_cos = 0.0;
    int hue_pixels = 0;
    for (int y = 0; y < target_hsv.rows; ++y) {
        const cv::Vec3b* row = target_hsv.ptr<cv::Vec3b>(y);
        for (int x = 0; x < target_hsv.cols; ++x) {
            if (row[x][1] < 24) {
                continue;
            }
            const double angle = row[x][0] * CV_PI / 90.0;
            hue_sin += std::sin(angle);
            hue_cos += std::cos(angle);
            ++hue_pixels;
        }
    }
    const bool target_is_colorful = hue_pixels >= target_hsv.total() / 3 &&
                                    target_hsv_mean[1] >= 40.0;
    double hue_center = 0.0;
    double hue_deviation = 0.0;
    if (hue_pixels > 0) {
        hue_center = std::atan2(hue_sin, hue_cos) * 90.0 / CV_PI;
        if (hue_center < 0.0) {
            hue_center += 180.0;
        }
        for (int y = 0; y < target_hsv.rows; ++y) {
            const cv::Vec3b* row = target_hsv.ptr<cv::Vec3b>(y);
            for (int x = 0; x < target_hsv.cols; ++x) {
                if (row[x][1] < 24) {
                    continue;
                }
                const double difference = std::abs(row[x][0] - hue_center);
                const double wrapped_difference = std::min(difference, 180.0 - difference);
                hue_deviation += wrapped_difference * wrapped_difference;
            }
        }
        hue_deviation = std::sqrt(hue_deviation / hue_pixels);
    }

    const auto makeHsvCandidate = [this, target_hsv_mean, target_hsv_deviation,
                                   hue_center, hue_deviation] {
        vision::PipelineConfig config = currentPipelineConfig();
        config.algorithm = "hsv_color_segmentation";
        const int hue_radius = std::clamp(
            static_cast<int>(std::ceil(std::max(7.0, hue_deviation * 2.5))), 7, 45);
        const auto wrap_hue = [](int hue) { return (hue + 180) % 180; };
        config.hue_min = wrap_hue(static_cast<int>(std::floor(hue_center)) - hue_radius);
        config.hue_max = wrap_hue(static_cast<int>(std::ceil(hue_center)) + hue_radius);
        const int saturation_radius = std::clamp(
            static_cast<int>(std::ceil(std::max(30.0, target_hsv_deviation[1] * 2.5))), 30, 120);
        const int value_radius = std::clamp(
            static_cast<int>(std::ceil(std::max(30.0, target_hsv_deviation[2] * 2.5))), 30, 120);
        config.saturation_min = std::clamp(
            static_cast<int>(std::floor(target_hsv_mean[1])) - saturation_radius, 0, 255);
        config.saturation_max = std::clamp(
            static_cast<int>(std::ceil(target_hsv_mean[1])) + saturation_radius, 0, 255);
        config.value_min = std::clamp(
            static_cast<int>(std::floor(target_hsv_mean[2])) - value_radius, 0, 255);
        config.value_max = std::clamp(
            static_cast<int>(std::ceil(target_hsv_mean[2])) + value_radius, 0, 255);
        config.invert = false;
        config.morphology_kernel = 3;
        return config;
    };
    const auto makeBackgroundCandidate = [this, background_mean, background_deviation] {
        vision::PipelineConfig config = currentPipelineConfig();
        config.algorithm = "background_color_segmentation";
        config.background_sampled = true;
        config.background_lab_l = background_mean[0];
        config.background_lab_a = background_mean[1];
        config.background_lab_b = background_mean[2];
        config.background_tolerance = std::clamp(
            static_cast<int>(std::ceil(8.0 + 2.5 * std::max({
                background_deviation[0], background_deviation[1],
                background_deviation[2]}))),
            12, 64);
        config.invert = false;
        config.morphology_kernel = 3;
        return config;
    };

    cv::Mat gray;
    cv::cvtColor(bgr, gray, cv::COLOR_BGR2GRAY);
    const double target_gray = cv::mean(gray(target_patch))[0];
    const double background_gray = cv::mean(gray(background_patch))[0];
    std::vector<vision::PipelineConfig> candidates{makeBackgroundCandidate()};
    if (target_is_colorful) {
        candidates.push_back(makeHsvCandidate());
    }
    if (std::abs(target_gray - background_gray) >= 16.0) {
        vision::PipelineConfig grayscale_candidate = currentPipelineConfig();
        grayscale_candidate.algorithm = "binary_threshold";
        grayscale_candidate.threshold = std::clamp(
            static_cast<int>(std::lround((target_gray + background_gray) / 2.0)), 0, 255);
        grayscale_candidate.invert = target_gray < background_gray;
        grayscale_candidate.morphology_kernel = 3;
        candidates.push_back(std::move(grayscale_candidate));
    }

    struct ScoredCandidate {
        vision::PipelineConfig config;
        double score = -1.0;
        double target_coverage = 0.0;
        double background_coverage = 1.0;
        double target_component_area = 0.0;
    };
    const auto coverage = [](const cv::Mat& mask, const cv::Rect& patch) {
        const cv::Rect clipped = patch & cv::Rect(0, 0, mask.cols, mask.rows);
        return clipped.empty()
                   ? 0.0
                   : static_cast<double>(cv::countNonZero(mask(clipped))) / clipped.area();
    };
    ScoredCandidate best;
    const vision::VisionPipeline pipeline;
    for (auto candidate : candidates) {
        candidate.min_contour_area = 0.0;
        candidate.max_objects = 0;
        candidate.object_profiles.clear();
        candidate.named_regions.clear();
        const auto result = pipeline.process(bgr, candidate);
        if (result.diagnostic != "ok") {
            continue;
        }
        const double target_coverage = coverage(result.mask, target_patch);
        const double background_coverage = coverage(result.mask, background_patch);
        const double score = 0.65 * target_coverage + 0.35 * (1.0 - background_coverage);
        if (score <= best.score) {
            continue;
        }
        double component_area = 0.0;
        cv::Mat labels;
        cv::Mat stats;
        cv::Mat centroids;
        cv::connectedComponentsWithStats(result.mask, labels, stats, centroids, 8, CV_32S);
        const int target_label = labels.at<int>(suggestion_target_position_.y(),
                                                suggestion_target_position_.x());
        if (target_label > 0) {
            component_area = stats.at<int>(target_label, cv::CC_STAT_AREA);
        }
        best = {std::move(candidate), score, target_coverage,
                background_coverage, component_area};
    }
    if (best.score < 0.0) {
        vision_assist_status_->setText(
            "No useful suggestion for those samples. Try a target/background pair with clearer color or brightness contrast.");
        suggest_vision_button_->setText("Suggest Settings…");
        vision_result_->setText(vision_assist_status_->text());
        return;
    }

    best.config.min_contour_area = best.target_component_area > 0.0
                                      ? std::clamp(best.target_component_area * 0.08,
                                                   10.0, 250.0)
                                      : 10.0;
    background_sampled_ = true;
    background_lab_l_ = background_mean[0];
    background_lab_a_ = background_mean[1];
    background_lab_b_ = background_mean[2];
    background_tolerance_spin_->setValue(
        makeBackgroundCandidate().background_tolerance);
    applyPipelineConfig(best.config);
    vision_display_mode_->setCurrentIndex(vision_display_mode_->findData("overlay"));
    if (vision_update_timer_) {
        vision_update_timer_->stop();
    }
    runVisionTest();
    const QString quality = best.score >= 0.82 ? QStringLiteral("strong")
                            : best.score >= 0.65 ? QStringLiteral("usable")
                                                 : QStringLiteral("weak");
    const QString suggestion =
        QString("Suggested %1 segmentation (%2 separation; target %3%, background %4%). "
                "Review or tweak the controls, then save them to the recipe if they look right.")
            .arg(vision_algorithm_selector_->currentText(), quality)
            .arg(best.target_coverage * 100.0, 0, 'f', 0)
            .arg(best.background_coverage * 100.0, 0, 'f', 0);
    vision_assist_status_->setProperty("active", false);
    vision_assist_status_->setText(suggestion);
    vision_assist_status_->style()->unpolish(vision_assist_status_);
    vision_assist_status_->style()->polish(vision_assist_status_);
    suggest_vision_button_->setText("Suggest Settings…");
    vision_result_->setText(suggestion);
}

void MainWindow::startScaleCalibration() {
    const QImage source = !selected_vision_image_.isNull()
                              ? selected_vision_image_ : latest_camera_image_;
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (source.isNull() || recipe_index < 0 ||
        static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Prepare scale calibration",
                                 "Select a recipe and load an image or wait for a live camera frame.");
        return;
    }
    bool length_ok = false;
    const double known_length = QInputDialog::getDouble(
        this, "Calibrate Physical Scale", "Known distance between the two points:",
        10.0, 0.001, 1000000.0, 3, &length_ok);
    if (!length_ok) {
        return;
    }
    bool unit_ok = false;
    const QString unit = QInputDialog::getText(
        this, "Measurement Unit", "Unit (for example mm, cm, or in):",
        QLineEdit::Normal, "mm", &unit_ok).trimmed();
    if (!unit_ok || unit.isEmpty() || unit.contains('|') ||
        unit.compare("px", Qt::CaseInsensitive) == 0) {
        if (unit_ok) {
            QMessageBox::warning(this, "Invalid measurement unit",
                                 "Enter a non-empty physical unit other than 'px' and without the '|' character.");
        }
        return;
    }
    pending_calibration_length_ = known_length;
    pending_calibration_unit_ = unit;
    preview_click_mode_ = PreviewClickMode::CalibrateFirstPoint;
    vision_result_->setText("Scale calibration: click the first end of the known reference length.");
}

void MainWindow::startLandmarkCapture() {
    const int object_row = objects_table_ ? objects_table_->currentRow() : -1;
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (!has_vision_result_ || object_row < 0 ||
        static_cast<std::size_t>(object_row) >= displayed_blobs_.size() ||
        recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select an object",
                                 "Analyze an image, select a detected object, and select a recipe first.");
        return;
    }
    const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    if (recipe.object_profiles.empty()) {
        QMessageBox::information(this, "Create a named object type",
                                 "Save the selected detection as a named object type before marking landmarks.");
        return;
    }
    QStringList profile_names;
    for (const auto& profile : recipe.object_profiles) {
        profile_names.push_back(QString::fromStdString(profile.name));
    }
    bool profile_ok = false;
    const QString profile_name = QInputDialog::getItem(
        this, "Choose Named Object", "Save this point on object type:",
        profile_names, 0, false, &profile_ok);
    if (!profile_ok) {
        return;
    }
    const auto& object = latest_vision_result_.blobs[static_cast<std::size_t>(object_row)];
    const bool profile_matches = std::any_of(
        latest_vision_result_.named_detections.begin(),
        latest_vision_result_.named_detections.end(),
        [&profile_name, &object](const vision::NamedDetection& detection) {
            return detection.profile_name == profile_name.toStdString() &&
                   detection.blob.x == object.x && detection.blob.y == object.y &&
                   detection.blob.width == object.width && detection.blob.height == object.height;
        });
    if (!profile_matches) {
        QMessageBox::information(this, "Object type does not match",
                                 "The selected contour is not currently detected by this named object type.");
        return;
    }
    bool name_ok = false;
    const QString landmark_name = QInputDialog::getText(
        this, "Name Landmark", "Point name (for example center, hole, or tip):",
        QLineEdit::Normal, {}, &name_ok).trimmed();
    if (!name_ok) {
        return;
    }
    if (landmark_name.isEmpty() || landmark_name.contains('|')) {
        QMessageBox::warning(this, "Invalid landmark name",
                             "Enter a non-empty name without the '|' character.");
        return;
    }
    pending_landmark_profile_ = profile_name.toStdString();
    pending_landmark_name_ = landmark_name.toStdString();
    pending_landmark_object_ = object;
    preview_click_mode_ = PreviewClickMode::CaptureLandmark;
    vision_result_->setText(
        QString("Landmark capture: click point “%1” inside the selected object.")
            .arg(landmark_name));
}

void MainWindow::useSelectedObjectAsRoi() {
    const int row = objects_table_ ? objects_table_->currentRow() : -1;
    if (!has_vision_result_ || row < 0 ||
        static_cast<std::size_t>(row) >= displayed_blobs_.size()) {
        QMessageBox::information(this, "Select an object", "Analyze an image and select a detected object first.");
        return;
    }
    const auto& object = displayed_blobs_[static_cast<std::size_t>(row)];
    roi_enabled_->setChecked(true);
    roi_x_->setValue(object.x);
    roi_y_->setValue(object.y);
    roi_width_->setValue(object.width);
    roi_height_->setValue(object.height);
    saveVisionSettings();
    runVisionTest();
}

void MainWindow::saveSelectedObjectProfile() {
    const int row = objects_table_ ? objects_table_->currentRow() : -1;
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (!has_vision_result_ || row < 0 ||
        static_cast<std::size_t>(row) >= displayed_blobs_.size()) {
        QMessageBox::information(this, "Select a detection",
                                 "Analyze an image and select a contour before creating a named object type.");
        return;
    }
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe",
                                 "Select a recipe version before saving a named object type.");
        return;
    }

    vision::ObjectProfile profile;
    profile.min_contour_area = contour_area_->value();
    profile.hue_min = hue_min_->value();
    profile.hue_max = hue_max_->value();
    profile.saturation_min = saturation_min_->value();
    profile.saturation_max = saturation_max_->value();
    profile.value_min = value_min_->value();
    profile.value_max = value_max_->value();
    showObjectProfileEditor(std::move(profile), false,
                            displayed_blobs_[static_cast<std::size_t>(row)], true);
}

void MainWindow::editSelectedObjectProfile() {
    const int row = object_profiles_table_ ? object_profiles_table_->currentRow() : -1;
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (row < 0 || recipe_index < 0 ||
        static_cast<std::size_t>(recipe_index) >= recipe_rows_.size() ||
        static_cast<std::size_t>(row) >=
            recipe_rows_[static_cast<std::size_t>(recipe_index)].object_profiles.size()) {
        QMessageBox::information(this, "Select an object type",
                                 "Select a named object type from the table before editing it.");
        return;
    }
    showObjectProfileEditor(
        recipe_rows_[static_cast<std::size_t>(recipe_index)]
            .object_profiles[static_cast<std::size_t>(row)],
        true, {}, false);
}

void MainWindow::showObjectProfileEditor(vision::ObjectProfile profile, bool editing,
                                         vision::Blob selected_blob, bool has_selected_blob) {
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe",
                                 "Select a recipe version before saving an object type.");
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(editing ? "Edit Named Object Type" : "Save Named Object Type");
    dialog.setObjectName("saveNamedObjectDialog");
    auto* form = new QFormLayout(&dialog);
    auto* name = new QLineEdit(QString::fromStdString(profile.name), &dialog);
    name->setObjectName("namedObjectName");
    name->setReadOnly(editing);
    auto* source = new QComboBox(&dialog);
    source->setObjectName("namedObjectSource");
    source->addItem("HSV color range + shape", false);
    source->addItem("Current OpenCV mask + shape", true);
    source->setCurrentIndex(profile.use_pipeline_mask ? 1 : 0);
    auto* shape = new QComboBox(&dialog);
    shape->setObjectName("namedObjectShape");
    shape->addItem("Any contour shape", "any");
    shape->addItem("Triangle (3 corners)", "triangle");
    shape->addItem("Quadrilateral (4 corners)", "quadrilateral");
    shape->addItem("Circle-like (5+ corners)", "circle");
    shape->addItem("Use the geometry limits below", "custom");
    QString shape_kind = "custom";
    if (profile.min_corner_count == 0 && profile.max_corner_count >= 100 &&
        profile.min_aspect_ratio == 0.0 && profile.max_aspect_ratio >= 100.0 &&
        profile.min_circularity == 0.0 && profile.max_circularity == 1.0) {
        shape_kind = "any";
    } else if (profile.min_corner_count == 3 && profile.max_corner_count == 3) {
        shape_kind = "triangle";
    } else if (profile.min_corner_count == 4 && profile.max_corner_count == 4) {
        shape_kind = "quadrilateral";
    } else if (profile.min_corner_count >= 5 && profile.min_circularity >= 0.65) {
        shape_kind = "circle";
    }
    shape->setCurrentIndex(shape->findData(shape_kind));

    const auto make_double = [&dialog](const char* object_name, double minimum,
                                       double maximum, double value, int decimals) {
        auto* spin = new QDoubleSpinBox(&dialog);
        spin->setObjectName(object_name);
        spin->setRange(minimum, maximum);
        spin->setDecimals(decimals);
        spin->setValue(value);
        return spin;
    };
    auto* min_area = make_double("objectMinArea", 0.0, 100000000.0,
                                 profile.min_contour_area, 1);
    auto* max_area = make_double("objectMaxArea", 0.0, 100000000.0,
                                 profile.max_contour_area, 1);
    auto* min_confidence = new QSpinBox(&dialog);
    min_confidence->setObjectName("objectMinConfidence");
    min_confidence->setRange(0, 100);
    min_confidence->setSuffix("%");
    min_confidence->setValue(static_cast<int>(std::lround(profile.min_confidence)));
    min_confidence->setEnabled(!profile.use_pipeline_mask);
    auto* min_aspect = make_double("objectMinAspect", 0.0, 100.0, profile.min_aspect_ratio, 3);
    auto* max_aspect = make_double("objectMaxAspect", 0.0, 100.0, profile.max_aspect_ratio, 3);
    auto* min_circularity = make_double("objectMinCircularity", 0.0, 1.0, profile.min_circularity, 3);
    auto* max_circularity = make_double("objectMaxCircularity", 0.0, 1.0, profile.max_circularity, 3);
    auto* min_corners = new QSpinBox(&dialog);
    min_corners->setObjectName("objectMinCorners");
    min_corners->setRange(0, 100);
    min_corners->setValue(profile.min_corner_count);
    auto* max_corners = new QSpinBox(&dialog);
    max_corners->setObjectName("objectMaxCorners");
    max_corners->setRange(0, 100);
    max_corners->setValue(std::min(100, profile.max_corner_count));

    const auto make_color_spin = [&dialog](const char* object_name, int value, int maximum) {
        auto* spin = new QSpinBox(&dialog);
        spin->setObjectName(object_name);
        spin->setRange(0, maximum);
        spin->setValue(value);
        return spin;
    };
    auto* hue_min = make_color_spin("objectHueMin", profile.hue_min, 179);
    auto* hue_max = make_color_spin("objectHueMax", profile.hue_max, 179);
    auto* saturation_min = make_color_spin("objectSaturationMin", profile.saturation_min, 255);
    auto* saturation_max = make_color_spin("objectSaturationMax", profile.saturation_max, 255);
    auto* value_min = make_color_spin("objectValueMin", profile.value_min, 255);
    auto* value_max = make_color_spin("objectValueMax", profile.value_max, 255);
    if (!editing) {
        hue_min->setValue(hue_min_->value());
        hue_max->setValue(hue_max_->value());
        saturation_min->setValue(saturation_min_->value());
        saturation_max->setValue(saturation_max_->value());
        value_min->setValue(value_min_->value());
        value_max->setValue(value_max_->value());
    }
    auto* color_limits = new QWidget(&dialog);
    auto* color_grid = new QGridLayout(color_limits);
    color_grid->setContentsMargins(0, 0, 0, 0);
    color_grid->addWidget(new QLabel("Hue", color_limits), 0, 0);
    color_grid->addWidget(hue_min, 0, 1);
    color_grid->addWidget(new QLabel("to", color_limits), 0, 2);
    color_grid->addWidget(hue_max, 0, 3);
    color_grid->addWidget(new QLabel("Saturation", color_limits), 1, 0);
    color_grid->addWidget(saturation_min, 1, 1);
    color_grid->addWidget(new QLabel("to", color_limits), 1, 2);
    color_grid->addWidget(saturation_max, 1, 3);
    color_grid->addWidget(new QLabel("Value", color_limits), 2, 0);
    color_grid->addWidget(value_min, 2, 1);
    color_grid->addWidget(new QLabel("to", color_limits), 2, 2);
    color_grid->addWidget(value_max, 2, 3);
    color_limits->setEnabled(!profile.use_pipeline_mask);
    connect(source, qOverload<int>(&QComboBox::currentIndexChanged), &dialog,
            [source, min_confidence, color_limits] {
                const bool uses_hsv = !source->currentData().toBool();
                min_confidence->setEnabled(uses_hsv);
                color_limits->setEnabled(uses_hsv);
            });
    auto* shape_limits = new QWidget(&dialog);
    auto* shape_grid = new QGridLayout(shape_limits);
    shape_grid->setContentsMargins(0, 0, 0, 0);
    shape_grid->addWidget(new QLabel("Corners", shape_limits), 0, 0);
    shape_grid->addWidget(min_corners, 0, 1);
    shape_grid->addWidget(new QLabel("to", shape_limits), 0, 2);
    shape_grid->addWidget(max_corners, 0, 3);
    shape_grid->addWidget(new QLabel("Aspect ratio", shape_limits), 1, 0);
    shape_grid->addWidget(min_aspect, 1, 1);
    shape_grid->addWidget(new QLabel("to", shape_limits), 1, 2);
    shape_grid->addWidget(max_aspect, 1, 3);
    shape_grid->addWidget(new QLabel("Circularity", shape_limits), 2, 0);
    shape_grid->addWidget(min_circularity, 2, 1);
    shape_grid->addWidget(new QLabel("to", shape_limits), 2, 2);
    shape_grid->addWidget(max_circularity, 2, 3);
    form->addRow("Name", name);
    form->addRow("Detection source", source);
    form->addRow("Shape preset", shape);
    form->addRow("Contour area (px²)", min_area);
    form->addRow("Maximum area (px²)", max_area);
    form->addRow("Minimum color-match score", min_confidence);
    form->addRow("HSV limits (H: 0–179, S/V: 0–255)", color_limits);
    form->addRow("Shape geometry limits", shape_limits);
    auto* explanation = new QLabel(
        QString("%1 %2")
            .arg(profile.use_pipeline_mask
                     ? QString("For color-independent shape matching, use this mask source with Canny or a suitable grayscale threshold.")
                     : QString("HSV mode requires the configured color range in addition to the geometry limits."))
            .arg(has_selected_blob
            ? QString("Selected contour: %1 corners, %2 px², aspect ratio %3, circularity %4. "
                      "Color score is a heuristic match to the center of the HSV ranges, not an ML probability.")
                  .arg(selected_blob.corner_count)
                  .arg(selected_blob.area, 0, 'f', 1)
                  .arg(selected_blob.aspect_ratio, 0, 'f', 2)
                  .arg(selected_blob.circularity, 0, 'f', 2)
            : QString("Only contours meeting every enabled limit are counted by this named object. "
                      "The color score is a heuristic, not an ML probability.")),
        &dialog);
    explanation->setWordWrap(true);
    form->addRow(explanation);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QString object_name = name->text().trimmed();
    if (object_name.isEmpty() || object_name.contains('|')) {
        QMessageBox::warning(this, "Invalid object name",
                             "Enter a non-empty name without the '|' character.");
        return;
    }
    if (min_area->value() > max_area->value() ||
        min_corners->value() > max_corners->value() ||
        min_aspect->value() > max_aspect->value() ||
        min_circularity->value() > max_circularity->value() ||
        saturation_min->value() > saturation_max->value() ||
        value_min->value() > value_max->value()) {
        QMessageBox::warning(this, "Invalid object limits",
                             "Each minimum must be less than or equal to its maximum.");
        return;
    }

    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    const auto existing = std::find_if(
        recipe.object_profiles.begin(), recipe.object_profiles.end(),
        [&object_name](const vision::ObjectProfile& current) {
            return QString::fromStdString(current.name).compare(object_name, Qt::CaseInsensitive) == 0;
        });
    if (!editing && existing != recipe.object_profiles.end() &&
        QMessageBox::question(this, "Update Object Type",
                              QString("Object type '%1' already exists. Replace its definition?")
                                  .arg(object_name)) != QMessageBox::Yes) {
        return;
    }
    profile.name = editing ? profile.name : object_name.toStdString();
    profile.use_pipeline_mask = source->currentData().toBool();
    profile.min_contour_area = min_area->value();
    profile.max_contour_area = max_area->value();
    profile.min_confidence = min_confidence->value();
    profile.hue_min = hue_min->value();
    profile.hue_max = hue_max->value();
    profile.saturation_min = saturation_min->value();
    profile.saturation_max = saturation_max->value();
    profile.value_min = value_min->value();
    profile.value_max = value_max->value();
    profile.min_corner_count = min_corners->value();
    profile.max_corner_count = max_corners->value();
    profile.min_aspect_ratio = min_aspect->value();
    profile.max_aspect_ratio = max_aspect->value();
    profile.min_circularity = min_circularity->value();
    profile.max_circularity = max_circularity->value();
    const QString selected_shape = shape->currentData().toString();
    if (selected_shape == "any") {
        profile.min_corner_count = 0;
        profile.max_corner_count = 100;
        profile.min_aspect_ratio = 0.0;
        profile.max_aspect_ratio = 100.0;
        profile.min_circularity = 0.0;
        profile.max_circularity = 1.0;
    } else if (selected_shape == "triangle") {
        profile.min_corner_count = 3;
        profile.max_corner_count = 3;
    } else if (selected_shape == "quadrilateral") {
        profile.min_corner_count = 4;
        profile.max_corner_count = 4;
    } else if (selected_shape == "circle") {
        profile.min_corner_count = 5;
        profile.min_circularity = std::max(profile.min_circularity, 0.65);
    }
    if (editing) {
        const auto target = std::find_if(
            recipe.object_profiles.begin(), recipe.object_profiles.end(),
            [&profile](const vision::ObjectProfile& current) { return current.name == profile.name; });
        if (target == recipe.object_profiles.end()) {
            QMessageBox::critical(this, "Object type not found",
                                  "The selected object type is no longer in the recipe.");
            return;
        }
        *target = std::move(profile);
    } else if (existing == recipe.object_profiles.end()) {
        recipe.object_profiles.push_back(std::move(profile));
    } else {
        profile.landmarks = existing->landmarks;
        *existing = std::move(profile);
    }
    saveEngineerRecipe(std::move(recipe));
}

void MainWindow::saveCurrentNamedRegion() {
    if (!roi_enabled_->isChecked()) {
        QMessageBox::information(this, "Define a region",
                                 "Enable the ROI and set its X, Y, width, and height before saving a named region.");
        return;
    }
    const QImage reference_image = !selected_vision_image_.isNull()
                                      ? selected_vision_image_ : latest_camera_image_;
    if (reference_image.isNull()) {
        QMessageBox::information(this, "Load an image first",
                                 "Load a test image or wait for a camera frame before defining a named region.");
        return;
    }
    if (roi_x_->value() >= reference_image.width() ||
        roi_y_->value() >= reference_image.height() ||
        roi_width_->value() > reference_image.width() - roi_x_->value() ||
        roi_height_->value() > reference_image.height() - roi_y_->value()) {
        QMessageBox::warning(this, "Region is outside the image",
                             "The named region must fit inside the current image dimensions.");
        return;
    }
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Select a recipe version before saving a named region.");
        return;
    }
    QInputDialog dialog(this);
    dialog.setObjectName("saveNamedRegionDialog");
    dialog.setWindowTitle("Save Named Region");
    dialog.setLabelText("Region name:");
    dialog.setTextValue(QString());
    dialog.setInputMode(QInputDialog::TextInput);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QString name = dialog.textValue().trimmed();
    if (name.isEmpty() || name.contains('|')) {
        QMessageBox::warning(this, "Invalid region name", "Enter a non-empty name without the '|' character.");
        return;
    }
    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    auto existing = std::find_if(recipe.named_regions.begin(), recipe.named_regions.end(),
                                 [&name](const vision::NamedRegion& region) {
                                     return QString::fromStdString(region.name).compare(name, Qt::CaseInsensitive) == 0;
                                 });
    if (existing != recipe.named_regions.end() &&
        QMessageBox::question(this, "Update Named Region",
                              QString("Region '%1' already exists. Replace its bounds?")
                                  .arg(name)) != QMessageBox::Yes) {
        return;
    }
    vision::NamedRegion region;
    region.name = existing == recipe.named_regions.end() ? name.toStdString() : existing->name;
    region.bounds = {roi_x_->value(), roi_y_->value(), roi_width_->value(), roi_height_->value(), true};
    region.reference_width = reference_image.width();
    region.reference_height = reference_image.height();
    if (existing == recipe.named_regions.end()) {
        recipe.named_regions.push_back(std::move(region));
    } else {
        *existing = std::move(region);
    }
    saveEngineerRecipe(std::move(recipe));
}

void MainWindow::addMeasurementRule(const QString& metric, const QString& comparator, double value) {
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Select a recipe version before adding a measurement rule.");
        return;
    }
    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    inspection::InspectionRule rule;
    std::size_t number = 1;
    for (;;) {
        const std::string candidate = "rule-" + std::to_string(number++);
        const bool exists = std::any_of(recipe.rules.begin(), recipe.rules.end(),
                                        [&candidate](const inspection::InspectionRule& current) {
                                            return current.id == candidate;
                                        });
        if (!exists) {
            rule.id = candidate;
            break;
        }
    }
    rule.metric = metric.toStdString();
    rule.comparator = comparator.toStdString();
    rule.value = value;
    rule.required = true;
    recipe.rules.push_back(std::move(rule));
    recipe.rule_operator = inspection::LogicalOperator::And;
    saveEngineerRecipe(std::move(recipe));
}

void MainWindow::saveEngineerRecipe(inspection::RecipeVersion recipe, bool capture_pipeline) {
    if (!recipe_repository_ || !database_) {
        QMessageBox::critical(this, "Recipe storage unavailable", recipe_notice_->text());
        return;
    }
    if (capture_pipeline) {
        storePipelineConfig(recipe);
        const auto current = std::find_if(recipe_rows_.rbegin(), recipe_rows_.rend(),
            [&recipe](const auto& row) { return row.recipe_id == recipe.recipe_id; });
        if (current != recipe_rows_.rend()) {
            const auto managed_in_administration = [](const std::string& key) {
                return key == "inspection.active" || key.rfind("scan.", 0) == 0;
            };
            for (auto it = recipe.parameters.begin(); it != recipe.parameters.end();) {
                if (managed_in_administration(it->first)) {
                    it = recipe.parameters.erase(it);
                } else {
                    ++it;
                }
            }
            for (const auto& [key, value] : current->parameters) {
                if (managed_in_administration(key)) {
                    recipe.parameters[key] = value;
                }
            }
        }
    }
    recipe.version = recipe_manager_.nextVersion(recipe.recipe_id);
    const std::string definition = recipe.exportJson();
    try {
        inspection::RecipeVersion::importJson(definition);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, "Recipe is incomplete", QString::fromUtf8(error.what()));
        return;
    }
    if (!recipe_repository_->createRecipe(recipe.recipe_id, recipe.product_id,
                                          recipe.recipe_id, recipe.version, definition)) {
        QMessageBox::critical(this, "Recipe save failed", QString::fromStdString(database_->lastError()));
        return;
    }
    try {
        const auto saved = recipe_manager_.importRecipeJson(definition);
        if (!saved.has_value()) {
            QMessageBox::critical(this, "Recipe save failed", "The new recipe version already exists in memory.");
            return;
        }
        recipe_rows_.push_back(*saved);
        refreshRecipes(static_cast<int>(recipe_rows_.size() - 1));
    } catch (const std::exception& error) {
        QMessageBox::critical(this, "Recipe save failed", QString::fromUtf8(error.what()));
    }
}

void MainWindow::addPresenceRule() {
    const int recipe_index = engineer_recipe_selector_
                                 ? engineer_recipe_selector_->currentData().toInt()
                                 : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe",
                                 "Select a recipe version before adding a presence rule.");
        return;
    }
    const QString root =
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
            .filePath("object-references");
    industrialvision::teaching::ReferenceStore store(root);
    const auto listing = store.list();
    if (listing.objects.empty()) {
        QMessageBox::information(this, "No taught objects",
                                 "Teach and save at least one object before adding a presence rule.");
        return;
    }

    editPresenceRule();
}

void MainWindow::editPresenceRule() {
    const int recipe_index = engineer_recipe_selector_
                                 ? engineer_recipe_selector_->currentData().toInt()
                                 : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe",
                                 "Select a recipe version before editing presence rules.");
        return;
    }
    const QString root =
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
            .filePath("object-references");
    industrialvision::teaching::ReferenceStore store(root);
    const auto listing = store.list();
    if (listing.objects.empty()) {
        QMessageBox::information(this, "No taught objects",
                                 "Teach and save at least one object before adding a presence rule.");
        return;
    }

    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    const int selected_row = presence_rules_table_ ? presence_rules_table_->currentRow() : -1;
    const bool editing = selected_row >= 0 &&
                         static_cast<std::size_t>(selected_row) < recipe.presence_rules.size();
    inspection::PresenceRule current;
    if (editing) {
        current = recipe.presence_rules[static_cast<std::size_t>(selected_row)];
    } else {
        current.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    }

    QDialog dialog(this);
    dialog.setWindowTitle(editing ? "Edit Presence Rule" : "Add Presence Rule");
    dialog.setObjectName("presenceRuleDialog");
    auto* form = new QFormLayout(&dialog);
    auto* name = new QLineEdit(&dialog);
    name->setObjectName("presenceRuleName");
    name->setText(QString::fromStdString(editing ? current.display_name : ""));
    auto* object = new QComboBox(&dialog);
    object->setObjectName("presenceRuleObject");
    int selected_object = -1;
    for (std::size_t i = 0; i < listing.objects.size(); ++i) {
        const auto& summary = listing.objects[i];
        object->addItem(QStringLiteral("%1 — %2 references")
                            .arg(summary.name)
                            .arg(summary.reference_count),
                        summary.id);
        if (summary.id == QString::fromStdString(current.object_id) ||
            (summary.name == QString::fromStdString(current.object_name))) {
            selected_object = static_cast<int>(i);
        }
    }
    if (selected_object >= 0) {
        object->setCurrentIndex(selected_object);
    }
    auto* x = new QSpinBox(&dialog);
    x->setObjectName("presenceRuleX");
    x->setRange(-100000, 100000);
    x->setValue(current.x);
    auto* y = new QSpinBox(&dialog);
    y->setObjectName("presenceRuleY");
    y->setRange(-100000, 100000);
    y->setValue(current.y);
    auto* width = new QSpinBox(&dialog);
    width->setObjectName("presenceRuleWidth");
    width->setRange(1, 100000);
    width->setValue(editing ? current.width : 100);
    auto* height = new QSpinBox(&dialog);
    height->setObjectName("presenceRuleHeight");
    height->setRange(1, 100000);
    height->setValue(editing ? current.height : 80);
    auto* threshold = new QDoubleSpinBox(&dialog);
    threshold->setObjectName("presenceRuleThreshold");
    threshold->setRange(0.10, 0.99);
    threshold->setDecimals(2);
    threshold->setSingleStep(0.01);
    threshold->setValue(editing ? current.threshold : 0.80);
    auto* tolerance_x = new QSpinBox(&dialog);
    tolerance_x->setObjectName("presenceRuleToleranceX");
    tolerance_x->setRange(0, 10000);
    tolerance_x->setValue(editing ? current.tolerance_x : 20);
    auto* tolerance_y = new QSpinBox(&dialog);
    tolerance_y->setObjectName("presenceRuleToleranceY");
    tolerance_y->setRange(0, 10000);
    tolerance_y->setValue(editing ? current.tolerance_y : 20);
    auto* search_margin_x = new QSpinBox(&dialog);
    search_margin_x->setObjectName("presenceRuleSearchMarginX");
    search_margin_x->setRange(0, 10000);
    search_margin_x->setValue(editing
                                    ? (current.search_margin_x >= 0 ? current.search_margin_x : current.tolerance_x)
                                    : 40);
    auto* search_margin_y = new QSpinBox(&dialog);
    search_margin_y->setObjectName("presenceRuleSearchMarginY");
    search_margin_y->setRange(0, 10000);
    search_margin_y->setValue(editing
                                    ? (current.search_margin_y >= 0 ? current.search_margin_y : current.tolerance_y)
                                    : 40);
    auto* enabled = new QCheckBox("Enabled", &dialog);
    enabled->setObjectName("presenceRuleEnabled");
    enabled->setChecked(editing ? current.enabled : true);
    form->addRow("Display name", name);
    form->addRow("Taught object", object);
    form->addRow("Expected X", x);
    form->addRow("Expected Y", y);
    form->addRow("Width", width);
    form->addRow("Height", height);
    form->addRow("Similarity threshold", threshold);
    form->addRow("Tolerance X", tolerance_x);
    form->addRow("Tolerance Y", tolerance_y);
    form->addRow("Search Margin X", search_margin_x);
    form->addRow("Search Margin Y", search_margin_y);
    form->addRow(enabled);
    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (name->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, "Presence rule not saved",
                             "A display name is required.");
        return;
    }
    const QString object_id = object->currentData().toString();
    const QString object_name = object->currentText().section(" — ", 0, 0);
    if (object_id.isEmpty()) {
        QMessageBox::warning(this, "Presence rule not saved",
                             "Select an existing taught object.");
        return;
    }
    industrialvision::teaching::ObjectLoad loaded = store.load(object_id);
    if (!loaded.ok) {
        QMessageBox::warning(this, "Presence rule not saved",
                             QString("Cannot load taught object: %1").arg(loaded.error));
        return;
    }
    current.id = editing ? current.id
                         : QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    current.display_name = name->text().trimmed().toStdString();
    current.object_id = object_id.toStdString();
    current.object_name = object_name.toStdString();
    current.x = x->value();
    current.y = y->value();
    current.width = width->value();
    current.height = height->value();
    current.threshold = threshold->value();
    current.tolerance_x = tolerance_x->value();
    current.tolerance_y = tolerance_y->value();
    current.search_margin_x = search_margin_x->value();
    current.search_margin_y = search_margin_y->value();
    current.enabled = enabled->isChecked();
    if (editing) {
        recipe.presence_rules[static_cast<std::size_t>(selected_row)] = current;
    } else {
        for (const auto& existing : recipe.presence_rules) {
            if (existing.id == current.id) {
                QMessageBox::warning(this, "Presence rule not saved",
                                     "Presence rule ID already exists.");
                return;
            }
        }
        recipe.presence_rules.push_back(std::move(current));
    }
    saveEngineerRecipe(std::move(recipe));
    refreshPresenceRules();
}

void MainWindow::removePresenceRule() {
    const int recipe_index = engineer_recipe_selector_
                                 ? engineer_recipe_selector_->currentData().toInt()
                                 : -1;
    const int row = presence_rules_table_ ? presence_rules_table_->currentRow() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size() ||
        row < 0) {
        QMessageBox::information(this, "Select presence rule",
                                 "Select a presence rule row to remove.");
        return;
    }
    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    if (static_cast<std::size_t>(row) >= recipe.presence_rules.size()) {
        return;
    }
    const auto& rule = recipe.presence_rules[static_cast<std::size_t>(row)];
    QMessageBox confirmation(QMessageBox::Warning, "Remove Presence Rule",
                             QString("Remove presence rule '%1'?")
                                 .arg(QString::fromStdString(rule.display_name)),
                             QMessageBox::Yes | QMessageBox::Cancel, this);
    if (confirmation.exec() != QMessageBox::Yes) {
        return;
    }
    recipe.presence_rules.erase(recipe.presence_rules.begin() + row);
    saveEngineerRecipe(std::move(recipe));
    refreshPresenceRules();
}

void MainWindow::addRule() {
    const int index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (index < 0 || static_cast<std::size_t>(index) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Create or select a recipe version before adding rules.");
        return;
    }
    auto recipe = recipe_rows_[static_cast<std::size_t>(index)];
    inspection::InspectionRule rule;
    std::size_t rule_number = 1;
    for (;;) {
        const std::string candidate = "rule-" + std::to_string(rule_number);
        const bool exists = std::any_of(recipe.rules.begin(), recipe.rules.end(),
                                        [&candidate](const inspection::InspectionRule& existing) {
                                            return existing.id == candidate;
                                        });
        if (!exists) {
            rule.id = candidate;
            break;
        }
        ++rule_number;
    }
    if (!showRuleDialog(this, "Add Inspection Rule", rule, recipe, QString::fromStdString(rule.id))) {
        return;
    }
    recipe.rules.push_back(std::move(rule));
    recipe.rule_operator = inspection::LogicalOperator::And;
    saveEngineerRecipe(std::move(recipe));
}

void MainWindow::editRule() {
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    const int rule_index = rules_table_ ? rules_table_->currentRow() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size() ||
        rule_index < 0 || static_cast<std::size_t>(rule_index) >=
                              recipe_rows_[static_cast<std::size_t>(recipe_index)].rules.size()) {
        QMessageBox::information(this, "Select a rule", "Select a rule row to edit.");
        return;
    }
    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    const std::string rule_id =
        recipe.rules[static_cast<std::size_t>(rule_index)].id;
    auto found = std::find_if(recipe.rules.begin(), recipe.rules.end(),
                              [&](const inspection::InspectionRule& candidate) {
                                  return candidate.id == rule_id;
                              });
    if (found == recipe.rules.end()) {
        QMessageBox::information(this, "Rule unavailable", "The selected rule is no longer available.");
        return;
    }
    auto& rule = *found;
    if (!showRuleDialog(this, "Edit Inspection Rule", rule, recipe)) {
        return;
    }
    recipe.rule_operator = inspection::LogicalOperator::And;
    saveEngineerRecipe(std::move(recipe));
}

void MainWindow::removeRule() {
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    const int rule_index = rules_table_ ? rules_table_->currentRow() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size() ||
        rule_index < 0 || static_cast<std::size_t>(rule_index) >=
                              recipe_rows_[static_cast<std::size_t>(recipe_index)].rules.size()) {
        QMessageBox::information(this, "Select a rule", "Select a rule row to remove.");
        return;
    }
    auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    const std::string rule_id = recipe.rules[static_cast<std::size_t>(rule_index)].id;
    const int confirmed = QMessageBox::question(
        this, "Remove selected rule",
        QString("Remove rule \"%1\" from this recipe?")
            .arg(QString::fromStdString(recipe.rules[static_cast<std::size_t>(rule_index)].defect_message)),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (confirmed != QMessageBox::Yes) {
        return;
    }
    auto found = std::find_if(recipe.rules.begin(), recipe.rules.end(),
                              [&](const inspection::InspectionRule& candidate) {
                                  return candidate.id == rule_id;
                              });
    if (found == recipe.rules.end()) {
        QMessageBox::information(this, "Rule unavailable", "The selected rule is no longer available.");
        return;
    }
    recipe.rules.erase(found);
    recipe.rule_operator = inspection::LogicalOperator::And;
    saveEngineerRecipe(std::move(recipe));
}

void MainWindow::loadVisionImage() {
    QFileDialog dialog(this);
    dialog.setObjectName("visionImageFileDialog");
    dialog.setWindowTitle("Load Vision Test Image");
    dialog.setNameFilter("Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff)");
    dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setAcceptMode(QFileDialog::AcceptOpen);
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) {
        return;
    }
    const QString path = dialog.selectedFiles().front();
    QImage image(path);
    if (image.isNull()) {
        QMessageBox::critical(this, "Image load failed", "The selected file is not a readable image.");
        return;
    }
    selected_vision_image_ = image;
    if (recipe_rules_canvas_) {
        recipe_rules_canvas_->setImage(image);
        recipe_rules_canvas_->setTeachMode(true);
    }
    preview_click_mode_ = PreviewClickMode::SelectObject;
    displayed_blobs_.clear();
    has_selected_vision_blob_ = false;
    selected_blob_missed_frames_ = 0;
    vision_zoom_to_selection_ = false;
    if (!camera_capture_ || !camera_capture_->isRunning()) {
        latest_camera_image_ = image;
    }
    vision_preview_->setImage(image);
    vision_result_->setText(QString("Test image: %1").arg(QFileInfo(path).fileName()));
    runVisionTest();
}

void MainWindow::updateVisionSettingsSummary() {
    if (!vision_settings_summary_ || !vision_algorithm_selector_) {
        return;
    }
    const QString roi = roi_enabled_ && roi_enabled_->isChecked()
                            ? QString("ON • x=%1 y=%2 w=%3 h=%4")
                                  .arg(roi_x_->value()).arg(roi_y_->value())
                                  .arg(roi_width_->value()).arg(roi_height_->value())
                            : QStringLiteral("OFF");
    vision_settings_summary_->setText(
        QString("%1 • HSV H %2–%3 / S %4–%5 / V %6–%7 • threshold %8 • Canny %9/%10 • "
                "kernel %11 • minimum area %12 px² • max objects %13 • ROI %14 (overlay %15) • "
                "%16 named profiles")
            .arg(vision_algorithm_selector_->currentText())
            .arg(hue_min_->value()).arg(hue_max_->value())
            .arg(saturation_min_->value()).arg(saturation_max_->value())
            .arg(value_min_->value()).arg(value_max_->value())
            .arg(threshold_->value()).arg(canny_low_->value()).arg(canny_high_->value())
            .arg(morphology_kernel_->value())
            .arg(contour_area_->value(), 0, 'g', 5)
            .arg(max_objects_->value() == 0 ? QStringLiteral("unlimited")
                                           : QString::number(max_objects_->value()))
            .arg(roi)
            .arg(roi_visible_ && roi_visible_->isChecked() ? QStringLiteral("visible")
                                                           : QStringLiteral("hidden"))
            .arg(static_cast<qulonglong>(engineer_recipe_selector_ &&
                         engineer_recipe_selector_->currentData().toInt() >= 0 &&
                         static_cast<std::size_t>(engineer_recipe_selector_->currentData().toInt()) <
                             recipe_rows_.size()
                     ? recipe_rows_[static_cast<std::size_t>(
                           engineer_recipe_selector_->currentData().toInt())].object_profiles.size()
                     : 0)));
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index >= 0 && static_cast<std::size_t>(recipe_index) < recipe_rows_.size()) {
        const auto config = pipelineConfigForRecipe(recipe_rows_[static_cast<std::size_t>(recipe_index)]);
        if (config.units_per_pixel > 0.0) {
            vision_settings_summary_->setText(
                vision_settings_summary_->text() +
                QString(" • scale %1 %2/px at reference width %3 px")
                    .arg(config.units_per_pixel, 0, 'g', 6)
                    .arg(QString::fromStdString(config.measurement_unit))
                    .arg(config.calibration_reference_width));
        } else {
            vision_settings_summary_->setText(
                vision_settings_summary_->text() + " • physical scale not calibrated");
        }
    }
    const QColor box_color(box_color_selector_->currentData().toString());
    vision_settings_summary_->setText(
        vision_settings_summary_->text() +
        QString(" • boxes %1, fill %2% • background sample %3 • Lab tolerance %4")
            .arg(box_color.name())
            .arg(box_fill_opacity_->value())
            .arg(background_sampled_ ? QStringLiteral("ready") : QStringLiteral("not set"))
            .arg(background_tolerance_spin_->value()));
}

void MainWindow::scheduleVisionUpdate() {
    updateVisionSettingsSummary();
    if (!vision_live_feedback_ || !vision_live_feedback_->isChecked() ||
        !vision_update_timer_ ||
        (selected_vision_image_.isNull() && latest_camera_image_.isNull())) {
        return;
    }
    if (!vision_update_timer_->isActive()) {
        vision_update_timer_->start();
    }
}

void MainWindow::runVisionTest() {
    updateVisionSettingsSummary();
    const QImage source = !selected_vision_image_.isNull()
                              ? selected_vision_image_
                              : latest_camera_image_;
    if (source.isNull()) {
        vision_result_->setText("No source image. Load a test image or wait for the live camera preview.");
        return;
    }

    try {
        const vision::PipelineConfig config = currentPipelineConfig();
        const QImage rgb = source.convertToFormat(QImage::Format_RGB888);
        const cv::Mat bgr = camera::OpenCvFrameConverter::toBgr(rgb);
        const vision::VisionPipeline pipeline;
        const auto result = pipeline.process(bgr, config);
        if (result.diagnostic != "ok") {
            vision_result_->setText(QString("Vision test error: %1")
                                        .arg(QString::fromStdString(result.diagnostic)));
            return;
        }
        const int tracked_selection = has_selected_vision_blob_
                                          ? findTrackedBlob(result.blobs, selected_vision_blob_)
                                          : -1;
        displayed_blobs_ = smoothBlobDetections(result.blobs, displayed_blobs_);
        latest_vision_result_ = result;
        has_vision_result_ = true;
        if (tracked_selection >= 0) {
            has_selected_vision_blob_ = true;
            selected_blob_missed_frames_ = 0;
            selected_vision_blob_ = displayed_blobs_[static_cast<std::size_t>(tracked_selection)];
        } else if (has_selected_vision_blob_) {
            ++selected_blob_missed_frames_;
            if (!object_tracking_lock_ || !object_tracking_lock_->isChecked() ||
                selected_blob_missed_frames_ > 8) {
                has_selected_vision_blob_ = false;
                selected_blob_missed_frames_ = 0;
            }
        }
        const int selected_recipe = engineer_recipe_selector_->currentData().toInt();
        latest_vision_recipe_identity_ =
            selected_recipe >= 0 && static_cast<std::size_t>(selected_recipe) < recipe_rows_.size()
                ? recipe_rows_[static_cast<std::size_t>(selected_recipe)].recipe_id + "@" +
                      recipe_rows_[static_cast<std::size_t>(selected_recipe)].version
                : std::string{};
        {
            const QSignalBlocker selection_blocker(objects_table_);
            objects_table_->setRowCount(0);
            for (std::size_t i = 0; i < displayed_blobs_.size(); ++i) {
                const auto& blob = displayed_blobs_[i];
                const int row = static_cast<int>(i);
                objects_table_->insertRow(row);
                objects_table_->setItem(row, 0, centeredItem(QString::number(row + 1)));
                objects_table_->setItem(row, 1, centeredItem(QString::number(blob.x)));
                objects_table_->setItem(row, 2, centeredItem(QString::number(blob.y)));
                objects_table_->setItem(row, 3, centeredItem(QString("%1 × %2").arg(blob.width).arg(blob.height)));
                objects_table_->setItem(row, 4, centeredItem(QString::number(blob.area, 'f', 1)));
                objects_table_->setItem(row, 5, centeredItem(QString::number(blob.corner_count)));
                objects_table_->setItem(row, 6, centeredItem(QString::number(blob.circularity, 'f', 3)));
            }
            if (tracked_selection >= 0 && has_selected_vision_blob_) {
                objects_table_->selectRow(tracked_selection);
            }
        }
        refreshObjectDefinitions();

        cv::Mat display = result.overlay;
        if (vision_display_mode_->currentData().toString() == "mask") {
            cv::cvtColor(result.mask, display, cv::COLOR_GRAY2BGR);
            for (const auto& region : config.named_regions) {
                const auto bounds = region.boundsForImage(bgr.cols, bgr.rows);
                const cv::Rect clipped = cv::Rect(bounds.x, bounds.y, bounds.width, bounds.height) &
                                         cv::Rect(0, 0, bgr.cols, bgr.rows);
                if (!clipped.empty()) {
                    cv::rectangle(display, clipped, cv::Scalar(255, 80, 220), 2);
                }
            }
        }
        if (roi_visible_ && roi_visible_->isChecked()) {
            QString roi_label = "ROI";
            const int active_recipe = engineer_recipe_selector_->currentData().toInt();
            if (active_recipe >= 0 &&
                static_cast<std::size_t>(active_recipe) < recipe_rows_.size()) {
                roi_label = QString::fromStdString(
                    recipe_rows_[static_cast<std::size_t>(active_recipe)].product_name);
            }
            drawRoiOverlay(display, {roi_x_->value(), roi_y_->value(),
                                     roi_width_->value(), roi_height_->value(), true},
                           roi_label.toStdString());
        }
        latest_vision_display_ = display.clone();
        if (has_selected_vision_blob_) {
            const auto& blob = selected_vision_blob_;
            cv::rectangle(display, cv::Rect(blob.x, blob.y, blob.width, blob.height),
                          cv::Scalar(40, 100, 255), 4);
        }
        vision_preview_->setImage(bgrToImage(display));
        if (vision_zoom_to_selection_ && has_selected_vision_blob_) {
            const auto& blob = selected_vision_blob_;
            vision_preview_->zoomTo(QRect(blob.x, blob.y, blob.width, blob.height));
        }

        QString summary = QString("OpenCV %1  •  %2 × %3 px  •  %4 raw contours / %5 named matches  •  %6 ms")
                              .arg(QString::fromStdString(result.algorithm))
                              .arg(bgr.cols)
                              .arg(bgr.rows)
                              .arg(result.blobs.size())
                              .arg(result.named_detections.size())
                              .arg(result.processing_time_ms, 0, 'f', 2);
        const int recipe_index = engineer_recipe_selector_->currentData().toInt();
        if (recipe_index >= 0 && static_cast<std::size_t>(recipe_index) < recipe_rows_.size()) {
            const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
            inspection::RuleSet rules{recipe.rule_operator, recipe.rules};
            const auto evaluations = rules.evaluateEach(result.measurements);
            bool passed = rules.evaluateEveryRule(result.measurements);
            summary += QString("  •  Recipe rules: %1")
                           .arg(passed ? QStringLiteral("PASS") : QStringLiteral("FAIL"));
            for (std::size_t i = 0; i < evaluations.size() &&
                                    i < static_cast<std::size_t>(rules_table_->rowCount()); ++i) {
                const auto& rule = recipe.rules[i];
                const auto measurement = result.measurements.find(rule.metric);
                QString status = evaluations[i] ? "PASS" : "FAIL";
                if (measurement != result.measurements.end()) {
                    const QString unit = measurementUnit(rule.metric);
                    status += QString("  •  actual %1%2; target %3 %4 (±%5)")
                                  .arg(measurement->second, 0, 'f', 3)
                                  .arg(unit.isEmpty() ? QString() : " " + unit)
                                  .arg(QString::fromStdString(rule.comparator))
                                  .arg(rule.value, 0, 'f', 3)
                                  .arg(rule.tolerance, 0, 'f', 3);
                } else if (!rule.required) {
                    status = "SKIPPED  •  optional metric unavailable";
                } else {
                    status += "  •  metric unavailable";
                }
                if (!evaluations[i]) {
                    status += QString("  •  %1").arg(QString::fromStdString(rule.defect_message));
                }
                rules_table_->item(static_cast<int>(i), 7)->setText(status);
            }
        } else {
            summary += "  •  Select a recipe to evaluate its rules";
        }
        vision_result_->setText(summary);
    } catch (const std::exception& error) {
        vision_result_->setText(QString("Vision test error: %1").arg(QString::fromUtf8(error.what())));
    }
}

void MainWindow::runSelectedRuleTest() {
    const int recipe_index = engineer_recipe_selector_
                                 ? engineer_recipe_selector_->currentData().toInt()
                                 : -1;
    const int rule_index = rules_table_ ? rules_table_->currentRow() : -1;
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size() ||
        rule_index < 0 ||
        static_cast<std::size_t>(rule_index) >=
            recipe_rows_[static_cast<std::size_t>(recipe_index)].rules.size()) {
        QMessageBox::information(this, "Select a rule", "Select a rule row to test.");
        return;
    }
    if (!has_vision_result_ ||
        latest_vision_recipe_identity_ !=
            recipe_rows_[static_cast<std::size_t>(recipe_index)].recipe_id + "@" +
                recipe_rows_[static_cast<std::size_t>(recipe_index)].version) {
        vision_result_->setText("Rule test unavailable  •  Run the vision test for this recipe first.");
        return;
    }

    const auto& rules =
        recipe_rows_[static_cast<std::size_t>(recipe_index)].rules;
    const std::string rule_id = rules[static_cast<std::size_t>(rule_index)].id;
    auto found = std::find_if(rules.begin(), rules.end(),
                              [&](const inspection::InspectionRule& candidate) {
                                  return candidate.id == rule_id;
                              });
    if (found == rules.end()) {
        QMessageBox::information(this, "Rule unavailable", "The selected rule is no longer available.");
        return;
    }
    const auto& rule = *found;
    const inspection::RuleSet single_rule{
        inspection::LogicalOperator::And, {rule}};
    const bool passed = single_rule.evaluateEveryRule(latest_vision_result_.measurements);
    const auto measurement = latest_vision_result_.measurements.find(rule.metric);
    QString status = passed ? "PASS" : "FAIL";
    if (measurement == latest_vision_result_.measurements.end()) {
        status += rule.required ? "  •  metric unavailable" : "  •  optional metric unavailable";
    } else {
        const QString unit = measurementUnit(rule.metric);
        status += QString("  •  actual %1%2; target %3 %4 (±%5)")
                      .arg(measurement->second, 0, 'f', 3)
                      .arg(unit.isEmpty() ? QString() : " " + unit)
                      .arg(QString::fromStdString(rule.comparator))
                      .arg(rule.value, 0, 'f', 3)
                      .arg(rule.tolerance, 0, 'f', 3);
    }
    if (!passed) {
        status += QString("  •  %1").arg(QString::fromStdString(rule.defect_message));
    }
    rules_table_->item(rule_index, 7)->setText(status);
    vision_result_->setText(QString("Selected rule %1: %2")
                                .arg(QString::fromStdString(rule.id), status));
}

void MainWindow::highlightProductionCard(int card_index) {
    if (production_preview_bgr_.empty() || !camera_preview_) {
        return;
    }
    cv::Mat canvas = production_preview_bgr_.clone();
    for (std::size_t i = 0; i < production_preview_results_.size(); ++i) {
        const auto& r = production_preview_results_[i];
        cv::Scalar color;
        switch (r.outcome) {
        case inspection::InspectionOutcome::Pass: color = cv::Scalar(100, 200, 80); break;
        case inspection::InspectionOutcome::Fail: color = cv::Scalar(60, 60, 235); break;
        case inspection::InspectionOutcome::Hold: color = cv::Scalar(40, 190, 245); break;
        default: color = cv::Scalar(160, 160, 160); break;
        }
        const int thickness = static_cast<int>(i) == card_index ? 5 : 2;
        cv::rectangle(canvas, cv::Rect(r.x, r.y, r.width, r.height), color, thickness);
    }
    camera_preview_->setFrame(bgrToImage(canvas));
}

void MainWindow::runProductionRetest() {
    if (latest_production_inspection_id_.empty()) {
        QMessageBox::information(this, "No inspection", "Run an inspection before requesting a retest.");
        return;
    }
    production_retest_request_ = true;
    runProductionInspection();
}

QString MainWindow::productionFrameError(const inspection::RecipeVersion& recipe) const {
    if (latest_camera_image_.isNull()) {
        return "ERROR  •  IMAGE REQUIRED  •  No camera frame is available; start the camera or load a test image.";
    }
    // Age is measured from receipt: the camera timestamp uses a different clock per backend.
    if (camera_capture_ && camera_capture_->isRunning() &&
        last_camera_frame_received_ != std::chrono::steady_clock::time_point{}) {
        const auto age = std::chrono::steady_clock::now() - last_camera_frame_received_;
        if (age > std::chrono::seconds(3)) {
            return QString("ERROR  •  STALE FRAME  •  The newest camera frame is %1 s old; no inspection was performed.")
                                            .arg(std::chrono::duration<double>(age).count(), 0, 'f', 1);
        }
    }
    if (camera_capture_ && camera_capture_->isRunning()) {
        const int rotation = recipe.camera_settings.rotation_degrees;
        if (camera_capture_->settings().rotation_degrees != rotation) {
            return QString("ERROR  •  Recipe requires camera orientation %1°.").arg(rotation);
        }
        const auto capture = recipe.camera_settings.capture_resolution;
        QSize expected(capture.width, capture.height);
        if (rotation % 180 != 0) {
            expected.transpose();
        }
        if (latest_camera_image_.size() != expected) {
            return QString("ERROR  •  Recipe requires a %1×%2 image. Restore the capture resolution or train a recipe at the current resolution.")
                                            .arg(expected.width()).arg(expected.height());
        }
    }
    return {};
}

void MainWindow::runTrayInspection() {
    if (inspection_in_progress_) {
        return;
    }
    const QScopedValueRollback<bool> busy(inspection_in_progress_, true);
    production_details_toggle_->setChecked(true);
    const bool linked = scan_linkage_enabled_check_ && scan_linkage_enabled_check_->isChecked();
    const QString part_number = linked ? production_part_number_ : QString{};
    const int recipe_index = activeProductionRecipeIndex();
    if ((linked && part_number.isEmpty()) || recipe_index < 0 ||
        static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        production_result_->setText("TRAY TEST  •  Scan the part number or select an active recipe first.");
        return;
    }
    const auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    if (!recipe.rules.empty() ||
        std::none_of(recipe.presence_rules.begin(), recipe.presence_rules.end(),
                     [](const auto& rule) { return rule.enabled; })) {
        production_result_->setText("TRAY TEST  •  Use a recipe with enabled fixture inspections and no measurement rules.");
        return;
    }
    if (!result_repository_ || legacy_image_directory_.isEmpty()) {
        production_result_->setText("TRAY TEST  •  History and image storage are required.");
        return;
    }
    QRegularExpression serial_pattern;
    if (linked) {
        const auto pattern = recipe.parameters.find("scan.serial.regex");
        if (pattern == recipe.parameters.end() || pattern->second.empty()) {
            production_result_->setText("TRAY TEST  •  Configure the recipe serial format first.");
            return;
        }
        serial_pattern.setPattern(QRegularExpression::anchoredPattern(QString::fromStdString(pattern->second)));
        if (!serial_pattern.isValid()) {
            production_result_->setText("TRAY TEST  •  The recipe serial pattern is invalid.");
            return;
        }
    }

    QDialog layout_dialog(this);
    layout_dialog.setWindowTitle("Tray layout");
    layout_dialog.setObjectName("trayLayoutDialog");
    QFormLayout layout_form(&layout_dialog);
    QSpinBox rows;
    QSpinBox columns;
    rows.setRange(1, 20);
    columns.setRange(1, 20);
    columns.setValue(2);
    columns.setObjectName("trayColumns");
    layout_form.addRow("Rows", &rows);
    layout_form.addRow("Columns", &columns);
    QLabel layout_note("Use an evenly spaced grid covering the image, with up to 20 slots.");
    layout_note.setWordWrap(true);
    layout_form.addRow(&layout_note);
    QDialogButtonBox layout_buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout_form.addRow(&layout_buttons);
    connect(&layout_buttons, &QDialogButtonBox::rejected, &layout_dialog, &QDialog::reject);
    connect(&layout_buttons, &QDialogButtonBox::accepted, &layout_dialog, [&] {
        if (rows.value() * columns.value() <= 20) {
            layout_dialog.accept();
        } else {
            layout_note.setText("Reduce the number of rows or columns to a total of 20 slots or fewer.");
        }
    });
    if (layout_dialog.exec() != QDialog::Accepted) {
        return;
    }

    QDialog scan_dialog(this);
    scan_dialog.setWindowTitle("Tray engineering test");
    scan_dialog.setObjectName("trayScanDialog");
    QVBoxLayout scan_layout(&scan_dialog);
    QLabel instructions("Scan each serial into its physical slot, counted from the top left, row by row. Leave empty slots blank.");
    instructions.setWordWrap(true);
    scan_layout.addWidget(&instructions);
    auto* slot_scroll = new QScrollArea(&scan_dialog);
    auto* slot_widget = new QWidget(slot_scroll);
    auto* slot_form = new QFormLayout(slot_widget);
    slot_scroll->setWidget(slot_widget);
    slot_scroll->setWidgetResizable(true);
    scan_layout.addWidget(slot_scroll);
    std::vector<QLineEdit*> serial_inputs;
    for (int slot = 0; slot < rows.value() * columns.value(); ++slot) {
        auto* input = new QLineEdit(slot_widget);
        input->setObjectName(QString("traySerial%1").arg(slot + 1));
        slot_form->addRow(QString("Slot %1 (row %2, column %3)")
                              .arg(slot + 1).arg(slot / columns.value() + 1).arg(slot % columns.value() + 1),
                          input);
        serial_inputs.push_back(input);
        connect(input, &QLineEdit::returnPressed, &scan_dialog, [&, slot] {
            if (static_cast<std::size_t>(slot + 1) < serial_inputs.size()) {
                serial_inputs[slot + 1]->setFocus();
            }
        });
    }
    QLabel validation;
    validation.setWordWrap(true);
    scan_layout.addWidget(&validation);
    QDialogButtonBox scan_buttons(QDialogButtonBox::Cancel);
    scan_buttons.button(QDialogButtonBox::Cancel)->setAutoDefault(false);
    auto* capture_button = scan_buttons.addButton("Capture and Inspect", QDialogButtonBox::ActionRole);
    capture_button->setAutoDefault(false);
    capture_button->setObjectName("captureTrayButton");
    scan_layout.addWidget(&scan_buttons);
    connect(&scan_buttons, &QDialogButtonBox::rejected, &scan_dialog, &QDialog::reject);
    QStringList serials;
    connect(capture_button, &QPushButton::clicked, &scan_dialog, [&] {
        serials.clear();
        QSet<QString> seen;
        for (auto* input : serial_inputs) {
            const QString serial = input->text().trimmed();
            if (!serial.isEmpty()) {
                if (seen.contains(serial) || (linked && !serial_pattern.match(serial).hasMatch())) {
                    validation.setText("Each occupied slot needs a unique serial that matches the recipe format.");
                    input->setFocus();
                    return;
                }
                seen.insert(serial);
            }
            serials.append(serial);
        }
        if (seen.isEmpty()) {
            validation.setText("Scan at least one serial.");
            return;
        }
        if (const QString error = productionFrameError(recipe); !error.isEmpty()) {
            validation.setText(error);
            return;
        }
        scan_dialog.accept();
    });
    scan_dialog.resize(450, 480);
    serial_inputs.front()->setFocus();
    if (scan_dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QImage frame = latest_camera_image_;
    const int cell_width = frame.width() / columns.value();
    const int cell_height = frame.height() / rows.value();
    const QRect cell_bounds(0, 0, cell_width, cell_height);
    if (cell_bounds.isEmpty()) {
        production_result_->setText("TRAY TEST  •  The image is too small for this grid.");
        return;
    }
    for (const auto& rule : recipe.presence_rules) {
        if (rule.enabled && !cell_bounds.contains(QRect(rule.x, rule.y, rule.width, rule.height))) {
            production_result_->setText(
                QString("TRAY TEST  •  Fixture “%1” must fit inside the %2×%3 slot in slot-local coordinates.")
                    .arg(QString::fromStdString(rule.display_name)).arg(cell_width).arg(cell_height));
            return;
        }
    }

    if (!QDir().mkpath(legacy_image_directory_)) {
        production_result_->setText("TRAY TEST  •  Could not create the image storage folder.");
        return;
    }
    const QString batch_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QTemporaryDir evidence(QDir(legacy_image_directory_).absoluteFilePath("tray_" + batch_id + "_XXXXXX"));
    const QString original_path = evidence.filePath("tray_original.png");
    if (!evidence.isValid() || !evidenceImageForSave(frame).save(original_path, "PNG")) {
        production_result_->setText("TRAY TEST  •  Could not save the shared evidence image.");
        return;
    }
    struct SlotResult {
        std::string id;
        std::string serial;
        std::string notes;
        inspection::InspectionOutcome outcome;
        double score;
    };
    std::vector<SlotResult> results;
    QImage tray_preview = frame;
    try {
        const cv::Mat bgr = camera::OpenCvFrameConverter::toBgr(frame.convertToFormat(QImage::Format_RGB888));
        for (qsizetype slot = 0; slot < serials.size(); ++slot) {
            const QString& serial = serials[slot];
            if (serial.isEmpty()) {
                continue;
            }
            const int x = static_cast<int>(slot % columns.value()) * cell_width;
            const int y = static_cast<int>(slot / columns.value()) * cell_height;
            const cv::Mat crop = bgr(cv::Rect(x, y, cell_width, cell_height));
            const auto started = std::chrono::steady_clock::now();
            const auto result = evaluatePresenceRules(recipe, crop);
            const double elapsed = std::chrono::duration<double, std::milli>(
                                       std::chrono::steady_clock::now() - started).count();
            const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            const QString stem = evidence.filePath("inspection_" + id);
            const QString image_path = stem + ".png";
            const QString json_path = stem + ".json";
            const QString outcome = inspection::outcomeLabel(result.overall);
            const QImage annotated = addInspectionOverlay(
                frame.copy(x, y, cell_width, cell_height), serial,
                QString("Tray slot %1").arg(slot + 1), "ENGINEERING TEST  •  " + outcome);
            const std::string json = inspection::inspectionEvidenceJson(
                result, serial.toStdString(), "tray-engineering-test", id.toStdString(), 0, elapsed);
            QFile json_file(json_path);
            if (!evidenceImageForSave(annotated).save(image_path, "PNG") || !json_file.open(QIODevice::WriteOnly) ||
                json_file.write(json.data(), static_cast<qint64>(json.size())) != static_cast<qint64>(json.size()) ||
                !json_file.flush()) {
                production_result_->setText("TRAY TEST  •  Could not save slot evidence. No results were recorded.");
                return;
            }
            const QString notes = QString("Engineering tray test; batch=%1; slot=%2; crop=%3,%4,%5,%6; "
                                          "overall=%7; image=%8; original_image=%9; evidence_json=%10")
                                      .arg(batch_id).arg(slot + 1).arg(x).arg(y).arg(cell_width)
                                      .arg(cell_height).arg(outcome, image_path, original_path, json_path);
            results.push_back({id.toStdString(), serial.toStdString(), notes.toStdString(), result.overall,
                               result.enabled_rule_count ? 100.0 * result.pass_count / result.enabled_rule_count : 0.0});
            drawRoiOverlay(tray_preview, vision::ROI{x, y, cell_width, cell_height, true},
                           QString("Slot %1  %2").arg(slot + 1).arg(outcome));
        }
    } catch (const std::exception& error) {
        production_result_->setText(QString("TRAY TEST  •  Inspection failed. %1").arg(error.what()));
        return;
    }
    if (!database_->execute("BEGIN IMMEDIATE")) {
        production_result_->setText("TRAY TEST  •  Could not start the history transaction.");
        return;
    }
    bool saved = true;
    for (const auto& result : results) {
        const bool passed = result.outcome == inspection::InspectionOutcome::Pass;
        const std::string status = passed ? "TEST_PASS" :
            result.outcome == inspection::InspectionOutcome::Fail ? "TEST_FAIL" : "UNKNOWN_HOLD";
        if (!result_repository_->createResult(result.id, recipe.recipe_id, recipe.product_id, recipe.product_name,
                                               passed, result.score, status, result.notes, result.serial,
                                               recipe.version, {}, part_number.toStdString(), result.serial)) {
            saved = false;
            break;
        }
    }
    if (!saved || !database_->execute("COMMIT")) {
        database_->execute("ROLLBACK");
        production_result_->setText("TRAY TEST  •  Could not save the batch. No results were recorded.");
        return;
    }
    evidence.setAutoRemove(false);
    applyInspectionRetention();
    refreshHistory();
    inspected_camera_image_ = tray_preview;
    production_frame_frozen_ = true;
    camera_preview_->setFrame(inspected_camera_image_);
    production_rules_table_->setRowCount(0);
    production_diagnostics_->clear();
    if (auto* cards = production_card_container_->layout()) {
        while (auto* item = cards->takeAt(0)) {
            delete item->widget();
            delete item;
        }
    }
    retest_button_->setEnabled(false);
    const auto count_outcome = [&results](inspection::InspectionOutcome outcome) {
        return std::count_if(results.begin(), results.end(), [outcome](const SlotResult& result) {
            return result.outcome == outcome;
        });
    };
    production_result_->setText(QString("TRAY TEST  •  %1 inspections recorded\n"
                                        "%2 PASS, %3 FAIL, %4 HOLD, %5 ERROR. See Inspection History for each serial.")
                                    .arg(results.size())
                                    .arg(count_outcome(inspection::InspectionOutcome::Pass))
                                    .arg(count_outcome(inspection::InspectionOutcome::Fail))
                                    .arg(count_outcome(inspection::InspectionOutcome::Hold))
                                    .arg(count_outcome(inspection::InspectionOutcome::Error)));
    barcode_input_->clear();
    production_part_number_.clear();
    production_scan_recipe_index_ = -1;
    refreshProductionRuleSummary();
    barcode_input_->setFocus();
}

void MainWindow::runProductionInspection() {
    if (inspection_in_progress_) {
        return;  // one inspection per scan event
    }
    struct BusyGuard {
        bool& flag;
        explicit BusyGuard(bool& f) : flag(f) { flag = true; }
        ~BusyGuard() { flag = false; }
    } busy_guard(inspection_in_progress_);
    struct RecipeLockGuard {
        QComboBox* combo = nullptr;
        explicit RecipeLockGuard(QComboBox* value) : combo(value) {
            if (combo) combo->setEnabled(false);
        }
        ~RecipeLockGuard() {
            if (combo) combo->setEnabled(true);
        }
    } recipe_lock(production_recipe_selector_);
    struct RetestGuard {
        bool& flag;
        explicit RetestGuard(bool& value) : flag(value) {}
        ~RetestGuard() { flag = false; }
    } retest_guard(production_retest_request_);

    const auto total_started = std::chrono::steady_clock::now();
    const std::string retest_of = production_retest_request_
                                      ? latest_production_inspection_id_
                                      : std::string{};
    const bool scan_linkage_enabled =
        scan_linkage_enabled_check_ && scan_linkage_enabled_check_->isChecked();
    const QString scan_value = barcode_input_->text().trimmed();
    if (scan_value.isEmpty()) {
        production_result_->setText(scan_linkage_enabled && production_part_number_.isEmpty()
                                         ? "SCAN REQUIRED  •  Scan a part number or a serial-only trigger."
                                         : "SCAN REQUIRED  •  Scan or enter a serial number before running the test.");
        barcode_input_->setFocus();
        return;
    }
    int serial_only_recipe = -1;
    if (scan_linkage_enabled && production_part_number_.isEmpty()) {
        int selected_recipe = -1;
        bool has_serial_only_trigger = false;
        int selected_priority = std::numeric_limits<int>::min();
        for (std::size_t recipe_index = 0; recipe_index < recipe_rows_.size(); ++recipe_index) {
            if (!isLatestRecipeVersion(recipe_rows_, recipe_index) ||
                !inspectionActive(recipe_rows_[recipe_index])) {
                continue;
            }
            const auto& candidate = recipe_rows_[recipe_index];
            const auto trigger = candidate.parameters.find("scan.serial_only.regex");
            if (trigger != candidate.parameters.end() && !trigger->second.empty()) {
                has_serial_only_trigger = true;
                const QRegularExpression expression(QRegularExpression::anchoredPattern(
                    QString::fromStdString(trigger->second)));
                if (!expression.isValid()) {
                    production_result_->setText(
                        QString("RECIPE CONFIGURATION ERROR  •  Invalid serial-only pattern in %1.")
                            .arg(QString::fromStdString(candidate.recipe_id)));
                    barcode_input_->setFocus();
                    return;
                }
                if (expression.match(scan_value).hasMatch()) {
                    if (serial_only_recipe >= 0) {
                        production_result_->setText(
                            "AMBIGUOUS SCAN  •  Multiple serial-only triggers match. Check the mappings in Administration.");
                        barcode_input_->selectAll();
                        barcode_input_->setFocus();
                        return;
                    }
                    serial_only_recipe = static_cast<int>(recipe_index);
                }
            }
            for (int pattern_index = 0;; ++pattern_index) {
                const auto pattern_key = "scan.part.pattern." + std::to_string(pattern_index);
                const auto pattern = candidate.parameters.find(pattern_key);
                if (pattern == candidate.parameters.end()) {
                    break;
                }
                const QRegularExpression expression(QString::fromStdString(pattern->second));
                if (!expression.isValid()) {
                    production_result_->setText(
                        QString("RECIPE CONFIGURATION ERROR  •  Invalid part-number pattern in %1: %2")
                            .arg(QString::fromStdString(candidate.recipe_id),
                                 QString::fromStdString(expression.errorString().toStdString())));
                    barcode_input_->setFocus();
                    return;
                }
                const auto match = expression.match(scan_value);
                if (match.hasMatch() && match.capturedLength() == scan_value.size()) {
                    const auto priority_key = pattern_key + ".priority";
                    const int priority = candidate.parameters.count(priority_key)
                                              ? QString::fromStdString(candidate.parameters.at(priority_key)).toInt()
                                              : 0;
                    if (selected_recipe < 0 || priority >= selected_priority) {
                        selected_recipe = static_cast<int>(recipe_index);
                        selected_priority = priority;
                    }
                }
            }
        }
        if (serial_only_recipe >= 0 && selected_recipe >= 0) {
            production_result_->setText(
                "AMBIGUOUS SCAN  •  A part-number mapping and a serial-only trigger both match. Check the mappings in Administration.");
            barcode_input_->selectAll();
            barcode_input_->setFocus();
            return;
        }
        if (serial_only_recipe < 0) {
            if (selected_recipe < 0) {
                production_result_->setText(
                    has_serial_only_trigger
                        ? QString("SCAN NOT RECOGNIZED  •  No part-number or serial-only pattern matches %1").arg(scan_value)
                        : QString("PART NUMBER NOT RECOGNIZED  •  No recipe pattern matches %1").arg(scan_value));
                barcode_input_->selectAll();
                barcode_input_->setFocus();
                return;
            }
            production_scan_recipe_index_ = selected_recipe;
            production_part_number_ = scan_value;
            refreshProductionRuleSummary();
            updateProductionPreview();
            barcode_input_->clear();
            production_result_->setText(
                QString("PART ACCEPTED  •  Recipe %1 selected  •  Scan the serial number.")
                    .arg(QString::fromStdString(recipe_rows_[static_cast<std::size_t>(selected_recipe)].recipe_id)));
            barcode_input_->setFocus();
            return;
        }
    }
    const QString barcode = scan_value;
    const bool part_linkage = scan_linkage_enabled && serial_only_recipe < 0;
    if (part_linkage) {
        const int recipe_index = activeProductionRecipeIndex();
        if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
            production_result_->setText("SCAN STATE ERROR  •  Scan the part number again.");
            production_part_number_.clear();
            production_scan_recipe_index_ = -1;
            barcode_input_->setFocus();
            return;
        }
        const auto& selected_recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        const auto serial_pattern = selected_recipe.parameters.find("scan.serial.regex");
        if (serial_pattern == selected_recipe.parameters.end() ||
            serial_pattern->second.empty()) {
            production_result_->setText(
                QString("RECIPE CONFIGURATION ERROR  •  Recipe %1 has no scan.serial.regex.")
                    .arg(QString::fromStdString(selected_recipe.recipe_id)));
            barcode_input_->setFocus();
            return;
        }
        const QRegularExpression expression(QString::fromStdString(serial_pattern->second));
        const auto match = expression.match(barcode);
        if (!expression.isValid() || !match.hasMatch() ||
            match.capturedLength() != barcode.size()) {
            const auto serial_format = selected_recipe.parameters.find("scan.serial.format");
            QString format_info;
            if (serial_format != selected_recipe.parameters.end() &&
                !serial_format->second.empty() &&
                !QString::fromStdString(serial_format->second).startsWith("regex:")) {
                format_info = QString(" (format: %1)").arg(QString::fromStdString(serial_format->second));
            }
            production_result_->setText(
                QString("SERIAL REJECTED  •  The scan does not match the recipe format%1.").arg(format_info));
            barcode_input_->selectAll();
            barcode_input_->setFocus();
            return;
        }
    }
    const int recipe_index = serial_only_recipe >= 0 ? serial_only_recipe : activeProductionRecipeIndex();
    if (recipe_index < 0 ||
        static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        production_result_->setText("No active inspection recipe  •  Create and save a recipe in Engineer Lab.");
        return;
    }
    const inspection::RecipeVersion recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    if (const QString error = productionFrameError(recipe); !error.isEmpty()) {
        production_result_->setText(error);
        return;
    }
    if (!result_repository_) {
        production_result_->setText("HISTORY STORAGE UNAVAILABLE  •  Cannot safely record this test run.");
        return;
    }
    // QImage retains the captured pixels independently of subsequent frame delivery.
    const QImage frozen_frame = latest_camera_image_;
    const double capture_ms = std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - total_started).count();
    try {
        const cv::Mat bgr = camera::OpenCvFrameConverter::toBgr(frozen_frame.convertToFormat(QImage::Format_RGB888));
        const inspection::RecipeInspectionResult presence = evaluatePresenceRules(recipe, bgr);

        // Legacy measurement rules run only when the recipe has them, and never drive the primary overlay.
        const bool has_legacy_rules = !recipe.rules.empty();
        vision::VisionPipelineResult legacy;
        std::vector<bool> each_rule;
        bool legacy_passed = true;
        if (has_legacy_rules) {
            legacy = vision::VisionPipeline().process(bgr, pipelineConfigForRecipe(recipe));
            if (legacy.diagnostic != "ok") {
                production_result_->setText(
                    QString("ERROR  •  Legacy measurement rules could not run: %1")
                        .arg(QString::fromStdString(legacy.diagnostic)));
                return;
            }
            const inspection::RuleSet rules{recipe.rule_operator, recipe.rules};
            each_rule = rules.evaluateEach(legacy.measurements);
            legacy_passed = rules.evaluateEveryRule(legacy.measurements);
        }
        const std::size_t legacy_passed_count = static_cast<std::size_t>(
            std::count(each_rule.begin(), each_rule.end(), true));

        const bool has_presence = presence.enabled_rule_count > 0;
        // ERROR > FAIL > HOLD > PASS. A recipe with nothing to evaluate is recorded as HOLD, never PASS.
        inspection::InspectionOutcome overall = inspection::InspectionOutcome::Hold;
        if (has_presence) {
            overall = presence.overall;
            if (has_legacy_rules && !legacy_passed && overall == inspection::InspectionOutcome::Pass) {
                overall = inspection::InspectionOutcome::Fail;
            }
        } else if (has_legacy_rules) {
            overall = legacy_passed ? inspection::InspectionOutcome::Pass : inspection::InspectionOutcome::Fail;
        }
        const QString test_status = overall == inspection::InspectionOutcome::Pass ? "TEST PASS" :
                                    overall == inspection::InspectionOutcome::Fail ? "TEST FAIL" :
                                    overall == inspection::InspectionOutcome::Hold ? "UNKNOWN/HOLD" :
                                                                                     "UNKNOWN/HOLD  •  ERROR";
        const bool passed = overall == inspection::InspectionOutcome::Pass;
        const bool is_hold = overall == inspection::InspectionOutcome::Hold ||
                             overall == inspection::InspectionOutcome::Error;
        const double score = has_presence && presence.enabled_rule_count > 0
                                 ? 100.0 * static_cast<double>(presence.pass_count) /
                                       static_cast<double>(presence.enabled_rule_count)
                                 : (each_rule.empty() ? 0.0
                                                      : 100.0 * static_cast<double>(legacy_passed_count) /
                                                            static_cast<double>(each_rule.size()));

        // Primary overlay: the real frame plus only the configured inspections and their results.
        cv::Mat canvas = bgr.clone();
        const auto outcome_color = [](inspection::InspectionOutcome o) {
            switch (o) {
            case inspection::InspectionOutcome::Pass:  return cv::Scalar(100, 200, 80);
            case inspection::InspectionOutcome::Fail:  return cv::Scalar(60, 60, 235);
            case inspection::InspectionOutcome::Hold:  return cv::Scalar(40, 190, 245);
            default:                                    return cv::Scalar(160, 160, 160);
            }
        };
        const int thickness = std::max(2, bgr.cols / 640);
        const double font_scale = std::max(0.5, bgr.cols / 1920.0 * 0.9);
        for (const auto& r : presence.presence_results) {
            const cv::Scalar color = outcome_color(r.outcome);
            cv::rectangle(canvas, cv::Rect(r.x, r.y, r.width, r.height), color, thickness);
            if (!r.silhouette.empty()) {
                cv::polylines(canvas, r.silhouette, true, color, thickness, cv::LINE_AA);
            } else if (r.detected_width > 0 && r.detected_height > 0) {
                cv::rectangle(canvas, cv::Rect(r.detected_x, r.detected_y, r.detected_width, r.detected_height),
                              color, std::max(1, thickness - 1), cv::LINE_AA);
            }
            if (r.landmark) {
                const cv::Point point(*r.landmark);
                cv::circle(canvas, point, 4, cv::Scalar(80, 205, 255), cv::FILLED, cv::LINE_AA);
                if (r.comparison_landmark) {
                    cv::line(canvas, point, cv::Point(*r.comparison_landmark),
                             cv::Scalar(80, 205, 255), thickness, cv::LINE_AA);
                }
            }
            const std::string label = r.rule_name + " | " + (r.object_name.empty() ? r.object_id : r.object_name) +
                                      " | " + inspection::outcomeLabel(r.outcome);
            const int label_y = r.y > 24 ? r.y - 8 : r.y + r.height + 22;
            cv::putText(canvas, label, cv::Point(r.x, label_y), cv::FONT_HERSHEY_SIMPLEX, font_scale,
                        cv::Scalar(0, 0, 0), thickness + 2, cv::LINE_AA);
            cv::putText(canvas, label, cv::Point(r.x, label_y), cv::FONT_HERSHEY_SIMPLEX, font_scale, color,
                        thickness, cv::LINE_AA);
        }
        const QString traceability_serial = part_linkage
                                                ? production_part_number_ + "_" + barcode + "_" +
                                                      QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")
                                                : barcode;
        QImage annotated = addInspectionOverlay(
            bgrToImage(canvas), traceability_serial,
            QDateTime::currentDateTime().toString(Qt::ISODate) + "  •  " + QString::fromStdString(recipe.recipe_id) +
                " v" + QString::fromStdString(recipe.version),
            "ENGINEERING TEST  •  " + test_status);
        // A configured processing ROI is an engineer-defined region, so it stays visible; contours do not.
        const vision::PipelineConfig legacy_config = pipelineConfigForRecipe(recipe);
        if (recipeParameter(recipe, "vision.roi.visible", 1) != 0 && !legacy_config.rois.empty()) {
            drawRoiOverlay(annotated, legacy_config.rois.front(),
                           QString("%1 • %2").arg(QString::fromStdString(recipe.product_name), barcode));
        }

        const QString& image_directory = passed ? pass_image_directory_ : reject_image_directory_;
        if (image_directory.isEmpty()) {
            production_result_->setText("IMAGE SAVE FAILED  •  The image storage directory is unavailable.");
            return;
        }
        const QString default_directory = QDir(legacy_image_directory_).filePath(passed ? "PASS" : "REJECT");
        if (!QFileInfo(image_directory).isDir() &&
            (image_directory != default_directory || !QDir().mkpath(image_directory))) {
            production_result_->setText(QString("IMAGE SAVE FAILED  •  Cannot create image folder: %1")
                                            .arg(image_directory));
            return;
        }
        const std::string inspection_id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
        latest_production_inspection_id_ = inspection_id;
        const QString stem = QDir(image_directory).filePath(
            QString("inspection_%1").arg(QString::fromStdString(inspection_id)));
        const QString image_path = stem + ".png";
        const QString original_path = stem + "_original.png";
        const QString json_path = stem + ".json";
        if (!evidenceImageForSave(bgrToImage(bgr)).save(original_path, "PNG")) {
            production_result_->setText(
                QString("IMAGE SAVE FAILED  •  Could not save original evidence to %1").arg(original_path));
            return;
        }
        if (!evidenceImageForSave(annotated).save(image_path, "PNG")) {
            production_result_->setText(
                QString("IMAGE SAVE FAILED  •  Could not save the inspection image to %1").arg(image_path));
            return;
        }
        const double total_ms = std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - total_started).count();
        last_inspection_ms_ = total_ms;
        {
            QFile json_file(json_path);
            const std::string json = inspection::inspectionEvidenceJson(
                presence, traceability_serial.toStdString(), "engineering-test", inspection_id, capture_ms, total_ms);
            if (!json_file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
                json_file.write(json.data(), static_cast<qint64>(json.size())) != static_cast<qint64>(json.size())) {
                production_result_->setText(
                    QString("EVIDENCE SAVE FAILED  •  Could not write per-rule evidence to %1; the result is not traceable.")
                        .arg(json_path));
                return;
            }
        }

        QString notes = QString("Engineering test only; not production-qualified. overall=%1; mode=engineering-test; "
                                "part_number=%2; serial_number=%3; selected_recipe=%4; "
                                "image=%5; original_image=%6; evidence_json=%7; "
                                "presence_enabled=%8; presence_evaluated=%9; presence_pass=%10; presence_fail=%11; "
                                "presence_hold=%12; presence_error=%13; legacy_rules=%14/%15; total_ms=%16")
                            .arg(inspection::outcomeLabel(overall),
                                 part_linkage ? production_part_number_ : QString{},
                                 scan_linkage_enabled ? barcode : QStringLiteral("(single scan)"),
                                 QString::fromStdString(recipe.recipe_id),
                                 image_path, original_path, json_path)
                            .arg(presence.enabled_rule_count).arg(presence.evaluated_rule_count)
                            .arg(presence.pass_count).arg(presence.fail_count).arg(presence.hold_count)
                            .arg(presence.error_count).arg(legacy_passed_count).arg(each_rule.size())
                            .arg(total_ms, 0, 'f', 0);
        if (!retest_of.empty()) {
            notes.prepend(QString("retest_of=%1; ").arg(QString::fromStdString(retest_of)));
        }
        QStringList table_diagnostics;
        for (const auto& r : presence.presence_results) {
            notes += QString("; [%1 %2 obj=%3 ref=%4 score=%5/%6 offset=%7,%8 reason=%9]")
                         .arg(QString::fromStdString(r.rule_name), inspection::outcomeLabel(r.outcome),
                              QString::fromStdString(r.object_id), QString::fromStdString(r.reference_id))
                         .arg(r.similarity, 0, 'f', 3).arg(r.required_threshold, 0, 'f', 3)
                         .arg(r.offset_x).arg(r.offset_y)
                         .arg(QString::fromStdString(r.reason));
            table_diagnostics << QString("%1: reference %2 (%3x%4), expected ROI (%5,%6,%7x%8), search (%9,%10,%11x%12), "
                                         "detected (%13,%14,%15x%16), score %17, threshold %18, offset (%19,%20), %21 ms")
                                     .arg(QString::fromStdString(r.rule_name),
                                          QString::fromStdString(r.reference_label))
                                     .arg(r.reference_width).arg(r.reference_height)
                                     .arg(r.x).arg(r.y).arg(r.width).arg(r.height)
                                     .arg(r.search_x).arg(r.search_y).arg(r.search_width).arg(r.search_height)
                                     .arg(r.detected_x).arg(r.detected_y).arg(r.detected_width).arg(r.detected_height)
                                     .arg(r.similarity, 0, 'f', 3).arg(r.required_threshold, 0, 'f', 3)
                                     .arg(r.offset_x).arg(r.offset_y).arg(r.elapsed_ms, 0, 'f', 0);
        }
        for (std::size_t i = 0; i < recipe.rules.size() && i < each_rule.size(); ++i) {
            const auto& rule = recipe.rules[i];
            const auto measurement = legacy.measurements.find(rule.metric);
            notes += QString("; [legacy %1 %2 %3 %4 ±%5; actual %6]")
                         .arg(each_rule[i] ? "PASS" : "FAIL", measurementDescription(rule.metric),
                              QString::fromStdString(rule.comparator))
                         .arg(rule.value, 0, 'g', 8).arg(rule.tolerance, 0, 'g', 8)
                         .arg(measurement == legacy.measurements.end() ? QStringLiteral("missing")
                                                                       : QString::number(measurement->second, 'g', 8));
        }
        if (!result_repository_->createResult(
                inspection_id, recipe.recipe_id, recipe.product_id, recipe.product_name, passed, score,
                is_hold ? "UNKNOWN_HOLD" : (passed ? "TEST_PASS" : "TEST_FAIL"), notes.toStdString(),
                traceability_serial.toStdString(), recipe.version, retest_of,
                part_linkage ? production_part_number_.toStdString() : std::string{},
                scan_linkage_enabled ? barcode.toStdString() : std::string{})) {
            production_result_->setText(
                QString("HISTORY WRITE FAILED  •  %1\nImage saved: %2")
                    .arg(QString::fromStdString(database_->lastError()), image_path));
            return;
        }

        production_rules_table_->setRowCount(0);
        for (const auto& r : presence.presence_results) {
            const int row = production_rules_table_->rowCount();
            production_rules_table_->insertRow(row);
            const QColor cell_color =
                r.outcome == inspection::InspectionOutcome::Pass ? QColor("#78dba5") :
                r.outcome == inspection::InspectionOutcome::Fail ? QColor("#ff8b7a") :
                r.outcome == inspection::InspectionOutcome::Hold ? QColor("#f6c75b") : QColor("#aab4c0");
            const auto text_item = [](const QString& text) { return new QTableWidgetItem(text); };
            production_rules_table_->setItem(row, 0, text_item(QString::fromStdString(r.rule_name)));
            production_rules_table_->setItem(row, 1, text_item(QString::fromStdString(
                r.object_name.empty() ? r.object_id : r.object_name)));
            production_rules_table_->setItem(row, 2, centeredItem(r.similarity >= 0
                                                                      ? QString::number(r.similarity, 'f', 3) : "n/a"));
            production_rules_table_->setItem(row, 3, centeredItem(
                r.detected_width > 0 ? QString("%1, %2 px (±%3 / ±%4)").arg(r.offset_x).arg(r.offset_y)
                                           .arg(r.tolerance_x).arg(r.tolerance_y)
                                     : QStringLiteral("n/a")));
            production_rules_table_->setItem(row, 4, centeredItem(r.required_state.empty()
                ? QStringLiteral("—") : QString::fromStdString(r.required_state)));
            production_rules_table_->setItem(row, 5, centeredItem(r.recognized_state.empty()
                ? QStringLiteral("—") : QString::fromStdString(r.recognized_state)));
            auto* outcome_item = centeredItem(inspection::outcomeLabel(r.outcome));
            outcome_item->setForeground(cell_color);
            production_rules_table_->setItem(row, 6, outcome_item);
            production_rules_table_->setItem(row, 7, text_item(QString::fromStdString(r.reason)));
        }
        production_preview_bgr_ = bgr.clone();
        production_preview_results_ = presence.presence_results;
        if (production_card_container_) {
            auto* card_layout = qobject_cast<QVBoxLayout*>(production_card_container_->layout());
            if (card_layout) {
                while (card_layout->count() > 0) {
                    QLayoutItem* item = card_layout->takeAt(0);
                    if (item->widget()) delete item->widget();
                    delete item;
                }
            }
            for (std::size_t i = 0; i < presence.presence_results.size(); ++i) {
                const auto& r = presence.presence_results[i];
                cv::Rect crop_rect(r.x, r.y, r.width, r.height);
                crop_rect &= cv::Rect(0, 0, bgr.cols, bgr.rows);
                QPixmap crop;
                if (crop_rect.area() > 0) {
                    cv::Mat crop_bgr = bgr(crop_rect).clone();
                    crop = QPixmap::fromImage(bgrToImage(crop_bgr)).scaled(
                        96, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
                const QString outcome = QString::fromLatin1(
                    inspection::outcomeLabel(r.outcome));
                const QString name = QString::fromStdString(
                    r.rule_name.empty() ? r.object_name : r.rule_name);
                const QString state = r.recognized_state.empty()
                                          ? QStringLiteral("—")
                                          : QString::fromStdString(r.recognized_state);
                auto* card = new QPushButton(production_card_container_);
                card->setObjectName(QString("productionInspectionCard_%1").arg(i));
                card->setCheckable(true);
                card->setIcon(crop);
                card->setIconSize(QSize(96, 72));
                card->setText(QString("%1  %2\nState: %3\n%4")
                                  .arg(outcome, name, state,
                                       QString::fromStdString(r.reason)));
                card->setStyleSheet(
                    r.outcome == inspection::InspectionOutcome::Pass
                        ? "text-align:left; border:2px solid #78dba5;"
                        : r.outcome == inspection::InspectionOutcome::Fail
                            ? "text-align:left; border:2px solid #ff8b7a;"
                            : r.outcome == inspection::InspectionOutcome::Hold
                                ? "text-align:left; border:2px solid #f6c75b;"
                                : "text-align:left; border:2px solid #aab4c0;");
                card_layout->addWidget(card);
                connect(card, &QPushButton::clicked, this, [this, i](bool) {
                    highlightProductionCard(static_cast<int>(i));
                });
            }
            card_layout->addStretch();
            retest_button_->setEnabled(presence.enabled_rule_count > 0 ||
                                       presence.presence_results.size() > 0);
        }
        production_diagnostics_->setText(table_diagnostics.isEmpty() ? QStringLiteral("No object inspections were evaluated.")
                                                                      : table_diagnostics.join("\n"));

        inspected_camera_image_ = annotated;
        production_frame_frozen_ = true;
        camera_preview_->setFrame(inspected_camera_image_);
        production_result_->setText(
            QString("%1  •  %2  •  Recipe %3 v%4  •  %5 ms\n"
                    "Object inspections: %6 enabled / %7 evaluated — %8 PASS, %9 FAIL, %10 HOLD, %11 ERROR\n"
                    "Advanced measurement rules: %12 of %13 passed\nImage saved: %14")
                .arg(test_status, barcode, QString::fromStdString(recipe.recipe_id),
                     QString::fromStdString(recipe.version))
                .arg(total_ms, 0, 'f', 0)
                .arg(presence.enabled_rule_count).arg(presence.evaluated_rule_count).arg(presence.pass_count)
                .arg(presence.fail_count).arg(presence.hold_count).arg(presence.error_count)
                .arg(legacy_passed_count).arg(each_rule.size())
                .arg(image_path));
        refreshHistory();
        applyInspectionRetention();
        runGpioPulse(passed);
        barcode_input_->clear();
        production_part_number_.clear();
        production_scan_recipe_index_ = -1;
        refreshProductionRuleSummary();
        barcode_input_->setFocus();
    } catch (const std::exception& error) {
        production_result_->setText(QString("ERROR  •  %1").arg(QString::fromUtf8(error.what())));
    }
}

void MainWindow::resumeLivePreview() {
    production_frame_frozen_ = false;
    updateProductionPreview();
    production_result_->setText(
        "Engineering test mode only — no production acceptance decision is made.");
}

void MainWindow::refreshCameraDevices() {
    if (!camera_capture_ || !camera_device_selector_) {
        return;
    }

    QString enumeration_error;
    const auto devices = camera_capture_->enumerate(&enumeration_error);
    {
        const QSignalBlocker blocker(camera_device_selector_);
        camera_device_selector_->clear();
        for (const auto& device : devices) {
            camera_device_selector_->addItem(QString::fromStdString(device.display_name),
                                             QString::fromStdString(device.id));
        }
        if (devices.empty()) {
            const QString detail = enumeration_error.isEmpty()
                                       ? QStringLiteral("No compatible devices detected")
                                       : enumeration_error;
            camera_device_selector_->addItem("No video input available");
            camera_device_selector_->setToolTip(detail);
            camera_status_->setText(
                "CAMERA UNAVAILABLE  •  " + detail +
                "  •  Retry in 3 seconds; connect CAM-0 or a USB microscope");
            camera_status_->setProperty("ready", false);
            camera_status_->style()->unpolish(camera_status_);
            camera_status_->style()->polish(camera_status_);
            updateDiagnostics();
            return;
        }
        camera_device_selector_->setToolTip({});

        int selected_index = camera_device_selector_->findData(
            QSettings().value("camera/device", QString::fromStdString(camera_capture_->selectedCamera())));
        if (selected_index < 0) {
            selected_index = 0;
            for (int i = 0; i < camera_device_selector_->count(); ++i) {
                if (camera_device_selector_->itemData(i).toString().startsWith("v4l2:")) {
                    selected_index = i;
                    break;
                }
            }
        }
        camera_device_selector_->setCurrentIndex(selected_index);
    }

    // Refresh is discovery, not a request to restart the active stream.
    // Re-selecting the same device can stop and release libcamera resources while
    // callbacks are still being delivered, so leave a running camera untouched.
    if (!camera_capture_->isRunning() ||
        camera_capture_->selectedCamera() !=
            camera_device_selector_->currentData().toString().toStdString()) {
        selectCameraDevice(camera_device_selector_->currentIndex());
    }
    updateDiagnostics();
}

void MainWindow::selectCameraDevice(int index) {
    if (inspection_in_progress_ || !camera_capture_ || !camera_device_selector_ ||
        index < 0 || index >= camera_device_selector_->count()) {
        return;
    }
    const std::string device_id = camera_device_selector_->itemData(index).toString().toStdString();
    if (device_id.empty() ||
        (camera_capture_->isRunning() && camera_capture_->selectedCamera() == device_id)) {
        return;
    }

    camera_capture_->stop();
    latest_camera_image_ = QImage();
    camera_preview_->setFrame({});
    production_frame_frozen_ = false;
    if (!camera_capture_->selectCamera(device_id)) {
        camera_status_->setText("CAMERA ERROR  •  Unable to select the requested device");
        camera_status_->setProperty("ready", false);
        camera_status_->style()->unpolish(camera_status_);
        camera_status_->style()->polish(camera_status_);
        return;
    }

    camera::CameraSettings settings = camera_capture_->settings();
    const QSettings saved;
    const bool low = defaultCameraProfile() == 0;
    const QString id = QString::fromStdString(device_id);
    const QSize requested = requestedCameraSize(saved, id, low ? 1 : 5);
    settings.capture_resolution = {requested.width(), requested.height()};
    settings.rotation_degrees = saved.value(cameraPreferenceKey(id, "rotation"), 0).toInt();
    settings.fps = std::clamp(saved.value("camera/fps", low ? 10 : 30).toInt(), 5, 30);
    settings.buffer_count = std::clamp(saved.value("camera/buffers", low ? 3 : 4).toInt(), 2, 8);
    settings.camera_id = device_id;
    settings.use_libcamera = device_id.rfind("v4l2:", 0) != 0;
    QString camera_error;
    if (!camera_capture_->start(settings, &camera_error)) {
        camera_status_->setText("CAMERA UNAVAILABLE  •  " + camera_error +
                                "  •  Retrying automatically");
        camera_status_->setProperty("ready", false);
        camera_status_->style()->unpolish(camera_status_);
        camera_status_->style()->polish(camera_status_);
        return;
    }
    camera_status_->setText("STARTING  •  " + QString::fromStdString(device_id));
    camera_status_->setProperty("ready", false);
    camera_status_->style()->unpolish(camera_status_);
    camera_status_->style()->polish(camera_status_);
}

void MainWindow::refreshUsers() {
    if (!users_table_) {
        return;
    }
    users_table_->setRowCount(0);
    if (!user_repository_) {
        users_table_->setDisabled(true);
        return;
    }
    std::vector<database::UserRecord> users;
    if (!user_repository_->listUsers(users)) {
        QMessageBox::critical(this, "User list unavailable", QString::fromStdString(database_->lastError()));
        return;
    }
    for (std::size_t i = 0; i < users.size(); ++i) {
        const int row = static_cast<int>(i);
        users_table_->insertRow(row);
        users_table_->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(users[i].username)));
        users_table_->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(users[i].display_name)));
        auto* role_item = centeredItem(QString::fromStdString(users[i].role));
        role_item->setData(Qt::UserRole, QString::fromStdString(users[i].role));
        users_table_->setItem(row, 2, role_item);
    }
}

void MainWindow::addUser() {
    if (!pageAllowed(5)) {
        return;
    }
    if (!user_repository_) {
        qWarning("User repository unavailable in addUser");
        QMessageBox::critical(this, "User storage unavailable", "The local database is not ready.");
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle("Add Local User");
    dialog.setObjectName("addLocalUserDialog");
    auto* form = new QFormLayout(&dialog);
    auto* username = new QLineEdit(&dialog);
    auto* display_name = new QLineEdit(&dialog);
    auto* role = new QComboBox(&dialog);
    auto* password = new QLineEdit(&dialog);
    auto* question = new QLineEdit(&dialog);
    auto* answer = new QLineEdit(&dialog);
    username->setObjectName("newUsername");
    display_name->setObjectName("newDisplayName");
    role->setObjectName("newUserRole");
    password->setObjectName("newUserPassword");
    question->setObjectName("newUserQuestion");
    answer->setObjectName("newUserAnswer");
    for (const char* name : {"Operator", "Engineer", "Administrator"}) {
        role->addItem(name, QString::fromLatin1(name));
    }
    password->setEchoMode(QLineEdit::Password);
    password->setPlaceholderText(QString("At least %1 characters").arg(kMinimumPasswordLength));
    question->setPlaceholderText("e.g. What is the name of your first pet?");
    form->addRow("Username", username);
    form->addRow("Display name (optional)", display_name);
    form->addRow("Role", role);
    form->addRow("Password", password);
    form->addRow("Security question", question);
    form->addRow("Answer", answer);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (username->text().trimmed().isEmpty() || password->text().size() < kMinimumPasswordLength ||
        question->text().trimmed().isEmpty() || answer->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, "Invalid user",
                             QString("Username, a password of at least %1 characters, and a security question "
                                     "with its answer are required.").arg(kMinimumPasswordLength));
        return;
    }
    const QString shown_name = display_name->text().trimmed().isEmpty() ? username->text().trimmed()
                                                                        : display_name->text().trimmed();
    if (!user_repository_->createUser(username->text().trimmed().toStdString(),
                                      shown_name.toStdString(),
                                      role->currentData().toString().toStdString(),
                                      password->text().toStdString(),
                                      question->text().trimmed().toStdString(),
                                      answer->text().trimmed().toLower().toStdString())) {
        QMessageBox::critical(this, "User creation failed", QString::fromStdString(database_->lastError()));
        return;
    }
    refreshUsers();
}

void MainWindow::changeUserRole() {
    if (!pageAllowed(5) || !user_repository_) {
        return;
    }
    const int row = users_table_->currentRow();
    if (row < 0) {
        QMessageBox::information(this, "Select a user", "Select a user row first.");
        return;
    }
    const QString username = users_table_->item(row, 0)->text();
    const QString current_role = users_table_->item(row, 2)->data(Qt::UserRole).toString().trimmed();
    if (require_login_ && username == current_username_) {
        QMessageBox::information(this, "Role change blocked",
                                 "You cannot change the role of the account you are signed in with.");
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle("Change User Role");
    dialog.setObjectName("changeUserRoleDialog");
    auto* form = new QFormLayout(&dialog);
    auto* role = new QComboBox(&dialog);
    for (const char* name : {"Operator", "Engineer", "Administrator"}) {
        role->addItem(name, QString::fromLatin1(name));
    }
    role->setCurrentIndex(std::max(0, role->findData(current_role, Qt::UserRole, Qt::MatchFixedString)));
    form->addRow("Role for " + username, role);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || role->currentData().toString() == current_role) {
        return;
    }
    const QString new_role = role->currentData().toString();
    if (current_role.compare("Administrator", Qt::CaseInsensitive) == 0 &&
        new_role != "Administrator" &&
        database_->queryCount("SELECT COUNT(*) FROM users "
                              "WHERE trim(role) = 'Administrator' COLLATE NOCASE") <= 1) {
        QMessageBox::warning(this, "Role change blocked", "At least one Administrator account must remain.");
        return;
    }
    if (!user_repository_->updateRole(username.toStdString(), new_role.toStdString())) {
        QMessageBox::critical(this, "Role update failed", QString::fromStdString(database_->lastError()));
        return;
    }
    refreshUsers();
}

void MainWindow::removeUser() {
    if (!pageAllowed(5) || !user_repository_) {
        return;
    }
    const int row = users_table_->currentRow();
    if (row < 0) {
        QMessageBox::information(this, "Select a user", "Select a user row first.");
        return;
    }
    const QString username = users_table_->item(row, 0)->text();
    if (require_login_ && username == current_username_) {
        QMessageBox::information(this, "User removal blocked",
                                 "You cannot remove the account you are signed in with.");
        return;
    }
    if (users_table_->item(row, 2)->data(Qt::UserRole).toString().trimmed()
            .compare("Administrator", Qt::CaseInsensitive) == 0 &&
        database_->queryCount("SELECT COUNT(*) FROM users "
                              "WHERE trim(role) = 'Administrator' COLLATE NOCASE") <= 1) {
        QMessageBox::warning(this, "User removal blocked", "At least one Administrator account must remain.");
        return;
    }
    if (QMessageBox::question(this, "Remove User", QString("Remove local account '%1'?").arg(username)) !=
        QMessageBox::Yes) {
        return;
    }
    if (!user_repository_->deleteUser(username.toStdString())) {
        QMessageBox::critical(this, "User removal failed", QString::fromStdString(database_->lastError()));
        return;
    }
    refreshUsers();
}

void MainWindow::clearInspectionHistory() {
    if (!pageAllowed(5)) {
        return;
    }
    if (!result_repository_) {
        QMessageBox::critical(this, "History storage unavailable",
                              "Inspection history storage is not available.");
        return;
    }
    if (QMessageBox::question(
            this, "Clear Inspection History",
            "Delete all inspection history records? Evidence image and JSON files will be retained.",
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    if (!result_repository_->clearAll()) {
        QMessageBox::critical(this, "History clear failed",
                              QString::fromStdString(database_->lastError()));
        return;
    }
    refreshHistory();
}

void MainWindow::applyInspectionRetention() {
    if (!result_repository_) {
        return;
    }
    QSettings application_settings;
    QSettings settings(application_settings.fileName(), application_settings.format());
    const int limit = settings.value(historyLimitSetting, 100000).toInt();
    const int purge = settings.value(historyPurgeSetting, 1000).toInt();
    if (limit <= 0) {
        return;
    }
    const int count = result_repository_->count();
    if (count < limit) {
        return;
    }
    const int deleted = result_repository_->pruneOldest(purge);
    if (deleted > 0) {
        pruneOldestEvidenceFiles(pass_image_directory_, deleted);
        pruneOldestEvidenceFiles(reject_image_directory_, deleted);
        refreshHistory();
    }
}

void MainWindow::runGpioPulse(bool passed) {
    Q_UNUSED(passed);
    QSettings application_settings;
    QSettings settings(application_settings.fileName(), application_settings.format());
    if (!settings.value(gpioEnabledSetting, false).toBool()) {
        return;
    }
    const QString chip = settings.value(gpioChipSetting, "gpiochip0").toString().trimmed();
    const int pin = settings.value(gpioPinSetting, 0).toInt();
    const int pulse_ms = settings.value(gpioPulseSetting, 250).toInt();
    if (chip.isEmpty() || pin < 0) {
        return;
    }
    if (!QProcess::startDetached("gpioset",
                                  {chip, QString("%1=1").arg(pin)})) {
        if (diagnostics_runtime_) {
            diagnostics_runtime_->setText("GPIO action unavailable: gpioset was not found.");
        }
        return;
    }
    QTimer::singleShot(pulse_ms, this, [chip, pin] {
        QProcess::startDetached("gpioset", {chip, QString("%1=0").arg(pin)});
    });
}

void MainWindow::createRecipe() {
    QDialog dialog(this);
    dialog.setWindowTitle("Create Recipe");
    dialog.setObjectName("createRecipeDialog");
    auto* form = new QFormLayout(&dialog);
    auto* product_id = new QLineEdit(&dialog);
    auto* product_name = new QLineEdit(&dialog);
    auto* recipe_id = new QLineEdit(&dialog);
    product_id->setObjectName("recipeProductId");
    product_name->setObjectName("recipeProductName");
    recipe_id->setObjectName("recipeId");
    form->addRow("Product ID", product_id);
    form->addRow("Product name", product_name);
    form->addRow("Recipe ID", recipe_id);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (product_id->text().trimmed().isEmpty() ||
        product_name->text().trimmed().isEmpty() ||
        recipe_id->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, "Recipe not created", "Product ID, product name, and recipe ID are required.");
        return;
    }

    if (!recipe_repository_) {
        QMessageBox::critical(this, "Recipe storage unavailable", recipe_notice_->text());
        return;
    }

    // A new recipe starts blank, so reusing an ID would silently supersede the existing recipe.
    const std::string requested_id = recipe_id->text().trimmed().toStdString();
    const bool id_in_use = std::any_of(recipe_rows_.begin(), recipe_rows_.end(),
                                       [&requested_id](const inspection::RecipeVersion& existing) {
                                           return existing.recipe_id == requested_id;
                                       });
    if (id_in_use) {
        QMessageBox::warning(
            this, "Recipe ID already exists",
            QString("Recipe ID '%1' is already in use. Enter a unique ID to create a separate recipe; "
                    "new versions of an existing recipe are created by editing it in Engineer.")
                .arg(QString::fromStdString(requested_id)));
        return;
    }

    inspection::RecipeVersion recipe;
    recipe.product_id = product_id->text().trimmed().toStdString();
    recipe.product_name = product_name->text().trimmed().toStdString();
    recipe.recipe_id = recipe_id->text().trimmed().toStdString();
    if (camera_capture_ && camera_capture_->isRunning() && !latest_camera_image_.isNull()) {
        recipe.camera_settings = camera_capture_->settings();
        QSize capture_size = latest_camera_image_.size();
        if (recipe.camera_settings.rotation_degrees % 180 != 0) {
            capture_size.transpose();
        }
        recipe.camera_settings.capture_resolution = {capture_size.width(), capture_size.height()};
    }
    recipe.version = recipe_manager_.nextVersion(recipe.recipe_id);
    storePipelineConfig(recipe);
    const std::string definition = recipe.exportJson();
    if (!recipe_repository_->createRecipe(recipe.recipe_id, recipe.product_id, recipe.recipe_id,
                                          recipe.version, definition)) {
        QMessageBox::critical(
            this, "Recipe save failed",
            QString::fromStdString(database_->lastError()));
        return;
    }
    const auto stored = recipe_manager_.importRecipeJson(definition);
    if (!stored.has_value()) {
        QMessageBox::critical(this, "Recipe save failed", "The saved recipe version could not be loaded.");
        return;
    }
    recipe_rows_.push_back(*stored);
    refreshRecipes();
    if (engineer_recipe_selector_) {
        engineer_recipe_selector_->setCurrentIndex(engineer_recipe_selector_->findData(
            static_cast<int>(recipe_rows_.size() - 1)));
    }
}

void MainWindow::importRecipe() {
    const QString path = QFileDialog::getOpenFileName(this, "Import Recipe", QString(), "Recipe JSON (*.json)");
    if (path.isEmpty()) {
        return;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::critical(this, "Import failed", file.errorString());
        return;
    }

    const QByteArray json = file.readAll();
    file.close();
    try {
        const auto parsed_recipe = inspection::RecipeVersion::importJson(json.toStdString());
        if (recipe_manager_.findByVersion(parsed_recipe.recipe_id, parsed_recipe.version).has_value()) {
            QMessageBox::warning(this, "Import failed", "The selected file does not contain a valid recipe.");
            return;
        }
        if (!recipe_repository_) {
            QMessageBox::critical(this, "Recipe storage unavailable", recipe_notice_->text());
            return;
        }
        const std::string definition = parsed_recipe.exportJson();
        if (!recipe_repository_->createRecipe(parsed_recipe.recipe_id, parsed_recipe.product_id,
                                              parsed_recipe.recipe_id, parsed_recipe.version, definition)) {
            QMessageBox::critical(
                this, "Recipe import failed",
                QString::fromStdString(database_->lastError()));
            return;
        }
        const auto recipe = recipe_manager_.importRecipeJson(definition);
        if (!recipe.has_value()) {
            QMessageBox::critical(this, "Recipe import failed", "The imported version could not be loaded.");
            return;
        }
        recipe_rows_.push_back(*recipe);
        refreshRecipes();
        if (engineer_recipe_selector_) {
            engineer_recipe_selector_->setCurrentIndex(engineer_recipe_selector_->findData(
                static_cast<int>(recipe_rows_.size() - 1)));
        }
    } catch (const std::exception& error) {
        QMessageBox::critical(this, "Import failed", QString::fromUtf8(error.what()));
    }
}

void MainWindow::exportSelectedRecipe() {
    const int row = recipes_table_->currentRow();
    if (row < 0 || static_cast<std::size_t>(row) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Select a recipe row before exporting.");
        return;
    }

    const auto& recipe = recipe_rows_[static_cast<std::size_t>(row)];
    const QString suggested_name = QString::fromStdString(recipe.recipe_id + "_" + recipe.version + ".json");
    const QString path = QFileDialog::getSaveFileName(this, "Export Recipe", suggested_name, "Recipe JSON (*.json)");
    if (path.isEmpty()) {
        return;
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        QMessageBox::critical(this, "Export failed", file.errorString());
        return;
    }

    const QByteArray json = QByteArray::fromStdString(recipe.exportJson());
    const qint64 written = file.write(json);
    file.close();
    if (written != json.size()) {
        QMessageBox::critical(this, "Export failed", file.errorString());
    }
}

void MainWindow::archiveSelectedRecipe() {
    // Each table row is one recipe version; only checked rows (or the highlighted row when
    // nothing is checked) are deleted, never sibling versions or other recipes.
    std::vector<std::size_t> selected_rows;
    if (recipes_table_) {
        for (int row = 0; row < recipes_table_->rowCount(); ++row) {
            const auto* item = recipes_table_->item(row, 0);
            if (item && item->checkState() == Qt::Checked &&
                static_cast<std::size_t>(row) < recipe_rows_.size()) {
                selected_rows.push_back(static_cast<std::size_t>(row));
            }
        }
        const int current = recipes_table_->currentRow();
        if (selected_rows.empty() && current >= 0 &&
            static_cast<std::size_t>(current) < recipe_rows_.size()) {
            selected_rows.push_back(static_cast<std::size_t>(current));
        }
    }
    if (selected_rows.empty()) {
        QMessageBox::information(this, "Select a recipe",
                                 "Check one or more recipe rows (or select a row) to delete.");
        return;
    }

    if (!recipe_repository_ || !database_) {
        QMessageBox::critical(this, "Recipe storage unavailable", recipe_notice_->text());
        return;
    }

    QStringList labels;
    for (const std::size_t row : selected_rows) {
        labels << QString("%1 v%2").arg(QString::fromStdString(recipe_rows_[row].recipe_id),
                                        QString::fromStdString(recipe_rows_[row].version));
    }
    QMessageBox confirmation(QMessageBox::Warning,
                             "Delete Recipe",
                             QString("Permanently delete %1 selected recipe version(s) from the library?\n\n%2\n\n"
                                     "Other recipes and versions are not affected. "
                                     "Saved inspection history will be retained.")
                                 .arg(selected_rows.size())
                                 .arg(labels.join("\n")),
                             QMessageBox::Yes | QMessageBox::Cancel,
                             this);
    confirmation.setObjectName("archiveRecipeConfirmation");
    confirmation.setDefaultButton(QMessageBox::Cancel);
    if (confirmation.exec() != QMessageBox::Yes) {
        return;
    }

    std::vector<std::pair<std::string, std::string>> targets;
    for (const std::size_t row : selected_rows) {
        targets.emplace_back(recipe_rows_[row].recipe_id, recipe_rows_[row].version);
    }

    std::size_t deleted = 0;
    QString failure;
    for (const auto& [recipe_id, version] : targets) {
        if (!recipe_repository_->deleteRecipeVersion(recipe_id, version)) {
            failure = QString::fromStdString(database_->lastError());
            break;
        }
        recipe_manager_.removeVersion(recipe_id, version);
        recipe_rows_.erase(
            std::remove_if(recipe_rows_.begin(), recipe_rows_.end(),
                           [&](const inspection::RecipeVersion& recipe) {
                               return recipe.recipe_id == recipe_id && recipe.version == version;
                           }),
            recipe_rows_.end());
        ++deleted;
    }
    refreshRecipes();
    if (!failure.isEmpty()) {
        QMessageBox::critical(this, "Recipe deletion failed", failure);
    }
    if (deleted > 0) {
        recipe_notice_->setText(
            QString("%1 recipe version(s) deleted; other recipes and saved inspection history are retained.")
                .arg(deleted));
    }
}

void MainWindow::refreshScanLinkageMappings() {
        refreshInspectionOverview();
        if (!scan_linkage_table_) {
            return;
        }
        const bool visible = !recipe_rows_.empty();
        scan_linkage_table_->setVisible(visible);
        if (auto* description = findChild<QLabel*>("scanLinkageDescription")) {
            description->setVisible(visible);
        }
        for (const char* object_name : {"addScanLinkageButton", "editScanLinkageButton",
                                        "removeScanLinkageButton", "serialOnlyTriggerButton"}) {
            if (auto* button = findChild<QPushButton*>(object_name)) {
                button->setVisible(visible);
            }
        }
        scan_linkage_table_->setRowCount(0);
        for (std::size_t recipe_index = 0; recipe_index < recipe_rows_.size(); ++recipe_index) {
            if (!isLatestRecipeVersion(recipe_rows_, recipe_index) ||
                !inspectionActive(recipe_rows_[recipe_index])) {
                continue;
            }
            const auto& recipe = recipe_rows_[recipe_index];
            const auto trigger = recipe.parameters.find("scan.serial_only.regex");
            if (trigger != recipe.parameters.end() && !trigger->second.empty()) {
                const int row = scan_linkage_table_->rowCount();
                scan_linkage_table_->insertRow(row);
                auto* recipe_item = new QTableWidgetItem(QString("%1 v%2").arg(
                    QString::fromStdString(recipe.recipe_id), QString::fromStdString(recipe.version)));
                recipe_item->setData(Qt::UserRole, static_cast<int>(recipe_index));
                recipe_item->setData(Qt::UserRole + 1, -1);
                scan_linkage_table_->setItem(row, 0, recipe_item);
                scan_linkage_table_->setItem(row, 1, new QTableWidgetItem("Serial only"));
                scan_linkage_table_->setItem(row, 2, new QTableWidgetItem);
                scan_linkage_table_->setItem(row, 3, new QTableWidgetItem(QString::fromStdString(trigger->second)));
            }
            for (int pattern_index = 0;; ++pattern_index) {
                const auto pattern_key = "scan.part.pattern." + std::to_string(pattern_index);
                const auto pattern = recipe.parameters.find(pattern_key);
                if (pattern == recipe.parameters.end()) {
                    break;
                }
                const auto priority_key = pattern_key + ".priority";
                const int priority = recipe.parameters.count(priority_key)
                                         ? QString::fromStdString(recipe.parameters.at(priority_key)).toInt()
                                         : 0;
                const auto serial = recipe.parameters.find("scan.serial.regex");
                const auto serial_format = recipe.parameters.find("scan.serial.format");
                QString serial_display;
                if (serial == recipe.parameters.end() || serial->second.empty()) {
                    serial_display = QStringLiteral("(not configured)");
                } else if (serial_format != recipe.parameters.end() &&
                           !serial_format->second.empty() &&
                           !QString::fromStdString(serial_format->second).startsWith("regex:")) {
                    serial_display = QString("%1  [%2]").arg(
                        QString::fromStdString(serial_format->second),
                        QString::fromStdString(serial->second));
                } else {
                    serial_display = QString::fromStdString(serial->second);
                }
                const int row = scan_linkage_table_->rowCount();
                scan_linkage_table_->insertRow(row);
                scan_linkage_table_->setItem(
                    row, 0, new QTableWidgetItem(QString::fromStdString(recipe.recipe_id) +
                                                  " v" + QString::fromStdString(recipe.version)));
                scan_linkage_table_->setItem(
                    row, 1, new QTableWidgetItem(QString::fromStdString(pattern->second)));
                scan_linkage_table_->setItem(row, 2, centeredItem(QString::number(priority)));
                scan_linkage_table_->setItem(row, 3, new QTableWidgetItem(serial_display));
                scan_linkage_table_->item(row, 3)->setToolTip(
                    serial == recipe.parameters.end() ? QString{} : QString::fromStdString(serial->second));
                scan_linkage_table_->item(row, 0)->setData(
                    Qt::UserRole, static_cast<int>(recipe_index));
                scan_linkage_table_->item(row, 0)->setData(Qt::UserRole + 1, pattern_index);
            }
        }
    }

namespace {

std::vector<std::pair<QString, int>> scanPartPatterns(const inspection::RecipeVersion& recipe) {
    std::vector<std::pair<QString, int>> patterns;
    for (int index = 0;; ++index) {
        const auto key = "scan.part.pattern." + std::to_string(index);
        const auto found = recipe.parameters.find(key);
        if (found == recipe.parameters.end()) {
            break;
        }
        const auto priority = recipe.parameters.find(key + ".priority");
        patterns.emplace_back(QString::fromStdString(found->second),
                              priority == recipe.parameters.end()
                                  ? 0
                                  : QString::fromStdString(priority->second).toInt());
    }
    return patterns;
}

QString serialFormatLabel(const inspection::RecipeVersion& recipe) {
    const auto regex = recipe.parameters.find("scan.serial.regex");
    if (regex == recipe.parameters.end() || regex->second.empty()) {
        return QStringLiteral("(not set)");
    }
    const auto format = recipe.parameters.find("scan.serial.format");
    if (format != recipe.parameters.end() && !format->second.empty() &&
        !QString::fromStdString(format->second).startsWith("regex:")) {
        return QString::fromStdString(format->second);
    }
    return QString::fromStdString(regex->second);
}

std::vector<std::string> distinctObjectIds(const inspection::RecipeVersion& recipe) {
    std::vector<std::string> ids;
    for (const auto& rule : recipe.presence_rules) {
        if (!rule.object_id.empty() && std::find(ids.begin(), ids.end(), rule.object_id) == ids.end()) {
            ids.push_back(rule.object_id);
        }
    }
    return ids;
}

}  // namespace

void MainWindow::refreshInspectionOverview() {
    if (!inspections_table_) {
        return;
    }
    QString previous_id;
    if (const auto* current = inspections_table_->item(inspections_table_->currentRow(), 0)) {
        previous_id = current->data(Qt::UserRole + 2).toString();
    }

    QStringList unreachable;
    {
        const QSignalBlocker blocker(inspections_table_);
        inspections_table_->setRowCount(0);
        for (std::size_t index = 0; index < recipe_rows_.size(); ++index) {
            if (!isLatestRecipeVersion(recipe_rows_, index) || !inspectionActive(recipe_rows_[index])) {
                continue;
            }
            const auto& recipe = recipe_rows_[index];
            const auto patterns = scanPartPatterns(recipe);
            QStringList pattern_labels;
            for (const auto& [pattern, priority] : patterns) {
                pattern_labels << QString("%1 (%2)").arg(pattern).arg(priority);
            }
            const auto trigger = recipe.parameters.find("scan.serial_only.regex");
            const bool serial_only = trigger != recipe.parameters.end() && !trigger->second.empty();
            if (serial_only) {
                pattern_labels << "Serial only";
            }
            if (pattern_labels.isEmpty()) {
                unreachable << QString::fromStdString(recipe.recipe_id);
            }
            std::size_t enabled_checks = 0;
            for (const auto& rule : recipe.presence_rules) {
                enabled_checks += rule.enabled ? 1 : 0;
            }
            const int row = inspections_table_->rowCount();
            inspections_table_->insertRow(row);
            const QStringList cells{
                QString::fromStdString(recipe.recipe_id),
                QString::fromStdString(recipe.product_name),
                "v" + QString::fromStdString(recipe.version),
                pattern_labels.isEmpty() ? QStringLiteral("(no scan trigger)")
                                 : pattern_labels.join("; "),
                serial_only && patterns.empty() ? QString::fromStdString(trigger->second) : serialFormatLabel(recipe),
                QString("%1 object + %2 measurement").arg(enabled_checks).arg(recipe.rules.size()),
                QString::number(distinctObjectIds(recipe).size())};
            for (int column = 0; column < cells.size(); ++column) {
                inspections_table_->setItem(row, column, new QTableWidgetItem(cells[column]));
            }
            inspections_table_->item(row, 0)->setData(Qt::UserRole, static_cast<int>(index));
            inspections_table_->item(row, 0)->setData(Qt::UserRole + 2, QString::fromStdString(recipe.recipe_id));
        }
        int selected_row = inspections_table_->rowCount() > 0 ? 0 : -1;
        for (int row = 0; row < inspections_table_->rowCount(); ++row) {
            if (inspections_table_->item(row, 0)->data(Qt::UserRole + 2).toString() == previous_id) {
                selected_row = row;
                break;
            }
        }
        if (selected_row >= 0) {
            inspections_table_->setCurrentCell(selected_row, 0);
        }
    }

    if (inspection_linkage_status_) {
        const int latest = latestActiveInspection(recipe_rows_);
        const bool linkage = scan_linkage_enabled_check_ && scan_linkage_enabled_check_->isChecked();
        QString status;
        if (latest < 0) {
            status = QStringLiteral("No active inspection recipe");
        } else if (linkage) {
            status = QStringLiteral("Scan linkage is ON — Production selects the inspection from a part number or serial-only trigger.");
            if (!unreachable.isEmpty()) {
                status += QString("\n⚠ No scan trigger is mapped for %1.")
                              .arg(unreachable.join(", "));
            }
        } else {
            status = QString("Scan linkage is OFF — Production runs the most recently saved recipe (%1) for every "
                             "scan. Enable linkage above to select an inspection by the scan pattern.")
                         .arg(QString::fromStdString(recipe_rows_[static_cast<std::size_t>(latest)].recipe_id));
        }
        inspection_linkage_status_->setText(status);
    }
    refreshInspectionDetails();
}

void MainWindow::refreshInspectionDetails() {
    if (!inspection_checks_list_ || !inspection_objects_list_) {
        return;
    }
    inspection_checks_list_->clear();
    inspection_objects_list_->clear();
    const auto* current = inspections_table_
                              ? inspections_table_->item(inspections_table_->currentRow(), 0)
                              : nullptr;
    if (!current) {
        return;
    }
    const int index = current->data(Qt::UserRole).toInt();
    if (index < 0 || static_cast<std::size_t>(index) >= recipe_rows_.size()) {
        return;
    }
    const auto& recipe = recipe_rows_[static_cast<std::size_t>(index)];

    for (const auto& rule : recipe.presence_rules) {
        inspection_checks_list_->addItem(
            QString("%1 %2 — object '%3', match ≥ %4%, region %5,%6 (%7×%8)")
                .arg(rule.enabled ? QStringLiteral("●") : QStringLiteral("○ (disabled)"),
                     QString::fromStdString(rule.display_name.empty() ? rule.id : rule.display_name),
                     QString::fromStdString(rule.object_name))
                .arg(static_cast<int>(rule.threshold * 100.0 + 0.5))
                .arg(rule.x).arg(rule.y).arg(rule.width).arg(rule.height));
    }
    for (const auto& rule : recipe.rules) {
        inspection_checks_list_->addItem(
            QString("Measurement — %1 %2 %3")
                .arg(QString::fromStdString(rule.metric), QString::fromStdString(rule.comparator))
                .arg(rule.value));
    }
    if (inspection_checks_list_->count() == 0) {
        inspection_checks_list_->addItem("(no checks yet — add them in Engineer)");
    }

    const QString root = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath("object-references");
    const industrialvision::teaching::ReferenceStore store(root);
    for (const auto& object_id : distinctObjectIds(recipe)) {
        const QString id = QString::fromStdString(object_id);
        QString fallback_name = id;
        QStringList used_by;
        for (const auto& rule : recipe.presence_rules) {
            if (rule.object_id == object_id) {
                fallback_name = QString::fromStdString(rule.object_name);
                used_by << QString::fromStdString(rule.display_name.empty() ? rule.id : rule.display_name);
            }
        }
        const auto loaded = store.load(id);
        auto* item = new QListWidgetItem(inspection_objects_list_);
        if (!loaded.ok) {
            item->setText(QString("%1 — missing from the object library").arg(fallback_name));
            continue;
        }
        item->setText(QString("%1\n%2 reference image(s)").arg(loaded.definition.name)
                          .arg(loaded.definition.references.size()));
        item->setToolTip("Used by: " + used_by.join(", "));
        if (!loaded.definition.references.empty()) {
            cv::Mat crop = loaded.definition.references.front().crop;
            if (crop.channels() == 1) {
                cv::cvtColor(crop, crop, cv::COLOR_GRAY2BGR);
            } else if (crop.channels() == 4) {
                cv::cvtColor(crop, crop, cv::COLOR_BGRA2BGR);
            }
            if (!crop.empty() && crop.type() == CV_8UC3) {
                item->setIcon(QIcon(QPixmap::fromImage(bgrToImage(crop))));
            }
        }
    }
    if (inspection_objects_list_->count() == 0) {
        inspection_objects_list_->addItem("(no taught objects used)");
    }
}

namespace {

void setScanPatterns(inspection::RecipeVersion& recipe,
                     const std::vector<std::pair<QString, int>>& patterns,
                     const QString& serial_regex, const QString& serial_format) {
    for (auto it = recipe.parameters.begin(); it != recipe.parameters.end();) {
        const QString key = QString::fromStdString(it->first);
        if (key.startsWith("scan.part.pattern.")) {
            it = recipe.parameters.erase(it);
        } else {
            ++it;
        }
    }
    for (std::size_t index = 0; index < patterns.size(); ++index) {
        const QString key = QString("scan.part.pattern.%1").arg(index);
        recipe.parameters[key.toStdString()] = patterns[index].first.trimmed().toStdString();
        recipe.parameters[(key + ".priority").toStdString()] =
            QString::number(patterns[index].second).toStdString();
    }
    if (serial_regex.trimmed().isEmpty()) {
        recipe.parameters.erase("scan.serial.regex");
        recipe.parameters.erase("scan.serial.format");
    } else {
        recipe.parameters["scan.serial.regex"] = serial_regex.trimmed().toStdString();
        if (!serial_format.trimmed().isEmpty()) {
            recipe.parameters["scan.serial.format"] = serial_format.trimmed().toStdString();
        } else {
            recipe.parameters.erase("scan.serial.format");
        }
    }
}

QString scanParameter(const inspection::RecipeVersion& recipe, const std::string& key) {
    const auto found = recipe.parameters.find(key);
    return found == recipe.parameters.end() ? QString{} : QString::fromStdString(found->second);
}

void populateRecipeChoices(QComboBox& combo, const std::vector<inspection::RecipeVersion>& recipes) {
    for (std::size_t i = 0; i < recipes.size(); ++i) {
        if (isLatestRecipeVersion(recipes, i)) {
            const auto& recipe = recipes[i];
            combo.addItem(QString("%1 v%2").arg(QString::fromStdString(recipe.recipe_id),
                                                 QString::fromStdString(recipe.version)),
                          static_cast<int>(i));
        }
    }
}

} // namespace

    void MainWindow::saveScanLinkageRecipe(
        int recipe_index, const std::vector<std::pair<QString, int>>& patterns,
        const QString& serial_regex, const QString& serial_format) {
        if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
            QMessageBox::warning(this, "Recipe unavailable", "Select a valid recipe for the mapping.");
            return;
        }
        auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        setScanPatterns(recipe, patterns, serial_regex, serial_format);
        if (!patterns.empty()) {
            recipe.parameters.erase("inspection.active");
        }
        saveEngineerRecipe(std::move(recipe), false);
        refreshScanLinkageMappings();
    }

bool MainWindow::saveInspectionVersions(std::vector<inspection::RecipeVersion> versions) {
    std::vector<database::RecipeRecord> records;
    for (auto& recipe : versions) {
        recipe.version = recipe_manager_.nextVersion(recipe.recipe_id);
        const auto json = recipe.exportJson();
        try {
            inspection::RecipeVersion::importJson(json);
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Recipe is incomplete", QString::fromUtf8(error.what()));
            return false;
        }
        records.push_back({0, recipe.recipe_id, recipe.product_id, recipe.recipe_id, recipe.version, json});
    }
    if (!recipe_repository_ || !recipe_repository_->createRecipeVersions(records)) {
        QMessageBox::critical(this, "Recipe save failed",
                              database_ ? QString::fromStdString(database_->lastError()) : QString{});
        return false;
    }
    for (const auto& record : records) {
        recipe_manager_.importRecipeJson(record.definition_json);
    }
    for (auto& recipe : versions) {
        recipe_rows_.push_back(std::move(recipe));
    }
    production_scan_recipe_index_ = -1;
    production_part_number_.clear();
    barcode_input_->clear();
    refreshRecipes();
    return true;
}

void MainWindow::removeInspection() {
    const auto* item = inspections_table_->item(inspections_table_->currentRow(), 0);
    if (!item) {
        return;
    }
    auto recipe = recipe_rows_.at(static_cast<std::size_t>(item->data(Qt::UserRole).toInt()));
    QMessageBox confirmation(QMessageBox::Question, "Remove Inspection",
        QString("Remove inspection %1 and its scan mappings from Production? The recipe and history will be kept.")
            .arg(QString::fromStdString(recipe.recipe_id)),
        QMessageBox::Yes | QMessageBox::Cancel, this);
    confirmation.setObjectName("removeInspectionConfirmation");
    confirmation.setDefaultButton(QMessageBox::Cancel);
    if (confirmation.exec() == QMessageBox::Yes) {
        setScanPatterns(recipe, {}, scanParameter(recipe, "scan.serial.regex"),
                        scanParameter(recipe, "scan.serial.format"));
        recipe.parameters.erase("scan.serial_only.regex");
        recipe.parameters.erase("scan.serial_only.format");
        recipe.parameters["inspection.active"] = "0";
        saveInspectionVersions({std::move(recipe)});
    }
}

void MainWindow::changeInspectionRecipe() {
    const auto* item = inspections_table_->item(inspections_table_->currentRow(), 0);
    if (!item) {
        return;
    }
    const int source_index = item->data(Qt::UserRole).toInt();
    auto source = recipe_rows_.at(static_cast<std::size_t>(source_index));
    QDialog dialog(this);
    dialog.setObjectName("changeInspectionRecipeDialog");
    dialog.setWindowTitle("Change Inspection Recipe");
    auto* form = new QFormLayout(&dialog);
    auto* destination = new QComboBox(&dialog);
    destination->setObjectName("inspectionDestinationRecipe");
    populateRecipeChoices(*destination, recipe_rows_);
    destination->removeItem(destination->findData(source_index));
    if (destination->count() == 0) {
        QMessageBox::information(this, "No other recipes", "Create or import a destination recipe first.");
        return;
    }
    form->addRow("Current recipe", new QLabel(QString::fromStdString(source.recipe_id), &dialog));
    form->addRow("New recipe", destination);
    auto* help = new QLabel("Move all scan mappings to the new recipe and retire the current inspection.", &dialog);
    help->setWordWrap(true);
    form->addRow(help);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    auto target = recipe_rows_.at(static_cast<std::size_t>(destination->currentData().toInt()));
    auto target_patterns = scanPartPatterns(target);
    const auto source_patterns = scanPartPatterns(source);
    const auto source_serial = scanParameter(source, "scan.serial.regex");
    auto target_serial = scanParameter(target, "scan.serial.regex");
    auto target_format = scanParameter(target, "scan.serial.format");
    if (!source_patterns.empty() && !target_patterns.empty() && source_serial != target_serial) {
        QMessageBox::warning(this, "Serial formats differ",
                             "Both recipes have mappings with different serial formats. Match the serial formats before moving all mappings.");
        return;
    }
    if ((!source_patterns.empty() && target_patterns.empty()) || target_serial.isEmpty()) {
        target_serial = source_serial;
        target_format = scanParameter(source, "scan.serial.format");
    }
    for (const auto& mapping : source_patterns) {
        const auto existing = std::find_if(target_patterns.begin(), target_patterns.end(),
                                           [&mapping](const auto& entry) { return entry.first == mapping.first; });
        if (existing != target_patterns.end() && existing->second != mapping.second) {
            QMessageBox::warning(this, "Mapping priority conflict",
                                 "The new recipe already uses the same part-number pattern with a different priority.");
            return;
        }
        if (existing == target_patterns.end()) {
            target_patterns.push_back(mapping);
        }
    }
    const QString source_trigger = scanParameter(source, "scan.serial_only.regex");
    const QString target_trigger = scanParameter(target, "scan.serial_only.regex");
    if (!source_trigger.isEmpty()) {
        if (!target_trigger.isEmpty() && target_trigger != source_trigger) {
            QMessageBox::warning(this, "Serial-only triggers differ",
                                 "The new recipe already has a different serial-only trigger.");
            return;
        }
        target.parameters["scan.serial_only.regex"] = source_trigger.toStdString();
        target.parameters["scan.serial_only.format"] = scanParameter(source, "scan.serial_only.format").toStdString();
    }
    source.parameters.erase("scan.serial_only.regex");
    source.parameters.erase("scan.serial_only.format");
    setScanPatterns(source, {}, source_serial, scanParameter(source, "scan.serial.format"));
    source.parameters["inspection.active"] = "0";
    setScanPatterns(target, target_patterns, target_serial, target_format);
    target.parameters.erase("inspection.active");
    saveInspectionVersions({std::move(source), std::move(target)});
}

    class SerialPatternBuilderWidget : public QGroupBox {
    public:
        struct PositionRow {
            QLabel* label = nullptr;
            QComboBox* type_combo = nullptr;
            QLineEdit* fixed_edit = nullptr;
        };

        explicit SerialPatternBuilderWidget(QWidget* parent = nullptr)
            : QGroupBox("Serial Number Pattern", parent) {
            auto* group_layout = new QVBoxLayout(this);

            advanced_check_ = new QCheckBox("Custom / Advanced regular expression", this);
            advanced_check_->setObjectName("serialAdvancedCheck");
            group_layout->addWidget(advanced_check_);

            advanced_widget_ = new QWidget(this);
            auto* adv_layout = new QFormLayout(advanced_widget_);
            adv_layout->setContentsMargins(0, 0, 0, 0);
            regex_edit_ = new QLineEdit(advanced_widget_);
            regex_edit_->setObjectName("serialRegexInput");
            regex_edit_->setPlaceholderText("e.g. ^[A-Z]{2}[0-9]{13}$");
            adv_layout->addRow("Regular expression:", regex_edit_);
            group_layout->addWidget(advanced_widget_);
            advanced_widget_->setVisible(false);

            builder_widget_ = new QWidget(this);
            auto* bld_layout = new QVBoxLayout(builder_widget_);
            bld_layout->setContentsMargins(0, 0, 0, 0);

            auto* top_row = new QHBoxLayout;
            top_row->addWidget(new QLabel("Length (digits/chars):", builder_widget_));
            length_spin_ = new QSpinBox(builder_widget_);
            length_spin_->setObjectName("serialLengthSpin");
            length_spin_->setRange(1, 30);
            length_spin_->setValue(8);
            top_row->addWidget(length_spin_);
            top_row->addSpacing(12);

            top_row->addWidget(new QLabel("Quick preset:", builder_widget_));
            auto* btn_letters = new QPushButton("Letters", builder_widget_);
            btn_letters->setObjectName("serialPresetLetters");
            auto* btn_numbers = new QPushButton("Numbers", builder_widget_);
            btn_numbers->setObjectName("serialPresetNumbers");
            auto* btn_alnum = new QPushButton("Alphanumeric", builder_widget_);
            btn_alnum->setObjectName("serialPresetAlnum");
            auto* btn_any = new QPushButton("Any", builder_widget_);
            btn_any->setObjectName("serialPresetAny");
            top_row->addWidget(btn_letters);
            top_row->addWidget(btn_numbers);
            top_row->addWidget(btn_alnum);
            top_row->addWidget(btn_any);
            top_row->addStretch();
            bld_layout->addLayout(top_row);

            scroll_area_ = new QScrollArea(builder_widget_);
            scroll_area_->setWidgetResizable(true);
            scroll_area_->setMinimumHeight(140);
            scroll_area_->setMaximumHeight(200);

            positions_container_ = new QWidget;
            positions_container_->setObjectName("serialPositionsContainer");
            positions_layout_ = new QGridLayout(positions_container_);
            positions_layout_->setContentsMargins(4, 4, 4, 4);
            positions_layout_->setHorizontalSpacing(8);
            positions_layout_->setVerticalSpacing(4);
            scroll_area_->setWidget(positions_container_);
            bld_layout->addWidget(scroll_area_);

            preview_label_ = new QLabel(builder_widget_);
            preview_label_->setObjectName("serialPreviewLabel");
            preview_label_->setWordWrap(true);
            bld_layout->addWidget(preview_label_);

            group_layout->addWidget(builder_widget_);

            connect(advanced_check_, &QCheckBox::toggled, this, [this](bool checked) {
                advanced_widget_->setVisible(checked);
                builder_widget_->setVisible(!checked);
                updatePreview();
            });
            connect(regex_edit_, &QLineEdit::textChanged, this, [this]() {
                updatePreview();
            });
            connect(length_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int val) {
                setLength(val);
            });
            connect(btn_letters, &QPushButton::clicked, this, [this]() { applyPreset("L"); });
            connect(btn_numbers, &QPushButton::clicked, this, [this]() { applyPreset("N"); });
            connect(btn_alnum, &QPushButton::clicked, this, [this]() { applyPreset("A"); });
            connect(btn_any, &QPushButton::clicked, this, [this]() { applyPreset("?"); });

            setLength(8);
        }

        void setLength(int len) {
            if (len < 1) len = 1;
            if (len > 30) len = 30;
            if (length_spin_->value() != len) {
                QSignalBlocker blocker(length_spin_);
                length_spin_->setValue(len);
            }
            while (static_cast<int>(rows_.size()) < len) {
                const int index = static_cast<int>(rows_.size());
                PositionRow r;
                r.label = new QLabel(QString("Pos %1:").arg(index + 1), positions_container_);
                r.type_combo = new QComboBox(positions_container_);
                r.type_combo->addItem("Letter (A-Z, a-z)", QStringLiteral("L"));
                r.type_combo->addItem("Number / Digit (0-9)", QStringLiteral("N"));
                r.type_combo->addItem("Letter or Number (A-Z, 0-9)", QStringLiteral("A"));
                r.type_combo->addItem("Symbol (punctuation/mark)", QStringLiteral("S"));
                r.type_combo->addItem("Space", QStringLiteral("_"));
                r.type_combo->addItem("Symbol or Space", QStringLiteral("W"));
                r.type_combo->addItem("Any character", QStringLiteral("?"));
                r.type_combo->addItem("Fixed character...", QStringLiteral("="));
                r.type_combo->setCurrentIndex(1);

                r.fixed_edit = new QLineEdit(positions_container_);
                r.fixed_edit->setMaxLength(1);
                r.fixed_edit->setFixedWidth(40);
                r.fixed_edit->setPlaceholderText("char");
                r.fixed_edit->setVisible(false);

                connect(r.type_combo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                        this, [this, index](int) {
                    if (index < static_cast<int>(rows_.size())) {
                        const bool is_fixed = rows_[static_cast<std::size_t>(index)].type_combo->currentData().toString() == "=";
                        rows_[static_cast<std::size_t>(index)].fixed_edit->setVisible(is_fixed);
                    }
                    updatePreview();
                });
                connect(r.fixed_edit, &QLineEdit::textChanged, this, [this]() {
                    updatePreview();
                });

                positions_layout_->addWidget(r.label, index, 0);
                positions_layout_->addWidget(r.type_combo, index, 1);
                positions_layout_->addWidget(r.fixed_edit, index, 2);
                rows_.push_back(r);
            }
            for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
                const bool visible = (i < len);
                rows_[static_cast<std::size_t>(i)].label->setVisible(visible);
                rows_[static_cast<std::size_t>(i)].type_combo->setVisible(visible);
                const bool is_fixed = rows_[static_cast<std::size_t>(i)].type_combo->currentData().toString() == "=";
                rows_[static_cast<std::size_t>(i)].fixed_edit->setVisible(visible && is_fixed);
            }
            updatePreview();
        }

        void applyPreset(const QString& code) {
            const int count = length_spin_->value();
            for (int i = 0; i < count && i < static_cast<int>(rows_.size()); ++i) {
                auto* combo = rows_[static_cast<std::size_t>(i)].type_combo;
                if (!combo) continue;
                for (int idx = 0; idx < combo->count(); ++idx) {
                    if (combo->itemData(idx).toString() == code) {
                        combo->setCurrentIndex(idx);
                        break;
                    }
                }
            }
            updatePreview();
        }

        void updatePreview() {
            if (!preview_label_) return;
            if (advanced_check_->isChecked()) {
                const QString rx = regex_edit_->text().trimmed();
                preview_label_->setText(rx.isEmpty() ? QStringLiteral("Regex: (not specified)")
                                                    : QString("Custom regex: %1").arg(rx));
                return;
            }
            const int count = length_spin_->value();
            QStringList tokens;
            QStringList rx_parts;
            for (int i = 0; i < count && i < static_cast<int>(rows_.size()); ++i) {
                const auto& r = rows_[static_cast<std::size_t>(i)];
                const QString code = r.type_combo ? r.type_combo->currentData().toString() : QStringLiteral("N");
                if (code == "L") {
                    tokens << "Letter";
                    rx_parts << "[A-Za-z]";
                } else if (code == "N") {
                    tokens << "Number";
                    rx_parts << "[0-9]";
                } else if (code == "A") {
                    tokens << "Letter/Num";
                    rx_parts << "[A-Za-z0-9]";
                } else if (code == "S") {
                    tokens << "Symbol";
                    rx_parts << "[^A-Za-z0-9\\s]";
                } else if (code == "_") {
                    tokens << "Space";
                    rx_parts << "[ ]";
                } else if (code == "W") {
                    tokens << "Symbol/Space";
                    rx_parts << "[^A-Za-z0-9]";
                } else if (code == "?") {
                    tokens << "Any";
                    rx_parts << ".";
                } else if (code == "=") {
                    const QString ch = r.fixed_edit ? r.fixed_edit->text() : QString{};
                    tokens << (ch.isEmpty() ? QStringLiteral("Fixed(?)") : QString("'%1'").arg(ch));
                    rx_parts << (ch.isEmpty() ? QStringLiteral("?") : QRegularExpression::escape(ch));
                }
            }
            preview_label_->setText(
                QString("Length: %1  •  Rule: %2\nGenerated regex: ^%3$")
                    .arg(count)
                    .arg(tokens.join(", "))
                    .arg(rx_parts.join("")));
        }

        void load(const QString& format, const QString& regex) {
            if (format.startsWith("regex:")) {
                advanced_check_->setChecked(true);
                regex_edit_->setText(format.mid(6));
                setLength(8);
            } else if (!format.isEmpty()) {
                const QStringList tokens = format.split(',');
                if (!tokens.isEmpty() && tokens.size() <= 30) {
                    advanced_check_->setChecked(false);
                    setLength(tokens.size());
                    for (int i = 0; i < tokens.size(); ++i) {
                        const QString tok = tokens[i];
                        auto& r = rows_[static_cast<std::size_t>(i)];
                        if (tok.startsWith("=")) {
                            for (int idx = 0; idx < r.type_combo->count(); ++idx) {
                                if (r.type_combo->itemData(idx).toString() == "=") {
                                    r.type_combo->setCurrentIndex(idx);
                                    break;
                                }
                            }
                            r.fixed_edit->setText(tok.mid(1));
                            r.fixed_edit->setVisible(true);
                        } else {
                            for (int idx = 0; idx < r.type_combo->count(); ++idx) {
                                if (r.type_combo->itemData(idx).toString() == tok) {
                                    r.type_combo->setCurrentIndex(idx);
                                    break;
                                }
                            }
                            r.fixed_edit->clear();
                            r.fixed_edit->setVisible(false);
                        }
                    }
                } else {
                    advanced_check_->setChecked(true);
                    regex_edit_->setText(regex);
                }
            } else if (!regex.isEmpty()) {
                advanced_check_->setChecked(true);
                regex_edit_->setText(regex);
                setLength(8);
            } else {
                advanced_check_->setChecked(false);
                setLength(8);
                applyPreset("N");
            }
            updatePreview();
        }

        bool compile(QString& out_regex, QString& out_format, QString& out_error) {
            if (advanced_check_->isChecked()) {
                out_regex = regex_edit_->text().trimmed();
                if (out_regex.isEmpty()) {
                    out_error = "Custom regular expression cannot be empty.";
                    return false;
                }
                const QRegularExpression rx(out_regex);
                if (!rx.isValid()) {
                    out_error = "Invalid regular expression: " + rx.errorString();
                    return false;
                }
                out_format = "regex:" + out_regex;
                return true;
            }
            const int count = length_spin_->value();
            if (count < 1 || count > 30) {
                out_error = "Serial number length must be between 1 and 30 digits/characters.";
                return false;
            }
            QStringList rx_parts;
            QStringList format_parts;
            for (int i = 0; i < count; ++i) {
                if (i >= static_cast<int>(rows_.size())) break;
                const auto& r = rows_[static_cast<std::size_t>(i)];
                const QString code = r.type_combo ? r.type_combo->currentData().toString() : QStringLiteral("N");
                if (code == "L") {
                    rx_parts << "[A-Za-z]";
                    format_parts << "L";
                } else if (code == "N") {
                    rx_parts << "[0-9]";
                    format_parts << "N";
                } else if (code == "A") {
                    rx_parts << "[A-Za-z0-9]";
                    format_parts << "A";
                } else if (code == "S") {
                    rx_parts << "[^A-Za-z0-9\\s]";
                    format_parts << "S";
                } else if (code == "_") {
                    rx_parts << "[ ]";
                    format_parts << "_";
                } else if (code == "W") {
                    rx_parts << "[^A-Za-z0-9]";
                    format_parts << "W";
                } else if (code == "?") {
                    rx_parts << ".";
                    format_parts << "?";
                } else if (code == "=") {
                    const QString fixed_char = r.fixed_edit ? r.fixed_edit->text() : QString{};
                    if (fixed_char.isEmpty()) {
                        out_error = QString("Position %1 has 'Fixed character' selected, but no character was entered.").arg(i + 1);
                        return false;
                    }
                    rx_parts << QRegularExpression::escape(fixed_char);
                    format_parts << ("=" + fixed_char);
                }
            }
            out_regex = "^" + rx_parts.join("") + "$";
            out_format = format_parts.join(",");
            return true;
        }

    private:
        QCheckBox* advanced_check_ = nullptr;
        QWidget* advanced_widget_ = nullptr;
        QLineEdit* regex_edit_ = nullptr;
        QWidget* builder_widget_ = nullptr;
        QSpinBox* length_spin_ = nullptr;
        QScrollArea* scroll_area_ = nullptr;
        QWidget* positions_container_ = nullptr;
        QGridLayout* positions_layout_ = nullptr;
        QLabel* preview_label_ = nullptr;
        std::vector<PositionRow> rows_;
    };

void MainWindow::configureSerialOnlyTrigger(int recipe_index) {
    if (!pageAllowed(5) || recipe_rows_.empty()) {
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle("Serial-only Trigger");
    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    auto* recipe_combo = new QComboBox(&dialog);
    populateRecipeChoices(*recipe_combo, recipe_rows_);
    if (recipe_index >= 0) {
        recipe_combo->setCurrentIndex(recipe_combo->findData(recipe_index));
    }
    form->addRow("Recipe", recipe_combo);
    auto* enabled = new QCheckBox("Enable serial-only trigger", &dialog);
    enabled->setObjectName("serialOnlyTriggerEnabled");
    form->addRow(enabled);
    auto* builder = new SerialPatternBuilderWidget(&dialog);
    layout->addWidget(builder);
    const auto load = [&] {
        const auto& recipe = recipe_rows_[recipe_combo->currentData().toInt()];
        const QString pattern = scanParameter(recipe, "scan.serial_only.regex");
        builder->load(scanParameter(recipe, "scan.serial_only.format"), pattern);
        enabled->setChecked(!pattern.isEmpty());
        builder->setEnabled(enabled->isChecked());
    };
    connect(recipe_combo, &QComboBox::currentIndexChanged, &dialog, load);
    connect(enabled, &QCheckBox::toggled, builder, &QWidget::setEnabled);
    load();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        auto recipe = recipe_rows_[recipe_combo->currentData().toInt()];
        if (enabled->isChecked()) {
            QString pattern, format, error;
            if (!builder->compile(pattern, format, error)) {
                QMessageBox::warning(&dialog, "Invalid Serial Pattern", error);
                return;
            }
            recipe.parameters["scan.serial_only.regex"] = pattern.toStdString();
            recipe.parameters["scan.serial_only.format"] = format.toStdString();
            recipe.parameters.erase("inspection.active");
        } else {
            recipe.parameters.erase("scan.serial_only.regex");
            recipe.parameters.erase("scan.serial_only.format");
        }
        if (saveInspectionVersions({std::move(recipe)})) {
            dialog.accept();
        }
    });
    dialog.exec();
}

    void MainWindow::addScanLinkageMapping() {
        if (recipe_rows_.empty()) {
            QMessageBox::information(this, "No recipes", "Create or import a recipe before adding a mapping.");
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle("Add Part-number Mapping");
        dialog.resize(520, 520);
        auto* layout = new QVBoxLayout(&dialog);

        auto* form_layout = new QFormLayout;
        auto* recipe_combo = new QComboBox(&dialog);
        // Mappings are saved as a new version of the chosen recipe, so only the latest version may be
        // selected; an older one would drop mappings and rules added since.
        for (std::size_t index = 0; index < recipe_rows_.size(); ++index) {
            if (!isLatestRecipeVersion(recipe_rows_, index)) {
                continue;
            }
            const auto& recipe = recipe_rows_[index];
            recipe_combo->addItem(QString::fromStdString(recipe.recipe_id) + " v" +
                                      QString::fromStdString(recipe.version),
                                  static_cast<int>(index));
        }
        auto* pattern_edit = new QLineEdit(&dialog);
        pattern_edit->setPlaceholderText("e.g. LX14");
        auto* priority_spin = new QSpinBox(&dialog);
        priority_spin->setRange(-100000, 100000);

        form_layout->addRow("Recipe", recipe_combo);
        form_layout->addRow("Part-number pattern", pattern_edit);
        form_layout->addRow("Priority", priority_spin);
        layout->addLayout(form_layout);

        auto* serial_builder = new SerialPatternBuilderWidget(&dialog);
        layout->addWidget(serial_builder);

        // The serial pattern belongs to the recipe, so show its current one instead of the default.
        const auto load_recipe_serial = [this, recipe_combo, serial_builder] {
            const int index = recipe_combo->currentData().toInt();
            if (index < 0 || static_cast<std::size_t>(index) >= recipe_rows_.size()) {
                return;
            }
            const auto& params = recipe_rows_[static_cast<std::size_t>(index)].parameters;
            const auto regex = params.find("scan.serial.regex");
            if (regex == params.end() || regex->second.empty()) {
                return;
            }
            const auto format = params.find("scan.serial.format");
            serial_builder->load(format == params.end() ? QString{} : QString::fromStdString(format->second),
                                 QString::fromStdString(regex->second));
        };
        load_recipe_serial();
        connect(recipe_combo, &QComboBox::currentIndexChanged, &dialog, load_recipe_serial);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        const QString pattern = pattern_edit->text().trimmed();
        const QRegularExpression pattern_expression(pattern);
        if (pattern.isEmpty() || !pattern_expression.isValid()) {
            QMessageBox::warning(this, "Invalid mapping",
                                 "Part-number pattern is required and must be a valid regular expression.");
            return;
        }
        QString serial_regex;
        QString serial_format;
        QString serial_error;
        if (!serial_builder->compile(serial_regex, serial_format, serial_error)) {
            QMessageBox::warning(this, "Invalid Serial Pattern", serial_error);
            return;
        }

        const int recipe_index = recipe_combo->currentData().toInt();
        std::vector<std::pair<QString, int>> patterns;
        const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        for (int index = 0;; ++index) {
            const auto key = "scan.part.pattern." + std::to_string(index);
            const auto found = recipe.parameters.find(key);
            if (found == recipe.parameters.end()) {
                break;
            }
            const auto priority_key = key + ".priority";
            patterns.emplace_back(QString::fromStdString(found->second),
                                  recipe.parameters.count(priority_key)
                                      ? QString::fromStdString(recipe.parameters.at(priority_key)).toInt()
                                      : 0);
        }
        patterns.emplace_back(pattern, priority_spin->value());
        saveScanLinkageRecipe(recipe_index, patterns, serial_regex, serial_format);
    }

    void MainWindow::cloneInspection() {
        const auto* selected_item = inspections_table_
                                        ? inspections_table_->item(inspections_table_->currentRow(), 0)
                                        : nullptr;
        if (!selected_item) {
            QMessageBox::information(this, "Select an inspection", "Select the inspection to clone first.");
            return;
        }
        const int source_index = selected_item->data(Qt::UserRole).toInt();
        if (source_index < 0 || static_cast<std::size_t>(source_index) >= recipe_rows_.size()) {
            return;
        }
        if (!recipe_repository_ || !database_) {
            QMessageBox::critical(this, "Recipe storage unavailable", recipe_notice_->text());
            return;
        }
        const inspection::RecipeVersion source = recipe_rows_[static_cast<std::size_t>(source_index)];

        const auto id_in_use = [this](const std::string& id) {
            return std::any_of(recipe_rows_.begin(), recipe_rows_.end(),
                               [&id](const inspection::RecipeVersion& existing) { return existing.recipe_id == id; });
        };
        std::string suggested_id = source.recipe_id + "-copy";
        for (int suffix = 2; id_in_use(suggested_id); ++suffix) {
            suggested_id = source.recipe_id + "-copy" + std::to_string(suffix);
        }

        QDialog dialog(this);
        dialog.setObjectName("cloneInspectionDialog");
        dialog.setWindowTitle("Clone Inspection");
        dialog.resize(520, 560);
        auto* layout = new QVBoxLayout(&dialog);
        auto* intro = new QLabel(
            QString("Copies the checks, object references, regions and settings of '%1' v%2 into a new, "
                    "independent inspection. Changing the copy never changes the original.")
                .arg(QString::fromStdString(source.recipe_id), QString::fromStdString(source.version)),
            &dialog);
        intro->setWordWrap(true);
        layout->addWidget(intro);
        auto* form = new QFormLayout;
        auto* recipe_id_edit = new QLineEdit(QString::fromStdString(suggested_id), &dialog);
        recipe_id_edit->setObjectName("cloneRecipeId");
        auto* product_id_edit = new QLineEdit(QString::fromStdString(source.product_id), &dialog);
        product_id_edit->setObjectName("cloneProductId");
        auto* product_name_edit = new QLineEdit(QString::fromStdString(source.product_name), &dialog);
        product_name_edit->setObjectName("cloneProductName");
        auto* pattern_edit = new QLineEdit(&dialog);
        pattern_edit->setObjectName("clonePartPattern");
        pattern_edit->setPlaceholderText("New part number, e.g. LX15");
        auto* priority_spin = new QSpinBox(&dialog);
        priority_spin->setObjectName("clonePriority");
        priority_spin->setRange(-100000, 100000);
        form->addRow("New recipe ID", recipe_id_edit);
        form->addRow("Product ID", product_id_edit);
        form->addRow("Product name", product_name_edit);
        form->addRow("New part-number pattern", pattern_edit);
        form->addRow("Priority", priority_spin);
        layout->addLayout(form);
        auto* serial_builder = new SerialPatternBuilderWidget(&dialog);
        const auto source_serial = source.parameters.find("scan.serial.regex");
        const auto source_format = source.parameters.find("scan.serial.format");
        serial_builder->load(
            source_format != source.parameters.end() ? QString::fromStdString(source_format->second) : QString{},
            source_serial != source.parameters.end() ? QString::fromStdString(source_serial->second) : QString{});
        layout->addWidget(serial_builder);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }

        const std::string new_id = recipe_id_edit->text().trimmed().toStdString();
        const QString pattern = pattern_edit->text().trimmed();
        if (new_id.empty() || product_id_edit->text().trimmed().isEmpty() ||
            product_name_edit->text().trimmed().isEmpty()) {
            QMessageBox::warning(this, "Clone not created", "Recipe ID, product ID and product name are required.");
            return;
        }
        if (id_in_use(new_id)) {
            QMessageBox::warning(this, "Recipe ID already exists",
                                 QString("Recipe ID '%1' is already in use. Enter a unique ID for the clone.")
                                     .arg(QString::fromStdString(new_id)));
            return;
        }
        const QRegularExpression pattern_expression(pattern);
        if (pattern.isEmpty() || !pattern_expression.isValid()) {
            QMessageBox::warning(this, "Invalid part number",
                                 "A new part-number pattern is required and must be a valid regular expression.");
            return;
        }
        for (const auto& other : recipe_rows_) {
            for (const auto& [existing_pattern, existing_priority] : scanPartPatterns(other)) {
                if (existing_pattern == pattern && existing_priority == priority_spin->value()) {
                    QMessageBox::warning(
                        this, "Part number already mapped",
                        QString("Pattern '%1' is already mapped to '%2' with priority %3, so the scan would be "
                                "ambiguous. Use a different pattern or priority.")
                            .arg(pattern, QString::fromStdString(other.recipe_id))
                            .arg(existing_priority));
                    return;
                }
            }
        }
        QString serial_regex;
        QString serial_format;
        QString serial_error;
        if (!serial_builder->compile(serial_regex, serial_format, serial_error)) {
            QMessageBox::warning(this, "Invalid Serial Pattern", serial_error);
            return;
        }

        inspection::RecipeVersion clone = source;
        clone.recipe_id = new_id;
        clone.product_id = product_id_edit->text().trimmed().toStdString();
        clone.product_name = product_name_edit->text().trimmed().toStdString();
        for (auto it = clone.parameters.begin(); it != clone.parameters.end();) {
            it = QString::fromStdString(it->first).startsWith("scan.") ? clone.parameters.erase(it) : std::next(it);
        }
        clone.parameters["scan.part.pattern.0"] = pattern.toStdString();
        clone.parameters["scan.part.pattern.0.priority"] = std::to_string(priority_spin->value());
        if (!serial_regex.trimmed().isEmpty()) {
            clone.parameters["scan.serial.regex"] = serial_regex.trimmed().toStdString();
            if (!serial_format.trimmed().isEmpty()) {
                clone.parameters["scan.serial.format"] = serial_format.trimmed().toStdString();
            }
        }
        saveEngineerRecipe(std::move(clone), false);

        for (int row = 0; row < inspections_table_->rowCount(); ++row) {
            if (inspections_table_->item(row, 0)->data(Qt::UserRole + 2).toString() ==
                QString::fromStdString(new_id)) {
                inspections_table_->setCurrentCell(row, 0);
                break;
            }
        }
        recipe_notice_->setText(QString("Inspection '%1' cloned from '%2' for part number %3.")
                                    .arg(QString::fromStdString(new_id),
                                         QString::fromStdString(source.recipe_id), pattern));
    }

    void MainWindow::editScanLinkageMapping() {
        if (!scan_linkage_table_ || scan_linkage_table_->currentRow() < 0) {
            QMessageBox::information(this, "Select a mapping", "Select a mapping to edit.");
            return;
        }
        const int row = scan_linkage_table_->currentRow();
        const int recipe_index = scan_linkage_table_->item(row, 0)->data(Qt::UserRole).toInt();
        const int pattern_index = scan_linkage_table_->item(row, 0)->data(Qt::UserRole + 1).toInt();
        if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
            return;
        }
        if (pattern_index < 0) {
            configureSerialOnlyTrigger(recipe_index);
            return;
        }
        const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        QDialog dialog(this);
        dialog.setWindowTitle("Edit Part-number Mapping");
        dialog.setObjectName("editScanLinkageDialog");
        dialog.resize(520, 520);
        auto* layout = new QVBoxLayout(&dialog);

        auto* form_layout = new QFormLayout;
        auto* pattern_edit = new QLineEdit(scan_linkage_table_->item(row, 1)->text(), &dialog);
        auto* priority_spin = new QSpinBox(&dialog);
        priority_spin->setRange(-100000, 100000);
        priority_spin->setValue(scan_linkage_table_->item(row, 2)->text().toInt());

        auto* destination = new QComboBox(&dialog);
        destination->setObjectName("mappingDestinationRecipe");
        populateRecipeChoices(*destination, recipe_rows_);
        destination->setCurrentIndex(destination->findData(recipe_index));
        form_layout->addRow("Recipe", destination);
        form_layout->addRow("Part-number pattern", pattern_edit);
        form_layout->addRow("Priority", priority_spin);
        layout->addLayout(form_layout);

        auto* serial_builder = new SerialPatternBuilderWidget(&dialog);
        const auto load_serial = [&] {
            const auto& selected = recipe_rows_.at(static_cast<std::size_t>(destination->currentData().toInt()));
            const auto serial = scanParameter(selected, "scan.serial.regex");
            if (serial.isEmpty()) {
                serial_builder->load(scanParameter(recipe, "scan.serial.format"),
                                     scanParameter(recipe, "scan.serial.regex"));
            } else {
                serial_builder->load(scanParameter(selected, "scan.serial.format"), serial);
            }
        };
        load_serial();
        connect(destination, &QComboBox::currentIndexChanged, &dialog, load_serial);
        layout->addWidget(serial_builder);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        const QString pattern = pattern_edit->text().trimmed();
        const QRegularExpression pattern_expression(pattern);
        if (pattern.isEmpty() || !pattern_expression.isValid()) {
            QMessageBox::warning(this, "Invalid mapping",
                                 "Part-number pattern is required and must be a valid regular expression.");
            return;
        }
        QString serial_regex;
        QString serial_format;
        QString serial_error;
        if (!serial_builder->compile(serial_regex, serial_format, serial_error)) {
            QMessageBox::warning(this, "Invalid Serial Pattern", serial_error);
            return;
        }

        auto patterns = scanPartPatterns(recipe);
        if (pattern_index < 0 || static_cast<std::size_t>(pattern_index) >= patterns.size()) {
            return;
        }
        const int destination_index = destination->currentData().toInt();
        const std::pair<QString, int> mapping{pattern, priority_spin->value()};
        if (destination_index == recipe_index) {
            patterns[static_cast<std::size_t>(pattern_index)] = mapping;
            saveScanLinkageRecipe(recipe_index, patterns, serial_regex, serial_format);
            return;
        }

        auto source = recipe;
        auto target = recipe_rows_.at(static_cast<std::size_t>(destination_index));
        auto target_patterns = scanPartPatterns(target);
        if (std::any_of(target_patterns.begin(), target_patterns.end(),
                        [&pattern](const auto& entry) { return entry.first == pattern; })) {
            QMessageBox::warning(this, "Duplicate mapping", "The new recipe already uses this part-number pattern.");
            return;
        }
        patterns.erase(patterns.begin() + pattern_index);
        target_patterns.push_back(mapping);
        setScanPatterns(source, patterns, scanParameter(source, "scan.serial.regex"),
                        scanParameter(source, "scan.serial.format"));
        setScanPatterns(target, target_patterns, serial_regex, serial_format);
        target.parameters.erase("inspection.active");
        saveInspectionVersions({std::move(source), std::move(target)});
    }

    void MainWindow::removeScanLinkageMapping() {
        if (!scan_linkage_table_ || scan_linkage_table_->currentRow() < 0) {
            QMessageBox::information(this, "Select a mapping", "Select a mapping to remove.");
            return;
        }
        const int row = scan_linkage_table_->currentRow();
        const int recipe_index = scan_linkage_table_->item(row, 0)->data(Qt::UserRole).toInt();
        const int pattern_index = scan_linkage_table_->item(row, 0)->data(Qt::UserRole + 1).toInt();
        if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
            return;
        }
        if (pattern_index < 0) {
            if (QMessageBox::question(this, "Remove trigger",
                                      "Remove this serial-only trigger from the recipe?") == QMessageBox::Yes) {
                auto recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
                recipe.parameters.erase("scan.serial_only.regex");
                recipe.parameters.erase("scan.serial_only.format");
                saveInspectionVersions({std::move(recipe)});
            }
            return;
        }
        if (QMessageBox::question(this, "Remove mapping",
                                  "Remove this part-number mapping from the recipe?") != QMessageBox::Yes) {
            return;
        }
        const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        std::vector<std::pair<QString, int>> patterns;
        for (int index = 0;; ++index) {
            const auto key = "scan.part.pattern." + std::to_string(index);
            const auto found = recipe.parameters.find(key);
            if (found == recipe.parameters.end()) {
                break;
            }
            const auto priority_key = key + ".priority";
            if (index != pattern_index) {
                patterns.emplace_back(QString::fromStdString(found->second),
                                      recipe.parameters.count(priority_key)
                                          ? QString::fromStdString(recipe.parameters.at(priority_key)).toInt()
                                          : 0);
            }
        }
        const auto serial = recipe.parameters.find("scan.serial.regex");
        const auto serial_format = recipe.parameters.find("scan.serial.format");
        saveScanLinkageRecipe(recipe_index, patterns,
                              serial == recipe.parameters.end()
                                  ? QString{}
                                  : QString::fromStdString(serial->second),
                              serial_format == recipe.parameters.end()
                                  ? QString{}
                                  : QString::fromStdString(serial_format->second));
    }
    /*
    if (!recipe_repository_ || !database_) {
        QMessageBox::critical(this, "Recipe storage unavailable", recipe_notice_->text());
        return;
    }

    const std::string recipe_id = recipe_rows_[static_cast<std::size_t>(row)].recipe_id;
    QMessageBox confirmation(QMessageBox::Warning,
                             "Delete Recipe",
                             QString("Permanently delete recipe '%1' and all of its versions from the library? "
                                     "Saved inspection history will be retained.")
                                 .arg(QString::fromStdString(recipe_id)),
                             QMessageBox::Yes | QMessageBox::Cancel,
                             this);
    confirmation.setObjectName("archiveRecipeConfirmation");
    confirmation.setDefaultButton(QMessageBox::Cancel);
    if (confirmation.exec() != QMessageBox::Yes) {
        return;
    }
    if (!recipe_repository_->deleteRecipe(recipe_id)) {
        QMessageBox::critical(this, "Recipe deletion failed", QString::fromStdString(database_->lastError()));
        return;
    }

    recipe_rows_.erase(
        std::remove_if(recipe_rows_.begin(), recipe_rows_.end(),
                       [&recipe_id](const inspection::RecipeVersion& recipe) {
                           return recipe.recipe_id == recipe_id;
                       }),
        recipe_rows_.end());
    refreshRecipes();
    recipe_notice_->setText(
        QString("Recipe %1 and all of its versions are deleted; saved inspection history is retained.")
            .arg(QString::fromStdString(recipe_id)));
}
*/
void MainWindow::applyIndustrialTheme() {
    qApp->setStyle("Fusion");
    base_style_sheet_ = QStringLiteral(R"(
        QWidget#applicationShell { background: #101820; color: #e7edf2; }
        QWidget#sidebar { background: #17232d; border-right: 1px solid #293945; }
        QWidget#contentArea { background: #101820; }
        QWidget { font-size: 15px; }
        QLabel { color: #e7edf2; }
        QLabel#brand { color: #f4f7f9; font-size: 19px; font-weight: 800; letter-spacing: 2px; }
        QLabel#eyebrow { color: #8fa3b1; font-size: 10px; font-weight: 700; padding: 8px 4px; }
        QLabel#sidebarFootnote { color: #8095a4; font-size: 10px; font-weight: 700; }
        QLabel#stationTitle { color: #f4f7f9; font-size: 15px; font-weight: 700; }
        QLabel#systemBadge { background: #1d382e; color: #91d6ad; border: 1px solid #315c49; border-radius: 12px; padding: 7px 12px; font-size: 10px; font-weight: 700; }
        QLabel#sectionTitle { color: #f4f7f9; font-size: 25px; font-weight: 700; padding-bottom: 4px; }
        QLabel#warningTitle { color: #ffd27b; font-size: 18px; font-weight: 700; }
        QLabel#cameraStatus { color: #ffd27b; font-size: 11px; font-weight: 700; padding: 5px 0; }
        QLabel#cameraStatus[ready="true"] { color: #91d6ad; }
        QLabel#cameraPreview { background: #0b1115; border: 1px solid #344650; color: #7f919b; font-size: 14px; }
        QLabel#visionPreview { background: #0b1115; border: 1px solid #344650; color: #7f919b; font-size: 14px; }
        QLabel#visionResult { background: #14221c; color: #a7e4bf; border: 1px solid #315c49; padding: 10px; }
        QLabel#pageMessage { color: #c1ccd3; font-size: 14px; }
        QLabel#subtleMessage { color: #94a6b2; font-size: 12px; }
        QFrame#card { background: #192630; border: 1px solid #2b3c47; border-radius: 6px; }
        QPushButton { background: #253743; color: #e7edf2; border: 1px solid #3b505d; border-radius: 4px; padding: 10px 16px; font-weight: 600; }
        QPushButton:hover { background: #304854; }
        QPushButton:pressed { background: #1c2b34; }
        QPushButton#teachPanButton:checked, QPushButton#recipePanButton:checked {
            background: #244337; color: #a7e4bf; border-color: #54be80;
        }
        QPushButton:disabled { background: #202a30; color: #73828a; border-color: #313b40; }
        QPushButton[navigation="true"] { text-align: left; background: transparent; border: none; padding-left: 14px; color: #b7c4cc; }
        QPushButton[navigation="true"]:hover { background: #22323c; }
        QPushButton[navigation="true"]:checked { background: #244337; color: #a7e4bf; border-left: 3px solid #54be80; }
        QLineEdit { background: #111b22; color: #edf2f5; border: 1px solid #40535f; border-radius: 4px; padding: 10px; selection-background-color: #34785a; }
        QComboBox, QSpinBox, QDoubleSpinBox { background: #111b22; color: #edf2f5; border: 1px solid #40535f; border-radius: 4px; padding: 7px; }
        QComboBox QAbstractItemView { background: #17232d; color: #edf2f5; selection-background-color: #28523f; }
        QCheckBox { color: #c1ccd3; spacing: 8px; }
        QTabWidget::pane { border: 1px solid #2b3c47; background: #141f27; }
        QTabBar::tab { background: #17232d; color: #b7c4cc; padding: 10px 18px; border: 1px solid #2b3c47; }
        QTabBar::tab:selected { background: #244337; color: #a7e4bf; }
        QTableWidget, QListWidget { background: #141f27; alternate-background-color: #192630; color: #e7edf2; border: 1px solid #2b3c47; gridline-color: #2b3c47; selection-background-color: #28523f; }
        QScrollArea#administrationScroll, QWidget#administrationViewport, QWidget#administrationPage { background: transparent; }
        QHeaderView::section { background: #202f39; color: #b8c6ce; border: none; border-bottom: 1px solid #40515c; padding: 10px; font-weight: 700; }
        QDialog { background: #17232d; }
        QDialogButtonBox QPushButton { min-width: 90px; }
    )");
    applyUiScale(ui_scale_);
}

void MainWindow::applyUiScale(double scale) {
    ui_scale_ = std::clamp(scale, 0.8, 1.0);
    if (base_style_sheet_.isEmpty()) {
        return;
    }
    QString scaled = base_style_sheet_;
    const QRegularExpression dimensions(QStringLiteral("(font-size\\s*:\\s*|padding\\s*:\\s*)(\\d+)px"));
    std::vector<std::tuple<int, int, QString>> replacements;
    auto matches = dimensions.globalMatch(base_style_sheet_);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const int offset = match.capturedStart(2);
        const int length = match.capturedLength(2);
        const int value = static_cast<int>(std::lround(match.captured(2).toInt() * ui_scale_));
        replacements.emplace_back(offset, length, QString::number(std::max(1, value)));
    }
    for (auto it = replacements.rbegin(); it != replacements.rend(); ++it) {
        scaled.replace(std::get<0>(*it), std::get<1>(*it), std::get<2>(*it));
    }
    setStyleSheet(scaled);
}

}  // namespace industrialvision::ui

#include "industrialvision/ui/main_window.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHeaderView>
#include <QDoubleSpinBox>
#include <QCryptographicHash>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QPainter>
#include <QDateTime>
#include <QUuid>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QSpinBox>
#include <QAbstractItemView>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QMouseEvent>
#include <QtNetwork/QPasswordDigestor>

#include <array>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

#include "industrialvision/camera/opencv_frame_converter.hpp"
#include "industrialvision/inspection/inspection_rule.hpp"
#include "industrialvision/vision/vision_pipeline.hpp"

#include <opencv2/imgproc.hpp>

namespace industrialvision::ui {
class CameraPreview final : public QLabel {
public:
    explicit CameraPreview(QWidget* parent = nullptr)
        : QLabel(parent) {}

    void setFrame(const QImage& image) {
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
        if (!image_.isNull()) {
            setText(QString());
        }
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
        const double scale = std::min(static_cast<double>(content.width()) / image_.width(),
                                      static_cast<double>(content.height()) / image_.height());
        const QSize display_size(static_cast<int>(std::lround(image_.width() * scale)),
                                 static_cast<int>(std::lround(image_.height() * scale)));
        const QRect displayed(QPoint(content.x() + (content.width() - display_size.width()) / 2,
                                     content.y() + (content.height() - display_size.height()) / 2),
                              display_size);
        if (displayed.contains(event->pos())) {
            const QPoint position(
                std::clamp(static_cast<int>((event->pos().x() - displayed.x()) / scale),
                           0, image_.width() - 1),
                std::clamp(static_cast<int>((event->pos().y() - displayed.y()) / scale),
                           0, image_.height() - 1));
            click_handler_(position);
            event->accept();
            return;
        }
        QLabel::mousePressEvent(event);
    }

private:
    void updatePixmap() {
        if (!image_.isNull() && contentsRect().width() > 0 && contentsRect().height() > 0) {
            setPixmap(QPixmap::fromImage(image_).scaled(
                contentsRect().size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }

    QImage image_;
    std::function<void(const QPoint&)> click_handler_;
};

namespace {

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

QString hashPassword(const QString& password) {
    constexpr int iterations = 210000;
    QByteArray salt;
    for (int i = 0; i < 4; ++i) {
        const quint32 value = QRandomGenerator::system()->generate();
        salt.append(reinterpret_cast<const char*>(&value), sizeof(value));
    }
    const QByteArray derived = QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, password.toUtf8(), salt, iterations, 32);
    return QStringLiteral("pbkdf2_sha256$%1$%2$%3")
        .arg(iterations)
        .arg(QString::fromLatin1(salt.toHex()))
        .arg(QString::fromLatin1(derived.toHex()));
}

QImage bgrToImage(const cv::Mat& bgr) {
    cv::Mat rgb;
    cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
    return QImage(rgb.data, rgb.cols, rgb.rows, static_cast<int>(rgb.step),
                  QImage::Format_RGB888).copy();
}

void drawRoiOverlay(cv::Mat& image, const vision::ROI& roi) {
    if (image.empty() || roi.width <= 0 || roi.height <= 0) {
        return;
    }
    const cv::Rect clipped = cv::Rect(roi.x, roi.y, roi.width, roi.height) &
                             cv::Rect(0, 0, image.cols, image.rows);
    if (clipped.empty()) {
        return;
    }
    cv::rectangle(image, clipped, cv::Scalar(0, 220, 255), 2);
    cv::putText(image, "ROI", cv::Point(clipped.x, std::max(14, clipped.y - 5)),
                cv::FONT_HERSHEY_SIMPLEX, 0.55, cv::Scalar(0, 220, 255), 2);
}

void drawRoiOverlay(QImage& image, const vision::ROI& roi) {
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
    painter.drawRect(clipped.adjusted(1, 1, -1, -1));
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

QSpinBox* makeSpinBox(int minimum, int maximum, int value, QWidget* parent) {
    auto* spin = new QSpinBox(parent);
    spin->setRange(minimum, maximum);
    spin->setValue(value);
    return spin;
}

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
    value->setToolTip("Compare this measurement with the selected operator. Counts are whole detections; coverage is a percentage from 0 to 100.");
    auto* tolerance = new QDoubleSpinBox(&dialog);
    tolerance->setObjectName("ruleTolerance");
    tolerance->setRange(0.0, 1000000000.0);
    tolerance->setDecimals(3);
    tolerance->setValue(rule.tolerance);
    auto* required = new QCheckBox("Inspection fails if this measurement is missing", &dialog);
    required->setObjectName("ruleRequired");
    required->setChecked(rule.required);
    form->addRow("Measurement", metric);
    form->addRow("Compare using", comparator);
    form->addRow("Target (count, px, or %)", value);
    form->addRow("Tolerance (same unit as target)", tolerance);
    form->addRow(required);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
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
        24.0, std::max(previous.width, previous.height) * 1.5);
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
        if (size_ratio < 0.35 || size_ratio > 2.85 ||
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

}  // namespace

MainWindow::MainWindow(QWidget* parent, bool start_camera, QString database_path)
    : QMainWindow(parent) {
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
    sidebar->setFixedWidth(238);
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
    auto* scan_controls = new QHBoxLayout();
    barcode_input_ = new QLineEdit(readiness_card);
    barcode_input_->setObjectName("barcodeInput");
    barcode_input_->setPlaceholderText("Scan serial / barcode, then press Enter");
    barcode_input_->setMinimumWidth(260);
    production_recipe_selector_ = new QComboBox(readiness_card);
    production_recipe_selector_->setObjectName("productionRecipeSelector");
    production_recipe_selector_->setMinimumWidth(240);
    auto* inspect_button = new QPushButton("Run Engineering Test", readiness_card);
    inspect_button->setObjectName("runProductionInspectionButton");
    auto* resume_button = new QPushButton("Resume Live", readiness_card);
    resume_button->setObjectName("resumeLiveButton");
    scan_controls->addWidget(barcode_input_, 1);
    scan_controls->addWidget(production_recipe_selector_);
    scan_controls->addWidget(inspect_button);
    scan_controls->addWidget(resume_button);
    readiness_layout->addLayout(scan_controls);
    production_result_ = new QLabel(
        "Engineering test mode only — no production acceptance decision is made.",
        readiness_card);
    production_result_->setObjectName("productionResult");
    production_result_->setWordWrap(true);
    readiness_layout->addWidget(production_result_);
    camera_preview_ = new CameraPreview(readiness_card);
    camera_preview_->setText("Waiting for camera frame");
    camera_preview_->setObjectName("cameraPreview");
    camera_preview_->setMinimumSize(640, 480);
    camera_preview_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    camera_preview_->setAlignment(Qt::AlignCenter);
    camera_preview_->setScaledContents(false);
    readiness_layout->addWidget(camera_preview_, 1);
    production_layout->addWidget(readiness_card, 1);
    pages_->addWidget(production_page);
    connect(inspect_button, &QPushButton::clicked, this, &MainWindow::runProductionInspection);
    connect(barcode_input_, &QLineEdit::returnPressed, this, &MainWindow::runProductionInspection);
    connect(resume_button, &QPushButton::clicked, this, &MainWindow::resumeLivePreview);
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
    auto* archive_recipe_button = new QPushButton("Delete Recipe", recipe_page);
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

    auto* vision_controls = new QGridLayout();
    hue_min_ = makeSpinBox(0, 179, 0, vision_tab);
    hue_min_->setObjectName("visionHueMin");
    hue_max_ = makeSpinBox(0, 179, 10, vision_tab);
    hue_max_->setObjectName("visionHueMax");
    saturation_min_ = makeSpinBox(0, 255, 100, vision_tab);
    saturation_max_ = makeSpinBox(0, 255, 255, vision_tab);
    value_min_ = makeSpinBox(0, 255, 100, vision_tab);
    value_max_ = makeSpinBox(0, 255, 255, vision_tab);
    threshold_ = makeSpinBox(0, 255, 128, vision_tab);
    canny_low_ = makeSpinBox(0, 1024, 60, vision_tab);
    canny_high_ = makeSpinBox(1, 2048, 160, vision_tab);
    morphology_kernel_ = makeSpinBox(1, 31, 3, vision_tab);
    morphology_kernel_->setSingleStep(2);
    contour_area_ = new QDoubleSpinBox(vision_tab);
    contour_area_->setObjectName("visionContourArea");
    contour_area_->setRange(0.0, 100000000.0);
    contour_area_->setDecimals(1);
    contour_area_->setValue(50.0);
    max_objects_ = makeSpinBox(0, 100000, 0, vision_tab);
    max_objects_->setObjectName("visionMaxObjects");
    max_objects_->setSpecialValueText("Unlimited");
    const std::array<std::pair<QString, QWidget*>, 12> controls{{
        {"Hue min", hue_min_}, {"Hue max", hue_max_},
        {"Saturation min", saturation_min_}, {"Saturation max", saturation_max_},
        {"Value min", value_min_}, {"Value max", value_max_},
        {"Gray threshold", threshold_}, {"Canny low", canny_low_},
        {"Canny high", canny_high_}, {"Morphology kernel", morphology_kernel_},
        {"Minimum blob area (px²)", contour_area_}, {"Maximum objects (0 = unlimited)", max_objects_}
    }};
    for (std::size_t i = 0; i < controls.size(); ++i) {
        const int row = static_cast<int>(i / 4);
        const int column = static_cast<int>(i % 4) * 2;
        vision_controls->addWidget(new QLabel(controls[i].first, vision_tab), row, column);
        vision_controls->addWidget(controls[i].second, row, column + 1);
    }
    vision_details_layout->addLayout(vision_controls);
    auto* roi_controls = new QHBoxLayout();
    roi_enabled_ = new QCheckBox("Limit to ROI", vision_tab);
    roi_enabled_->setObjectName("visionRoiEnabled");
    roi_visible_ = new QCheckBox("Show ROI overlay", vision_tab);
    roi_visible_->setObjectName("visionRoiVisible");
    roi_visible_->setChecked(true);
    roi_visible_->setToolTip("Draw the current ROI on the Engineer Lab preview and on saved inspection images.");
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
    auto* save_settings_button = new QPushButton("Save Vision Settings to Recipe", vision_tab);
    save_settings_button->setObjectName("saveVisionSettingsButton");
    object_actions->addWidget(use_roi_button);
    object_actions->addWidget(save_object_button);
    object_actions->addWidget(save_region_button);
    object_actions->addWidget(presence_rule_button);
    object_actions->addWidget(count_rule_button);
    object_actions->addWidget(save_settings_button);
    object_actions->addStretch();
    vision_details_layout->addLayout(object_actions);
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
    auto* definitions_help = new QLabel(
        "Saved object types and regions are retained. Edit an object type, or save a region with the same name to update its bounds.",
        vision_tab);
    definitions_help->setObjectName("subtleMessage");
    definitions_help->setWordWrap(true);
    definitions_actions->addWidget(edit_object_button);
    definitions_actions->addWidget(definitions_help, 1);
    vision_details_layout->addLayout(definitions_actions);
    vision_result_ = new QLabel("No analysis run yet.", vision_tab);
    vision_result_->setObjectName("visionResult");
    vision_result_->setWordWrap(true);
    vision_details_layout->addWidget(vision_result_);
    connect(load_image_button, &QPushButton::clicked, this, &MainWindow::loadVisionImage);
    connect(use_live_camera_button, &QPushButton::clicked, this, [this] {
        selected_vision_image_ = QImage();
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
    connect(use_roi_button, &QPushButton::clicked, this, &MainWindow::useSelectedObjectAsRoi);
    connect(save_object_button, &QPushButton::clicked, this, &MainWindow::saveSelectedObjectProfile);
    connect(save_region_button, &QPushButton::clicked, this, &MainWindow::saveCurrentNamedRegion);
    connect(edit_object_button, &QPushButton::clicked, this, &MainWindow::editSelectedObjectProfile);
    connect(presence_rule_button, &QPushButton::clicked, this, [this] {
        addMeasurementRule("object_count", ">=", 1.0);
    });
    connect(count_rule_button, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const int count = QInputDialog::getInt(this, "Expected Object Count",
                                               "How many segmented objects must be present?",
                                               has_vision_result_ ? static_cast<int>(latest_vision_result_.blobs.size()) : 1,
                                               0, 100000, 1, &ok);
        if (ok) {
            addMeasurementRule("object_count", "==", count);
        }
    });
    connect(save_settings_button, &QPushButton::clicked, this, &MainWindow::saveVisionSettings);
    engineer_tabs->addTab(vision_tab, "Vision Lab");

    auto* rules_tab = new QWidget(engineer_tabs);
    auto* rules_layout = new QVBoxLayout(rules_tab);
    auto* rule_select_row = new QHBoxLayout();
    engineer_recipe_selector_ = new QComboBox(rules_tab);
    engineer_recipe_selector_->setObjectName("engineerRecipeSelector");
    logical_operator_selector_ = new QComboBox(rules_tab);
    logical_operator_selector_->setObjectName("ruleLogicalOperator");
    logical_operator_selector_->addItem("All rules must pass (AND)", static_cast<int>(inspection::LogicalOperator::And));
    logical_operator_selector_->addItem("Any rule may pass (OR)", static_cast<int>(inspection::LogicalOperator::Or));
    logical_operator_selector_->addItem("Single rule must fail (NOT)", static_cast<int>(inspection::LogicalOperator::Not));
    rule_select_row->addWidget(new QLabel("Recipe version", rules_tab));
    rule_select_row->addWidget(engineer_recipe_selector_, 1);
    rule_select_row->addWidget(logical_operator_selector_);
    rules_layout->addLayout(rule_select_row);
    auto* rule_explanation = new QLabel(
        "For a location rule, choose the measurement and set a count or percentage target. “100% of bounding-box area inside region” counts an object only when its entire rectangle is inside the region; compare the count (for example >= 2) to require at least two such objects. “Minimum object-pixel coverage” is the lowest percentage of segmented pixels inside the region across all detected objects of that type (0 if none are detected); for example >= 80 requires every detected object to have at least 80% of its pixels in the region. Combine a presence/count rule with coverage when the object must exist and meet the percentage. Coverage uses segmented object pixels; full containment uses the bounding box. Overlap counts intersecting bounding-box pairs, not physical contact. Target and tolerance use the measurement's units; for >= / <= tolerance widens the boundary, and == accepts target ± tolerance. AND requires every condition; OR requires any; NOT supports one condition. Each saved edit creates an immutable recipe version.",
        rules_tab);
    rule_explanation->setObjectName("subtleMessage");
    rule_explanation->setWordWrap(true);
    rules_layout->addWidget(rule_explanation);
    rules_table_ = new QTableWidget(rules_tab);
    rules_table_->setObjectName("inspectionRulesTable");
    rules_table_->setColumnCount(6);
    rules_table_->setHorizontalHeaderLabels({"Inspection condition", "Operator", "Target", "Tolerance", "Required", "Last evaluation"});
    rules_table_->horizontalHeader()->setStretchLastSection(true);
    rules_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    rules_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    rules_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    rules_table_->verticalHeader()->setVisible(false);
    rules_layout->addWidget(rules_table_, 1);
    auto* rule_actions = new QHBoxLayout();
    auto* add_rule_button = new QPushButton("Add Rule", rules_tab);
    add_rule_button->setObjectName("addRuleButton");
    auto* edit_rule_button = new QPushButton("Edit Selected", rules_tab);
    edit_rule_button->setObjectName("editRuleButton");
    auto* remove_rule_button = new QPushButton("Remove Selected", rules_tab);
    remove_rule_button->setObjectName("removeRuleButton");
    auto* save_logic_button = new QPushButton("Save Rule Logic", rules_tab);
    save_logic_button->setObjectName("saveRuleLogicButton");
    rule_actions->addWidget(add_rule_button);
    rule_actions->addWidget(edit_rule_button);
    rule_actions->addWidget(remove_rule_button);
    rule_actions->addWidget(save_logic_button);
    rule_actions->addStretch();
    rules_layout->addLayout(rule_actions);
    connect(add_rule_button, &QPushButton::clicked, this, &MainWindow::addRule);
    connect(edit_rule_button, &QPushButton::clicked, this, &MainWindow::editRule);
    connect(remove_rule_button, &QPushButton::clicked, this, &MainWindow::removeRule);
    connect(save_logic_button, &QPushButton::clicked, this, [this] {
        const int index = engineer_recipe_selector_->currentData().toInt();
        if (index < 0 || static_cast<std::size_t>(index) >= recipe_rows_.size()) {
            QMessageBox::information(this, "Select a recipe", "Select a recipe before changing rule logic.");
            return;
        }
        auto recipe = recipe_rows_[static_cast<std::size_t>(index)];
        recipe.rule_operator = static_cast<inspection::LogicalOperator>(
            logical_operator_selector_->currentData().toInt());
        saveEngineerRecipe(std::move(recipe));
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
    connect(vision_algorithm_selector_, qOverload<int>(&QComboBox::currentIndexChanged),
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
    history_table_->setColumnCount(7);
    history_table_->setHorizontalHeaderLabels({"Date / Time", "Serial", "Recipe", "Version", "Test Result", "Score", "Details"});
    history_table_->horizontalHeader()->setStretchLastSection(true);
    history_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    history_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    history_table_->verticalHeader()->setVisible(false);
    history_layout->addWidget(history_table_, 1);
    pages_->addWidget(history_page);
    pages_->addWidget(makeMessagePage(
        "Diagnostics",
        QString("Application: IndustrialVision\\nQt runtime: %1\\nCamera backend: native libcamera\\nVision runtime: OpenCV HSV, threshold, Canny, morphology, contours, ROI masking")
            .arg(qVersion()),
        pages_));
    auto* administration_page = new QWidget(pages_);
    auto* administration_layout = new QVBoxLayout(administration_page);
    administration_layout->setContentsMargins(0, 0, 0, 0);
    administration_layout->addWidget(makeSectionTitle("User Administration", administration_page));
    auto* admin_warning = new QLabel(
        "Local account directory only. PBKDF2 password hashes are stored; sign-in enforcement and role-gated access are not implemented yet.",
        administration_page);
    admin_warning->setObjectName("subtleMessage");
    admin_warning->setWordWrap(true);
    administration_layout->addWidget(admin_warning);
    users_table_ = new QTableWidget(administration_page);
    users_table_->setObjectName("usersTable");
    users_table_->setColumnCount(3);
    users_table_->setHorizontalHeaderLabels({"Username", "Display name", "Role"});
    users_table_->horizontalHeader()->setStretchLastSection(true);
    users_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    users_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    users_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    users_table_->verticalHeader()->setVisible(false);
    administration_layout->addWidget(users_table_, 1);
    auto* user_actions = new QHBoxLayout();
    auto* add_user_button = new QPushButton("Add User", administration_page);
    add_user_button->setObjectName("addUserButton");
    auto* role_user_button = new QPushButton("Change Role", administration_page);
    role_user_button->setObjectName("changeUserRoleButton");
    auto* remove_user_button = new QPushButton("Remove User", administration_page);
    remove_user_button->setObjectName("removeUserButton");
    user_actions->addWidget(add_user_button);
    user_actions->addWidget(role_user_button);
    user_actions->addWidget(remove_user_button);
    user_actions->addStretch();
    administration_layout->addLayout(user_actions);
    connect(add_user_button, &QPushButton::clicked, this, &MainWindow::addUser);
    connect(role_user_button, &QPushButton::clicked, this, &MainWindow::changeUserRole);
    connect(remove_user_button, &QPushButton::clicked, this, &MainWindow::removeUser);
    pages_->addWidget(administration_page);

    initializeRecipeStorage(database_path);
    refreshRecipes();
    applyIndustrialTheme();
    navigateTo(0);

    camera_capture_ = new camera::CameraManager(this);
    connect(camera_capture_, &camera::CameraManager::frameReady,
            this, [this](const QImage& image, quint64, qint64) {
                latest_camera_image_ = image;
                if (camera_preview_ && !production_frame_frozen_) {
                    camera_preview_->setFrame(image);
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
                camera_status_->setText("CAMERA ERROR  •  " + message);
                camera_status_->setProperty("ready", false);
                camera_status_->style()->unpolish(camera_status_);
                camera_status_->style()->polish(camera_status_);
            });
    if (start_camera) {
        camera::CameraSettings camera_settings;
        QString camera_error;
        if (!camera_capture_->start(camera_settings, &camera_error)) {
            camera_status_->setText("CAMERA UNAVAILABLE  •  " + camera_error);
            camera_status_->setProperty("ready", false);
            camera_status_->style()->unpolish(camera_status_);
            camera_status_->style()->polish(camera_status_);
        }
    } else {
        camera_status_->setText("CAMERA DISABLED  •  UI test mode");
    }
    refreshProductionRecipes();
    refreshUsers();
}

int MainWindow::currentPageIndex() const {
    return pages_ ? pages_->currentIndex() : -1;
}

void MainWindow::navigateTo(int page_index) {
    if (!pages_ || page_index < 0 || page_index >= pages_->count()) {
        return;
    }
    pages_->setCurrentIndex(page_index);
    if (page_index == 0) {
        QTimer::singleShot(0, this, [this] {
            if (barcode_input_) {
                barcode_input_->setFocus(Qt::OtherFocusReason);
            }
        });
    }
    if (page_index == 0) {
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
    QString path = database_path;
    if (path.isEmpty()) {
        const QString data_directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (data_directory.isEmpty() || !QDir().mkpath(data_directory)) {
            recipe_notice_->setText("RECIPE STORAGE UNAVAILABLE  •  Cannot create the application data directory.");
            return;
        }
        path = QDir(data_directory).filePath("industrialvision.sqlite3");
    } else if (path != QStringLiteral(":memory:") &&
               !QDir().mkpath(QFileInfo(path).absolutePath())) {
        recipe_notice_->setText("RECIPE STORAGE UNAVAILABLE  •  Cannot create the database directory.");
        return;
    }
    const QString storage_directory =
        path == QStringLiteral(":memory:")
            ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
            : QFileInfo(path).absolutePath();
    if (!storage_directory.isEmpty()) {
        inspection_image_directory_ = QDir(storage_directory).filePath("inspection-images");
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

void MainWindow::refreshRecipes() {
    if (!recipes_table_) {
        return;
    }

    recipes_table_->setRowCount(0);
    for (std::size_t row = 0; row < recipe_rows_.size(); ++row) {
        const auto& recipe = recipe_rows_[row];
        recipes_table_->insertRow(static_cast<int>(row));
        recipes_table_->setItem(static_cast<int>(row), 0, new QTableWidgetItem(QString::fromStdString(recipe.recipe_id)));
        recipes_table_->setItem(static_cast<int>(row), 1, new QTableWidgetItem(QString::fromStdString(recipe.product_name)));
        recipes_table_->setItem(static_cast<int>(row), 2, new QTableWidgetItem(QString::fromStdString(recipe.product_id)));
        recipes_table_->setItem(static_cast<int>(row), 3, new QTableWidgetItem(QString::fromStdString(recipe.version)));
        recipes_table_->setItem(static_cast<int>(row), 4, new QTableWidgetItem(QString::number(recipe.rules.size())));
    }
    if (engineer_recipe_selector_) {
        const QSignalBlocker blocker(engineer_recipe_selector_);
        const int selected = engineer_recipe_selector_->currentData().toInt();
        engineer_recipe_selector_->clear();
        for (std::size_t i = 0; i < recipe_rows_.size(); ++i) {
            const auto& recipe = recipe_rows_[i];
            const QString label = QString("%1  •  %2  •  v%3")
                .arg(QString::fromStdString(recipe.recipe_id),
                     QString::fromStdString(recipe.product_name),
                     QString::fromStdString(recipe.version));
            engineer_recipe_selector_->addItem(label, static_cast<int>(i));
        }
        if (!recipe_rows_.empty()) {
            const int index = selected >= 0 && selected < engineer_recipe_selector_->count()
                                  ? engineer_recipe_selector_->findData(selected)
                                  : engineer_recipe_selector_->count() - 1;
            engineer_recipe_selector_->setCurrentIndex(index >= 0 ? index : engineer_recipe_selector_->count() - 1);
        }
    }
    refreshEngineerRecipes();
    refreshProductionRecipes();
}

void MainWindow::refreshProductionRecipes() {
    if (!production_recipe_selector_) {
        return;
    }
    QString previous;
    const int previous_index = production_recipe_selector_->currentData().toInt();
    if (previous_index >= 0 && static_cast<std::size_t>(previous_index) < recipe_rows_.size()) {
        const auto& recipe = recipe_rows_[static_cast<std::size_t>(previous_index)];
        previous = QString::fromStdString(recipe.recipe_id + "@" + recipe.version);
    }
    const QSignalBlocker blocker(production_recipe_selector_);
    production_recipe_selector_->clear();
    for (std::size_t i = 0; i < recipe_rows_.size(); ++i) {
        const auto& recipe = recipe_rows_[i];
        const QString label = QString("%1  •  v%2  •  %3 rules")
            .arg(QString::fromStdString(recipe.recipe_id),
                 QString::fromStdString(recipe.version))
            .arg(recipe.rules.size());
        production_recipe_selector_->addItem(label, static_cast<int>(i));
    }
    if (!recipe_rows_.empty()) {
        int index = -1;
        if (!previous.isEmpty()) {
            for (int i = 0; i < production_recipe_selector_->count(); ++i) {
                const int recipe_index = production_recipe_selector_->itemData(i).toInt();
                const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
                const QString identity = QString::fromStdString(recipe.recipe_id + "@" + recipe.version);
                if (identity == previous) {
                    index = i;
                    break;
                }
            }
        }
        if (index < 0) {
            index = production_recipe_selector_->count() - 1;
        }
        production_recipe_selector_->setCurrentIndex(index);
    }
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
        history_table_->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(record.barcode)));
        history_table_->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(record.recipe_id)));
        history_table_->setItem(row, 3, centeredItem(QString::fromStdString(record.recipe_version)));
        history_table_->setItem(row, 4, centeredItem(QString::fromStdString(record.status)));
        history_table_->setItem(row, 5, centeredItem(QString::number(record.score, 'f', 0)));
        history_table_->setItem(row, 6, new QTableWidgetItem(QString::fromStdString(record.notes)));
    }
}

void MainWindow::refreshEngineerRecipes() {
    if (!engineer_recipe_selector_ || !rules_table_) {
        return;
    }
    const int recipe_index = engineer_recipe_selector_->currentData().toInt();
    rules_table_->setRowCount(0);
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        refreshObjectDefinitions();
        if (logical_operator_selector_) {
            logical_operator_selector_->setEnabled(false);
        }
        return;
    }
    const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    applyPipelineConfig(pipelineConfigForRecipe(recipe));
    roi_visible_->setChecked(recipeParameter(recipe, "vision.roi.visible", 1) != 0);
    refreshObjectDefinitions();
    if (logical_operator_selector_) {
        const QSignalBlocker blocker(logical_operator_selector_);
        const int operator_index = logical_operator_selector_->findData(static_cast<int>(recipe.rule_operator));
        logical_operator_selector_->setCurrentIndex(operator_index >= 0 ? operator_index : 0);
        logical_operator_selector_->setEnabled(true);
    }
    for (std::size_t i = 0; i < recipe.rules.size(); ++i) {
        const auto& rule = recipe.rules[i];
        const int row = static_cast<int>(i);
        rules_table_->insertRow(row);
        rules_table_->setItem(row, 0, new QTableWidgetItem(measurementDescription(rule.metric)));
        rules_table_->setItem(row, 1, centeredItem(QString::fromStdString(rule.comparator)));
        rules_table_->setItem(row, 2, centeredItem(QString::number(rule.value, 'g', 8)));
        rules_table_->setItem(row, 3, centeredItem(QString::number(rule.tolerance, 'g', 8)));
        rules_table_->setItem(row, 4, centeredItem(rule.required ? "Yes" : "No"));
        rules_table_->setItem(row, 5, centeredItem("Not tested"));
    }
    scheduleVisionUpdate();
}

void MainWindow::refreshObjectDefinitions() {
    if (!object_profiles_table_ || !named_regions_table_) {
        return;
    }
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
        object_profiles_table_->setItem(
            row, 4, centeredItem(!has_vision_result_ || latest_vision_recipe_identity_ != identity ||
                                         count == latest_vision_result_.measurements.end()
                                     ? "—" : QString::number(static_cast<int>(count->second))));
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
    const int recipe_index = engineer_recipe_selector_ ? engineer_recipe_selector_->currentData().toInt() : -1;
    if (recipe_index >= 0 && static_cast<std::size_t>(recipe_index) < recipe_rows_.size()) {
        const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
        config.object_profiles = recipe.object_profiles;
        config.named_regions = recipe.named_regions;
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
        static_cast<std::size_t>(row) >= latest_vision_result_.blobs.size()) {
        return;
    }
    const auto& blob = latest_vision_result_.blobs[static_cast<std::size_t>(row)];
    selected_vision_blob_ = blob;
    has_selected_vision_blob_ = true;
    cv::Mat overlay = latest_vision_display_.empty()
                          ? latest_vision_result_.overlay.clone()
                          : latest_vision_display_.clone();
    cv::rectangle(overlay, cv::Rect(blob.x, blob.y, blob.width, blob.height),
                  cv::Scalar(40, 100, 255), 4);
    vision_preview_->setImage(bgrToImage(overlay));
}

void MainWindow::selectVisionObjectAt(const QPoint& image_position) {
    if (!has_vision_result_ || !objects_table_) {
        return;
    }
    int selected_row = -1;
    double smallest_area = std::numeric_limits<double>::max();
    for (std::size_t i = 0; i < latest_vision_result_.blobs.size(); ++i) {
        const auto& blob = latest_vision_result_.blobs[i];
        if (cv::Rect(blob.x, blob.y, blob.width, blob.height)
                .contains(cv::Point(image_position.x(), image_position.y())) &&
            blob.area < smallest_area) {
            smallest_area = blob.area;
            selected_row = static_cast<int>(i);
        }
    }
    if (selected_row < 0) {
        return;
    }
    objects_table_->selectRow(selected_row);
    selectVisionObject();
}

void MainWindow::useSelectedObjectAsRoi() {
    const int row = objects_table_ ? objects_table_->currentRow() : -1;
    if (!has_vision_result_ || row < 0 ||
        static_cast<std::size_t>(row) >= latest_vision_result_.blobs.size()) {
        QMessageBox::information(this, "Select an object", "Analyze an image and select a detected object first.");
        return;
    }
    const auto& object = latest_vision_result_.blobs[static_cast<std::size_t>(row)];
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
        static_cast<std::size_t>(row) >= latest_vision_result_.blobs.size()) {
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
                            latest_vision_result_.blobs[static_cast<std::size_t>(row)], true);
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
    if (logical_operator_selector_) {
        recipe.rule_operator = static_cast<inspection::LogicalOperator>(
            logical_operator_selector_->currentData().toInt());
        if (recipe.rule_operator == inspection::LogicalOperator::Not) {
            recipe.rule_operator = inspection::LogicalOperator::And;
        }
    }
    saveEngineerRecipe(std::move(recipe));
}

void MainWindow::saveEngineerRecipe(inspection::RecipeVersion recipe) {
    if (!recipe_repository_ || !database_) {
        QMessageBox::critical(this, "Recipe storage unavailable", recipe_notice_->text());
        return;
    }
    if (recipe.rule_operator == inspection::LogicalOperator::Not && recipe.rules.size() != 1) {
        QMessageBox::warning(this, "Invalid rule logic", "NOT logic requires exactly one rule.");
        return;
    }
    storePipelineConfig(recipe);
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
        refreshRecipes();
        engineer_recipe_selector_->setCurrentIndex(engineer_recipe_selector_->findData(
            static_cast<int>(recipe_rows_.size() - 1)));
        production_recipe_selector_->setCurrentIndex(production_recipe_selector_->findData(
            static_cast<int>(recipe_rows_.size() - 1)));
    } catch (const std::exception& error) {
        QMessageBox::critical(this, "Recipe save failed", QString::fromUtf8(error.what()));
    }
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
    if (logical_operator_selector_) {
        recipe.rule_operator = static_cast<inspection::LogicalOperator>(
            logical_operator_selector_->currentData().toInt());
        if (recipe.rule_operator == inspection::LogicalOperator::Not &&
            recipe.rules.size() > 1) {
            recipe.rule_operator = inspection::LogicalOperator::And;
        }
    }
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
    auto& rule = recipe.rules[static_cast<std::size_t>(rule_index)];
    if (!showRuleDialog(this, "Edit Inspection Rule", rule,
                        recipe_rows_[static_cast<std::size_t>(recipe_index)])) {
        return;
    }
    recipe.rule_operator = static_cast<inspection::LogicalOperator>(
        logical_operator_selector_->currentData().toInt());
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
    recipe.rules.erase(recipe.rules.begin() + rule_index);
    recipe.rule_operator = static_cast<inspection::LogicalOperator>(
        logical_operator_selector_->currentData().toInt());
    if (recipe.rule_operator == inspection::LogicalOperator::Not &&
        recipe.rules.size() != 1) {
        recipe.rule_operator = inspection::LogicalOperator::And;
    }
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
        latest_vision_result_ = result;
        has_vision_result_ = true;
        has_selected_vision_blob_ = tracked_selection >= 0;
        if (has_selected_vision_blob_) {
            selected_vision_blob_ = result.blobs[static_cast<std::size_t>(tracked_selection)];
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
            for (std::size_t i = 0; i < result.blobs.size(); ++i) {
                const auto& blob = result.blobs[i];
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
            if (tracked_selection >= 0) {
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
            drawRoiOverlay(display, {roi_x_->value(), roi_y_->value(),
                                     roi_width_->value(), roi_height_->value(), true});
        }
        latest_vision_display_ = display.clone();
        if (has_selected_vision_blob_) {
            const auto& blob = selected_vision_blob_;
            cv::rectangle(display, cv::Rect(blob.x, blob.y, blob.width, blob.height),
                          cv::Scalar(40, 100, 255), 4);
        }
        vision_preview_->setImage(bgrToImage(display));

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
            const auto logic = static_cast<inspection::LogicalOperator>(
                logical_operator_selector_->currentData().toInt());
            inspection::RuleSet rules{logic, recipe.rules};
            const auto evaluations = rules.evaluateEach(result.measurements);
            const bool passed = rules.evaluate(result.measurements);
            summary += QString("  •  Recipe rules: %1")
                           .arg(passed ? QStringLiteral("PASS") : QStringLiteral("FAIL"));
            for (std::size_t i = 0; i < evaluations.size() &&
                                    i < static_cast<std::size_t>(rules_table_->rowCount()); ++i) {
                const auto& rule = recipe.rules[i];
                const auto measurement = result.measurements.find(rule.metric);
                QString status = evaluations[i] ? "PASS" : "FAIL";
                if (measurement != result.measurements.end()) {
                    status += QString("  •  actual %1 %2 target (±%3)")
                                  .arg(measurement->second, 0, 'f', 3)
                                  .arg(QString::fromStdString(rule.comparator))
                                  .arg(rule.value, 0, 'f', 3);
                } else if (!rule.required) {
                    status = "SKIPPED  •  optional metric unavailable";
                } else {
                    status += "  •  metric unavailable";
                }
                rules_table_->item(static_cast<int>(i), 5)->setText(status);
            }
        } else {
            summary += "  •  Select a recipe to evaluate its rules";
        }
        vision_result_->setText(summary);
    } catch (const std::exception& error) {
        vision_result_->setText(QString("Vision test error: %1").arg(QString::fromUtf8(error.what())));
    }
}

void MainWindow::runProductionInspection() {
    const QString barcode = barcode_input_->text().trimmed();
    if (barcode.isEmpty()) {
        production_result_->setText("SCAN REQUIRED  •  Scan or enter a serial number before running the test.");
        barcode_input_->setFocus();
        return;
    }
    const int recipe_index = production_recipe_selector_->currentData().toInt();
    if (recipe_index < 0 || static_cast<std::size_t>(recipe_index) >= recipe_rows_.size()) {
        production_result_->setText("RECIPE REQUIRED  •  Create a recipe and inspection rules in Engineer Lab.");
        return;
    }
    if (latest_camera_image_.isNull()) {
        production_result_->setText("IMAGE REQUIRED  •  Start the camera or load a test image in Engineer Lab.");
        return;
    }
    if (!result_repository_) {
        production_result_->setText("HISTORY STORAGE UNAVAILABLE  •  Cannot safely record this test run.");
        return;
    }

    const auto& recipe = recipe_rows_[static_cast<std::size_t>(recipe_index)];
    try {
        const cv::Mat bgr = camera::OpenCvFrameConverter::toBgr(
            latest_camera_image_.convertToFormat(QImage::Format_RGB888));
        const vision::PipelineConfig config = pipelineConfigForRecipe(recipe);
        const vision::VisionPipeline pipeline;
        const auto result = pipeline.process(bgr, config);
        if (result.diagnostic != "ok") {
            production_result_->setText(
                QString("TEST ERROR  •  %1").arg(QString::fromStdString(result.diagnostic)));
            return;
        }

        const inspection::RuleSet rules{recipe.rule_operator, recipe.rules};
        const auto each_rule = rules.evaluateEach(result.measurements);
        const bool passed = rules.evaluate(result.measurements);
        const std::size_t passed_rules = static_cast<std::size_t>(
            std::count(each_rule.begin(), each_rule.end(), true));
        const double score = each_rule.empty()
                                 ? 0.0
                                 : recipe.rule_operator == inspection::LogicalOperator::Not
                                       ? (passed ? 100.0 : 0.0)
                                       : 100.0 * static_cast<double>(passed_rules) /
                                             static_cast<double>(each_rule.size());
        const QString test_status = passed ? "TEST PASS" : "TEST FAIL";
        const QString timestamp = QDateTime::currentDateTime().toString(Qt::ISODate);
        QImage annotated = addInspectionOverlay(
            bgrToImage(result.overlay), barcode,
            timestamp + "  •  " + QString::fromStdString(recipe.recipe_id) +
                " v" + QString::fromStdString(recipe.version),
            "ENGINEERING TEST  •  " + test_status);
        if (recipeParameter(recipe, "vision.roi.visible", 1) != 0 && !config.rois.empty()) {
            drawRoiOverlay(annotated, config.rois.front());
        }

        if (inspection_image_directory_.isEmpty()) {
            production_result_->setText("IMAGE SAVE FAILED  •  The image storage directory is unavailable.");
            return;
        }
        if (!QDir().mkpath(inspection_image_directory_)) {
            production_result_->setText(
                QString("IMAGE SAVE FAILED  •  Cannot create image folder: %1")
                    .arg(inspection_image_directory_));
            return;
        }
        const std::string inspection_id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
        const QString image_path = QDir(inspection_image_directory_).filePath(
            QString("inspection_%1.png").arg(QString::fromStdString(inspection_id)));
        if (!annotated.save(image_path, "PNG")) {
            production_result_->setText(
                QString("IMAGE SAVE FAILED  •  Could not save the inspection image to %1").arg(image_path));
            return;
        }

        QString notes = QString("Engineering test only; not production-qualified. Tool=%1; contours=%2; rules=%3/%4")
                            .arg(QString::fromStdString(result.algorithm))
                            .arg(result.blobs.size())
                            .arg(passed_rules)
                            .arg(each_rule.size());
        notes += QString("; image=%1").arg(image_path);
        if (recipe.rules.empty()) {
            notes += "; no rules configured";
        }
        for (const auto& profile : recipe.object_profiles) {
            const auto count = result.measurements.find("object|" + profile.name + "|count");
            notes += QString("; %1=%2").arg(QString::fromStdString(profile.name))
                          .arg(count == result.measurements.end()
                                   ? QStringLiteral("unavailable")
                                   : QString::number(static_cast<int>(count->second)));
        }
        for (std::size_t i = 0; i < recipe.rules.size(); ++i) {
            const auto& rule = recipe.rules[i];
            const auto measurement = result.measurements.find(rule.metric);
            notes += QString("; [%1] %2 %3 %4 ±%5; actual %6")
                         .arg(each_rule[i] ? "PASS" : "FAIL",
                              measurementDescription(rule.metric),
                              QString::fromStdString(rule.comparator))
                         .arg(rule.value, 0, 'g', 8)
                         .arg(rule.tolerance, 0, 'g', 8)
                         .arg(measurement == result.measurements.end()
                                  ? QStringLiteral("missing")
                                  : QString::number(measurement->second, 'g', 8));
        }
        if (!result_repository_->createResult(
                inspection_id, recipe.recipe_id, recipe.product_id, recipe.product_name,
                passed, score, passed ? "TEST_PASS" : "TEST_FAIL", notes.toStdString(),
                barcode.toStdString(), recipe.version)) {
            production_result_->setText(
                QString("HISTORY WRITE FAILED  •  %1\nImage saved: %2")
                    .arg(QString::fromStdString(database_->lastError()), image_path));
            return;
        }

        inspected_camera_image_ = annotated;
        production_frame_frozen_ = true;
        camera_preview_->setFrame(inspected_camera_image_);
        production_result_->setText(
            QString("%1  •  %2  •  %3 objects  •  %4 rules passed\nImage saved: %5")
                .arg(test_status, barcode)
                .arg(result.blobs.size())
                .arg(passed_rules)
                .arg(image_path));
        refreshHistory();
        barcode_input_->clear();
        barcode_input_->setFocus();
    } catch (const std::exception& error) {
        production_result_->setText(QString("TEST ERROR  •  %1").arg(QString::fromUtf8(error.what())));
    }
}

void MainWindow::resumeLivePreview() {
    production_frame_frozen_ = false;
    if (!latest_camera_image_.isNull()) {
        camera_preview_->setFrame(latest_camera_image_);
    }
    production_result_->setText(
        "Engineering test mode only — no production acceptance decision is made.");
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
        users_table_->setItem(row, 2, centeredItem(QString::fromStdString(users[i].role)));
    }
}

void MainWindow::addUser() {
    if (!user_repository_) {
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
    username->setObjectName("newUsername");
    display_name->setObjectName("newDisplayName");
    role->setObjectName("newUserRole");
    password->setObjectName("newUserPassword");
    role->addItems({"Operator", "Engineer", "Administrator"});
    password->setEchoMode(QLineEdit::Password);
    password->setPlaceholderText("At least 12 characters");
    form->addRow("Username", username);
    form->addRow("Display name", display_name);
    form->addRow("Role", role);
    form->addRow("Initial password (12+ characters)", password);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (username->text().trimmed().isEmpty() || display_name->text().trimmed().isEmpty() ||
        password->text().size() < 12) {
        QMessageBox::warning(this, "Invalid user", "Username, display name, and a 12-character password are required.");
        return;
    }
    const QString hash = hashPassword(password->text());
    if (!user_repository_->createUser(username->text().trimmed().toStdString(),
                                      display_name->text().trimmed().toStdString(),
                                      role->currentText().toStdString(), hash.toStdString())) {
        QMessageBox::critical(this, "User creation failed", QString::fromStdString(database_->lastError()));
        return;
    }
    refreshUsers();
}

void MainWindow::changeUserRole() {
    if (!user_repository_) {
        return;
    }
    const int row = users_table_->currentRow();
    if (row < 0) {
        QMessageBox::information(this, "Select a user", "Select a user row first.");
        return;
    }
    const QString username = users_table_->item(row, 0)->text();
    const QString current_role = users_table_->item(row, 2)->text();
    QDialog dialog(this);
    dialog.setWindowTitle("Change User Role");
    dialog.setObjectName("changeUserRoleDialog");
    auto* form = new QFormLayout(&dialog);
    auto* role = new QComboBox(&dialog);
    role->addItems({"Operator", "Engineer", "Administrator"});
    role->setCurrentText(current_role);
    form->addRow("Role for " + username, role);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || role->currentText() == current_role) {
        return;
    }
    if (current_role == "Administrator" && role->currentText() != "Administrator" &&
        database_->queryCount("SELECT COUNT(*) FROM users WHERE role = 'Administrator'") <= 1) {
        QMessageBox::warning(this, "Role change blocked", "At least one Administrator account must remain.");
        return;
    }
    if (!user_repository_->updateRole(username.toStdString(), role->currentText().toStdString())) {
        QMessageBox::critical(this, "Role update failed", QString::fromStdString(database_->lastError()));
        return;
    }
    refreshUsers();
}

void MainWindow::removeUser() {
    if (!user_repository_) {
        return;
    }
    const int row = users_table_->currentRow();
    if (row < 0) {
        QMessageBox::information(this, "Select a user", "Select a user row first.");
        return;
    }
    const QString username = users_table_->item(row, 0)->text();
    if (users_table_->item(row, 2)->text() == "Administrator" &&
        database_->queryCount("SELECT COUNT(*) FROM users WHERE role = 'Administrator'") <= 1) {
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

    inspection::RecipeVersion recipe;
    recipe.product_id = product_id->text().trimmed().toStdString();
    recipe.product_name = product_name->text().trimmed().toStdString();
    recipe.recipe_id = recipe_id->text().trimmed().toStdString();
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
    const int row = recipes_table_ ? recipes_table_->currentRow() : -1;
    if (row < 0 || static_cast<std::size_t>(row) >= recipe_rows_.size()) {
        QMessageBox::information(this, "Select a recipe", "Select a recipe row to delete from the active library.");
        return;
    }
    if (!recipe_repository_ || !database_) {
        QMessageBox::critical(this, "Recipe storage unavailable", recipe_notice_->text());
        return;
    }

    const std::string recipe_id = recipe_rows_[static_cast<std::size_t>(row)].recipe_id;
    QMessageBox confirmation(QMessageBox::Warning,
                             "Delete Recipe",
                             QString("Hide recipe '%1' and all its versions from the active library? "
                                     "Saved inspection history and recipe versions will be retained.")
                                 .arg(QString::fromStdString(recipe_id)),
                             QMessageBox::Yes | QMessageBox::Cancel,
                             this);
    confirmation.setObjectName("archiveRecipeConfirmation");
    confirmation.setDefaultButton(QMessageBox::Cancel);
    if (confirmation.exec() != QMessageBox::Yes) {
        return;
    }
    if (!recipe_repository_->archiveRecipe(recipe_id)) {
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
        QString("Recipe %1 and its versions are hidden from active lists; saved history is retained.")
            .arg(QString::fromStdString(recipe_id)));
}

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
        QTableWidget { background: #141f27; alternate-background-color: #192630; color: #e7edf2; border: 1px solid #2b3c47; gridline-color: #2b3c47; selection-background-color: #28523f; }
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

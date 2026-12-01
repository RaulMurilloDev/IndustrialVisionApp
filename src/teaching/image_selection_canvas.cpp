#include "industrialvision/ui/image_selection_canvas.hpp"

#include <algorithm>
#include <cmath>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

namespace industrialvision::ui {

namespace {
constexpr double kHandleTolerancePx = 8.0;
constexpr double kHandleSizePx = 8.0;
}  // namespace

ImageSelectionCanvas::ImageSelectionCanvas(QWidget* parent)
    : QWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(360, 220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

teaching::ImageViewTransform ImageSelectionCanvas::viewTransform() const {
    const QSizeF view_size(image_.width() / zoom_, image_.height() / zoom_);
    return teaching::ImageViewTransform(QSizeF(size()), image_.size(), QRectF(view_origin_, view_size));
}

void ImageSelectionCanvas::setImage(const QImage& image) {
    image_ = image;
    zoom_ = 1.0;
    view_origin_ = {};
    pan_drag_button_ = Qt::NoButton;
    updateCursor();
    drag_mode_ = DragMode::None;
    markers_.clear();
    setSelection(QRect());
    update();
}

void ImageSelectionCanvas::setTeachMode(bool enabled) {
    if (teach_mode_ == enabled) {
        return;
    }
    teach_mode_ = enabled;
    drag_mode_ = DragMode::None;
    updateCursor();
    if (enabled) {
        markers_.clear();
    } else {
        setSelection(QRect());
    }
    update();
}

void ImageSelectionCanvas::clearSelection() {
    drag_mode_ = DragMode::None;
    setSelection(QRect());
}

void ImageSelectionCanvas::setSelectionRect(const QRect& selection) {
    drag_mode_ = DragMode::None;
    setSelection(selection.intersected(QRect(QPoint(0, 0), image_.size())));
}

void ImageSelectionCanvas::setMarkers(std::vector<Marker> markers) {
    markers_ = std::move(markers);
    update();
}

void ImageSelectionCanvas::clearMarkers() {
    markers_.clear();
    update();
}

void ImageSelectionCanvas::setMarkerAppearance(MarkerAppearance appearance) {
    marker_appearance_ = appearance;
    update();
}

void ImageSelectionCanvas::setNavigationEnabled(bool enabled) {
    navigation_enabled_ = enabled;
    if (!enabled) {
        setPanMode(false);
        fitImage();
    }
}

void ImageSelectionCanvas::setPanMode(bool enabled) {
    pan_mode_ = navigation_enabled_ && enabled;
    pan_drag_button_ = Qt::NoButton;
    drag_mode_ = DragMode::None;
    updateCursor();
}

void ImageSelectionCanvas::updateCursor() {
    setCursor(pan_drag_button_ != Qt::NoButton ? Qt::ClosedHandCursor
                      : pan_mode_ ? Qt::OpenHandCursor
                                  : teach_mode_ ? Qt::CrossCursor : Qt::ArrowCursor);
}

void ImageSelectionCanvas::setZoom(double zoom, const QPointF& anchor) {
    if (!navigation_enabled_ || image_.isNull()) {
        return;
    }
    const auto old_transform = viewTransform();
    if (!old_transform.isValid()) {
        return;
    }
    const QPointF image_anchor = old_transform.toImagePoint(anchor, true);
    const QRectF old_view = old_transform.viewRect();
    const QPointF fraction((image_anchor.x() - old_view.x()) / old_view.width(),
                           (image_anchor.y() - old_view.y()) / old_view.height());
    zoom_ = std::clamp(zoom, 1.0, 16.0);
    const QSizeF view_size(image_.width() / zoom_, image_.height() / zoom_);
    view_origin_ = QPointF(
        std::clamp(image_anchor.x() - fraction.x() * view_size.width(), 0.0,
                   image_.width() - view_size.width()),
        std::clamp(image_anchor.y() - fraction.y() * view_size.height(), 0.0,
                   image_.height() - view_size.height()));
    update();
}

void ImageSelectionCanvas::zoomIn() {
    setZoom(zoom_ * 1.25, rect().center());
}

void ImageSelectionCanvas::zoomOut() {
    setZoom(zoom_ / 1.25, rect().center());
}

void ImageSelectionCanvas::fitImage() {
    zoom_ = 1.0;
    view_origin_ = {};
    update();
}

void ImageSelectionCanvas::setSelection(const QRect& selection) {
    if (selection_ == selection) {
        return;
    }
    selection_ = selection;
    update();
    emit selectionChanged(selection_);
}

int ImageSelectionCanvas::hitTestEdges(const QPointF& widget_point) const {
    const QRectF box = viewTransform().toWidgetRect(selection_);
    if (!box.adjusted(-kHandleTolerancePx, -kHandleTolerancePx, kHandleTolerancePx, kHandleTolerancePx)
             .contains(widget_point)) {
        return 0;
    }
    int edges = 0;
    const auto near_edge = [](double value, double edge) { return std::abs(value - edge) <= kHandleTolerancePx; };
    if (near_edge(widget_point.x(), box.left()) &&
        (!near_edge(widget_point.x(), box.right()) ||
         std::abs(widget_point.x() - box.left()) <= std::abs(widget_point.x() - box.right()))) {
        edges |= EdgeLeft;
    } else if (near_edge(widget_point.x(), box.right())) {
        edges |= EdgeRight;
    }
    if (near_edge(widget_point.y(), box.top()) &&
        (!near_edge(widget_point.y(), box.bottom()) ||
         std::abs(widget_point.y() - box.top()) <= std::abs(widget_point.y() - box.bottom()))) {
        edges |= EdgeTop;
    } else if (near_edge(widget_point.y(), box.bottom())) {
        edges |= EdgeBottom;
    }
    return edges;
}

void ImageSelectionCanvas::mousePressEvent(QMouseEvent* event) {
    if (pan_drag_button_ != Qt::NoButton) {
        event->accept();
        return;
    }
    const bool pan_requested = event->button() == Qt::MiddleButton ||
                               (pan_mode_ && event->button() == Qt::LeftButton);
    if (navigation_enabled_ && pan_requested &&
        !image_.isNull() && viewTransform().displayContains(event->position())) {
        pan_drag_button_ = event->button();
        drag_mode_ = DragMode::None;
        pan_anchor_ = event->position();
        pan_start_view_ = viewTransform().viewRect();
        updateCursor();
        event->accept();
        return;
    }
    if (pan_mode_) {
        QWidget::mousePressEvent(event);
        return;
    }
    if (point_input_enabled_ && event->button() == Qt::LeftButton && !image_.isNull()) {
        const auto transform = viewTransform();
        if (transform.displayContains(event->position())) {
            const QPointF point = transform.toImagePoint(event->position(), true);
            emit imagePointClicked(QPoint(std::clamp(static_cast<int>(point.x()), 0, image_.width() - 1),
                                         std::clamp(static_cast<int>(point.y()), 0, image_.height() - 1)));
            event->accept();
            return;
        }
    }
    if (event->button() != Qt::LeftButton || !teach_mode_ || image_.isNull()) {
        QWidget::mousePressEvent(event);
        return;
    }
    setFocus();
    const teaching::ImageViewTransform transform = viewTransform();
    const QPointF point = event->position();
    if (!transform.displayContains(point)) {
        return;
    }
    drag_anchor_ = transform.toImagePoint(point, true);
    drag_start_selection_ = selection_;
    drag_edges_ = selection_.isEmpty() ? 0 : hitTestEdges(point);
    if (drag_edges_ != 0) {
        drag_mode_ = DragMode::Resize;
    } else if (!selection_.isEmpty() && transform.toWidgetRect(selection_).contains(point)) {
        drag_mode_ = DragMode::Move;
    } else {
        drag_mode_ = DragMode::Create;
    }
    event->accept();
}

void ImageSelectionCanvas::updateDrag(const QPointF& widget_point) {
    const teaching::ImageViewTransform transform = viewTransform();
    const QPointF current = transform.toImagePoint(widget_point, true);
    const int width = image_.width();
    const int height = image_.height();
    switch (drag_mode_) {
    case DragMode::Create:
        setSelection(teaching::roiFromImagePoints(drag_anchor_, current, image_.size()));
        break;
    case DragMode::Move: {
        const int dx = static_cast<int>(std::lround(current.x() - drag_anchor_.x()));
        const int dy = static_cast<int>(std::lround(current.y() - drag_anchor_.y()));
        QRect moved = drag_start_selection_.translated(dx, dy);
        moved.moveTo(std::clamp(moved.x(), 0, width - moved.width()),
                     std::clamp(moved.y(), 0, height - moved.height()));
        setSelection(moved);
        break;
    }
    case DragMode::Resize: {
        int left = drag_start_selection_.left();
        int top = drag_start_selection_.top();
        int right = left + drag_start_selection_.width();
        int bottom = top + drag_start_selection_.height();
        const int x = static_cast<int>(std::lround(current.x()));
        const int y = static_cast<int>(std::lround(current.y()));
        if (drag_edges_ & EdgeLeft) {
            left = std::min(x, right - 1);
        }
        if (drag_edges_ & EdgeRight) {
            right = std::max(x, left + 1);
        }
        if (drag_edges_ & EdgeTop) {
            top = std::min(y, bottom - 1);
        }
        if (drag_edges_ & EdgeBottom) {
            bottom = std::max(y, top + 1);
        }
        setSelection(QRect(left, top, right - left, bottom - top));
        break;
    }
    case DragMode::None:
        break;
    }
}

void ImageSelectionCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (pan_drag_button_ != Qt::NoButton) {
        const double scale = viewTransform().scale();
        const QPointF delta = (event->position() - pan_anchor_) / scale;
        view_origin_ = QPointF(
            std::clamp(pan_start_view_.x() - delta.x(), 0.0,
                       image_.width() - pan_start_view_.width()),
            std::clamp(pan_start_view_.y() - delta.y(), 0.0,
                       image_.height() - pan_start_view_.height()));
        update();
        event->accept();
        return;
    }
    if (drag_mode_ == DragMode::None) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    updateDrag(event->position());
    event->accept();
}

void ImageSelectionCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == pan_drag_button_) {
        pan_drag_button_ = Qt::NoButton;
        updateCursor();
        event->accept();
        return;
    }
    if (drag_mode_ == DragMode::None || event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    updateDrag(event->position());
    drag_mode_ = DragMode::None;
    event->accept();
}

void ImageSelectionCanvas::wheelEvent(QWheelEvent* event) {
    if (navigation_enabled_ && (event->modifiers() & Qt::ControlModifier) &&
        !image_.isNull() && event->angleDelta().y() != 0) {
        setZoom(zoom_ * std::pow(1.25, event->angleDelta().y() / 120.0), event->position());
        event->accept();
        return;
    }
    QWidget::wheelEvent(event);
}

void ImageSelectionCanvas::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && teach_mode_) {
        clearSelection();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void ImageSelectionCanvas::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), QColor(QStringLiteral("#10151c")));
    if (image_.isNull()) {
        painter.setPen(QColor(QStringLiteral("#8fa3b8")));
        painter.drawText(rect(), Qt::AlignCenter,
                         tr("Freeze a camera frame or open an image to begin."));
        return;
    }
    const teaching::ImageViewTransform transform = viewTransform();
    if (!transform.isValid()) {
        return;
    }
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(transform.displayRect(), image_, transform.viewRect());

    painter.setClipRect(transform.displayRect());
    painter.setRenderHint(QPainter::Antialiasing, false);
    QFont marker_font = painter.font();
    marker_font.setPixelSize(marker_appearance_.label_pixels);
    painter.setFont(marker_font);
    for (const Marker& marker : markers_) {
        QPen pen(marker.color, marker_appearance_.stroke_pixels);
        pen.setStyle(marker.dashed ? Qt::DashLine : Qt::SolidLine);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        const QRectF box = transform.toWidgetRect(marker.rect);
        if (!marker.corners.empty()) {
            QPolygonF polygon;
            for (const QPointF& corner : marker.corners) {
                polygon << transform.toWidgetPoint(corner);
            }
            if (marker.filled) {
                QColor fill = marker.color;
                fill.setAlpha(55);
                painter.setBrush(fill);
            }
            if (polygon.size() >= 3) {
                painter.drawPolygon(polygon);
            } else if (polygon.size() == 2) {
                painter.drawPolyline(polygon);
            } else {
                painter.drawEllipse(polygon.front(), 3, 3);
            }
        } else {
            painter.drawRect(box);
        }
        if (!marker.label.isEmpty()) {
            const QFontMetrics metrics(painter.font());
            const QRectF label_box(box.left(),
                                   std::max(transform.displayRect().top(), box.top() - metrics.height() - 4),
                                   metrics.horizontalAdvance(marker.label) + 10, metrics.height() + 4);
            painter.fillRect(label_box, marker.color);
            painter.setPen(Qt::black);
            painter.drawText(label_box, Qt::AlignCenter, marker.label);
        }
    }

    if (teach_mode_ && !selection_.isEmpty()) {
        const QRectF box = transform.toWidgetRect(selection_);
        painter.setPen(QPen(QColor(QStringLiteral("#00e5ff")), 2));
        painter.setBrush(QColor(0, 229, 255, 40));
        painter.drawRect(box);
        painter.setBrush(QColor(QStringLiteral("#00e5ff")));
        painter.setPen(Qt::NoPen);
        const QPointF centers[] = {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight(),
                                   QPointF(box.center().x(), box.top()), QPointF(box.center().x(), box.bottom()),
                                   QPointF(box.left(), box.center().y()), QPointF(box.right(), box.center().y())};
        for (const QPointF& center : centers) {
            painter.drawRect(QRectF(center.x() - kHandleSizePx / 2, center.y() - kHandleSizePx / 2,
                                    kHandleSizePx, kHandleSizePx));
        }
    }
}

}  // namespace industrialvision::ui

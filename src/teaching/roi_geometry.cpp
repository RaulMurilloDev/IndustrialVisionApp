#include "industrialvision/teaching/roi_geometry.hpp"

#include <algorithm>
#include <cmath>

namespace industrialvision::teaching {

ImageViewTransform::ImageViewTransform(QSizeF widget_size, QSize image_size, QRectF view_rect) {
    const QRectF full(QPointF(0.0, 0.0), QSizeF(image_size));
    view_rect_ = view_rect.isEmpty() ? full : view_rect.intersected(full);
    if (widget_size.width() <= 0.0 || widget_size.height() <= 0.0 ||
        image_size.isEmpty() || view_rect_.isEmpty()) {
        return;
    }
    scale_ = std::min(widget_size.width() / view_rect_.width(),
                      widget_size.height() / view_rect_.height());
    const QSizeF shown(view_rect_.width() * scale_, view_rect_.height() * scale_);
    display_rect_ = QRectF(QPointF((widget_size.width() - shown.width()) / 2.0,
                                   (widget_size.height() - shown.height()) / 2.0),
                           shown);
    valid_ = true;
}

bool ImageViewTransform::displayContains(QPointF widget_point) const {
    return valid_ && display_rect_.contains(widget_point);
}

QPointF ImageViewTransform::toImagePoint(QPointF widget_point, bool clamp) const {
    if (!valid_) {
        return {};
    }
    QPointF point(view_rect_.x() + (widget_point.x() - display_rect_.x()) / scale_,
                  view_rect_.y() + (widget_point.y() - display_rect_.y()) / scale_);
    if (clamp) {
        point.setX(std::clamp(point.x(), view_rect_.left(), view_rect_.right()));
        point.setY(std::clamp(point.y(), view_rect_.top(), view_rect_.bottom()));
    }
    return point;
}

QPointF ImageViewTransform::toWidgetPoint(QPointF image_point) const {
    if (!valid_) {
        return {};
    }
    return QPointF(display_rect_.x() + (image_point.x() - view_rect_.x()) * scale_,
                   display_rect_.y() + (image_point.y() - view_rect_.y()) * scale_);
}

QRectF ImageViewTransform::toWidgetRect(const QRect& image_rect) const {
    return QRectF(toWidgetPoint(QPointF(image_rect.left(), image_rect.top())),
                  QSizeF(image_rect.width() * scale_, image_rect.height() * scale_));
}

QRect roiFromImagePoints(QPointF first, QPointF second, QSize image_size) {
    const auto edge = [](double value, int limit) {
        return std::clamp(static_cast<int>(std::lround(value)), 0, limit);
    };
    const int x0 = edge(std::min(first.x(), second.x()), image_size.width());
    const int x1 = edge(std::max(first.x(), second.x()), image_size.width());
    const int y0 = edge(std::min(first.y(), second.y()), image_size.height());
    const int y1 = edge(std::max(first.y(), second.y()), image_size.height());
    return QRect(x0, y0, x1 - x0, y1 - y0);
}

RoiValidation validateRoi(const QRect& roi, QSize image_size, int minimum_size) {
    if (image_size.isEmpty()) {
        return RoiValidation::InvalidImage;
    }
    if (roi.width() <= 0 || roi.height() <= 0) {
        return RoiValidation::Empty;
    }
    if (roi.x() < 0 || roi.y() < 0 || roi.x() + roi.width() > image_size.width() ||
        roi.y() + roi.height() > image_size.height()) {
        return RoiValidation::OutOfBounds;
    }
    if (roi.width() < minimum_size || roi.height() < minimum_size) {
        return RoiValidation::TooSmall;
    }
    return RoiValidation::Ok;
}

QRect relativeToObject(const QRect& absolute_roi, const QRect& object_roi) {
    return absolute_roi.translated(-object_roi.topLeft());
}

QRect mapToScene(const QRect& relative_roi, const QPoint& object_origin) {
    return relative_roi.translated(object_origin);
}

QRect searchWindow(const QRect& roi, int margin, QSize image_size) {
    const int grow = std::max(0, margin);
    return roi.adjusted(-grow, -grow, grow, grow).intersected(QRect(QPoint(0, 0), image_size));
}

QString describeRoiValidation(RoiValidation validation, int minimum_size) {
    switch (validation) {
    case RoiValidation::Ok:
        return QStringLiteral("ROI is valid.");
    case RoiValidation::InvalidImage:
        return QStringLiteral("No valid image is loaded.");
    case RoiValidation::Empty:
        return QStringLiteral("The selection is empty.");
    case RoiValidation::OutOfBounds:
        return QStringLiteral("The selection extends outside the image.");
    case RoiValidation::TooSmall:
        return QStringLiteral("The selection is too small (minimum %1×%1 px).").arg(minimum_size);
    }
    return {};
}

}  // namespace industrialvision::teaching

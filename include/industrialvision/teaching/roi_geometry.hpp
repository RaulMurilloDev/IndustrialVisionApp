#pragma once

#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>

namespace industrialvision::teaching {

constexpr int kMinimumRoiSize = 16;

// Maps between widget coordinates and original-image pixel coordinates for an
// image drawn aspect-preserving and centered (letterboxed) in a widget.
// `view_rect` is the visible part of the image in image pixels (zoom); an empty
// rectangle means the whole image is visible.
class ImageViewTransform {
public:
    ImageViewTransform(QSizeF widget_size, QSize image_size, QRectF view_rect = {});

    bool isValid() const { return valid_; }
    double scale() const { return scale_; }
    QRectF viewRect() const { return view_rect_; }
    // Area of the widget actually covered by the image.
    QRectF displayRect() const { return display_rect_; }
    bool displayContains(QPointF widget_point) const;
    // Continuous image coordinates; with `clamp` the result stays inside the visible image.
    QPointF toImagePoint(QPointF widget_point, bool clamp) const;
    QPointF toWidgetPoint(QPointF image_point) const;
    QRectF toWidgetRect(const QRect& image_rect) const;

private:
    bool valid_ = false;
    double scale_ = 1.0;
    QRectF view_rect_;
    QRectF display_rect_;
};

// Builds a pixel-edge rectangle from two continuous image points, clamped to the image.
QRect roiFromImagePoints(QPointF first, QPointF second, QSize image_size);

enum class RoiValidation { Ok, InvalidImage, Empty, OutOfBounds, TooSmall };

RoiValidation validateRoi(const QRect& roi, QSize image_size, int minimum_size = kMinimumRoiSize);
QString describeRoiValidation(RoiValidation validation, int minimum_size = kMinimumRoiSize);

constexpr int kMinimumStateRoiSize = 8;

// State ROIs are stored relative to the top-left corner of the object ROI
// (translation only; no rotation or scale).
QRect relativeToObject(const QRect& absolute_roi, const QRect& object_roi);
QRect mapToScene(const QRect& relative_roi, const QPoint& object_origin);
// The ROI grown by `margin` pixels on each side and clipped to the image.
QRect searchWindow(const QRect& roi, int margin, QSize image_size);

}  // namespace industrialvision::teaching

#pragma once

#include <QColor>
#include <QImage>
#include <QRect>
#include <QString>
#include <QWidget>

#include <vector>

#include "industrialvision/teaching/roi_geometry.hpp"

namespace industrialvision::ui {

// Displays a frozen image (never modified) and lets the engineer draw, move and
// resize one rectangular ROI. The selection is stored in original-image pixels.
// Only the overlays explicitly set through this class are drawn.
class ImageSelectionCanvas : public QWidget {
    Q_OBJECT

public:
    struct Marker {
        QRect rect;  // original-image pixels
        QColor color;
        QString label;
        bool dashed = false;
        std::vector<QPointF> corners; // optional rotated quadrilateral in image pixels
    };

    explicit ImageSelectionCanvas(QWidget* parent = nullptr);

    void setImage(const QImage& image);
    const QImage& image() const { return image_; }

    void setTeachMode(bool enabled);
    bool teachMode() const { return teach_mode_; }
    QRect selection() const { return selection_; }
    void clearSelection();
    // Programmatic selection (original-image pixels), clamped to the image.
    void setSelectionRect(const QRect& selection);

    void setMarkers(std::vector<Marker> markers);
    void clearMarkers();

    teaching::ImageViewTransform viewTransform() const;

signals:
    void selectionChanged(const QRect& selection);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    enum DragEdge { EdgeLeft = 1, EdgeRight = 2, EdgeTop = 4, EdgeBottom = 8 };
    enum class DragMode { None, Create, Move, Resize };

    int hitTestEdges(const QPointF& widget_point) const;
    void updateDrag(const QPointF& widget_point);
    void setSelection(const QRect& selection);

    QImage image_;
    bool teach_mode_ = false;
    QRect selection_;
    std::vector<Marker> markers_;
    DragMode drag_mode_ = DragMode::None;
    int drag_edges_ = 0;
    QPointF drag_anchor_;
    QRect drag_start_selection_;
};

}  // namespace industrialvision::ui

#pragma once

#include <QAbstractNativeEventFilter>
#include <QPointer>
#include <QRegion>

class QQuickWindow;

// Keeps the silhouette declared by the active theme (window.shape in the
// interface document) and performs native hit-testing on Windows so the window
// is click-through outside the silhouette. The window surface itself is never
// masked: the transparent aura around the artwork still renders, while
// WM_NCHITTEST answers HTTRANSPARENT for points outside the shape so mouse
// input reaches whatever window is underneath.
class WindowShapeFilter : public QAbstractNativeEventFilter
{
public:
    void setShape(QQuickWindow* window, const QRegion& shape);
    QQuickWindow* window() const { return window_; }
    QRegion shape() const { return shape_; }

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    QPointer<QQuickWindow> window_;
    QRegion shape_;
};

// Process-wide filter installed on the application object in main().
WindowShapeFilter& windowShapeFilter();

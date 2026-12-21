#include "windowshape.h"

#include <QPoint>
#include <QQuickWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>
#endif

void WindowShapeFilter::setShape(QQuickWindow* window, const QRegion& shape)
{
    window_ = window;
    shape_ = shape;
}

bool WindowShapeFilter::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG") return false;
    if (!window_ || shape_.isEmpty() || !message || !result) return false;
    MSG* msg = static_cast<MSG*>(message);
    if (msg->message != WM_NCHITTEST) return false;
    if (reinterpret_cast<HWND>(msg->hwnd) != reinterpret_cast<HWND>(window_->winId())) return false;

    // lParam carries screen coordinates in physical pixels; the theme shape is
    // in logical (device-independent) window pixels.
    const POINT pt{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
    const qreal dpr = window_->devicePixelRatio();
    if (dpr <= 0.0) return false;
    const QPoint globalLogical(qRound(pt.x / dpr), qRound(pt.y / dpr));
    const QPoint local = window_->mapFromGlobal(globalLogical);
    if (!shape_.contains(local)) {
        *result = HTTRANSPARENT;
        return true;
    }
    // Inside the silhouette: let Qt and the default window procedure decide
    // (client area, caption drag for frameless windows, resize borders).
#else
    Q_UNUSED(eventType);
    Q_UNUSED(message);
    Q_UNUSED(result);
#endif
    return false;
}

WindowShapeFilter& windowShapeFilter()
{
    static WindowShapeFilter filter;
    return filter;
}

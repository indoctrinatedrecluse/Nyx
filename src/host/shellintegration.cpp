#include "shellintegration.h"

#include "playerclient.h"

#include <QCoreApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPainter>
#include <QPolygonF>
#include <QQuickWindow>
#include <QtDebug>

#ifdef Q_OS_WIN
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <roapi.h>
#include <shobjidl.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>

#include <systemmediatransportcontrolsinterop.h>
#endif

namespace {

#ifdef Q_OS_WIN
constexpr UINT kThumbPrev = 0x5101;
constexpr UINT kThumbPlay = 0x5102;
constexpr UINT kThumbNext = 0x5103;
#endif

}  // namespace

struct ShellIntegration::Private
{
#ifdef Q_OS_WIN
    winrt::Windows::Media::SystemMediaTransportControls smtc{nullptr};
    winrt::event_token buttonToken{};
    bool hasSmtc = false;
    winrt::com_ptr<ITaskbarList3> taskbar;
    HWND hwnd = nullptr;
    HICON iconPrev = nullptr;
    HICON iconNext = nullptr;
    HICON iconPlay = nullptr;
    HICON iconPause = nullptr;
    bool buttonsAdded = false;
    int thumbState = -1;  // 0 stopped, 1 playing, 2 paused
    QString trackKey;
#endif
};

#ifdef Q_OS_WIN
namespace {

winrt::hstring toHString(const QString& text)
{
    return winrt::hstring(
        std::wstring_view(reinterpret_cast<const wchar_t*>(text.utf16()),
                          static_cast<size_t>(text.size())));
}

QImage glyphImage(int kind)
{
    QImage img(16, 16, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255));
    switch (kind) {
    case 0:  // previous
        p.drawRect(QRectF(3.0, 4.0, 1.6, 8.0));
        p.drawPolygon(QPolygonF({QPointF(11.5, 3.5), QPointF(11.5, 12.5), QPointF(5.5, 8.0)}));
        break;
    case 1:  // next
        p.drawRect(QRectF(11.4, 4.0, 1.6, 8.0));
        p.drawPolygon(QPolygonF({QPointF(4.5, 3.5), QPointF(4.5, 12.5), QPointF(10.5, 8.0)}));
        break;
    case 2:  // play
        p.drawPolygon(QPolygonF({QPointF(4.5, 3.0), QPointF(4.5, 13.0), QPointF(12.5, 8.0)}));
        break;
    default:  // pause
        p.drawRect(QRectF(4.0, 3.5, 2.8, 9.0));
        p.drawRect(QRectF(9.2, 3.5, 2.8, 9.0));
        break;
    }
    p.end();
    return img;
}

HICON iconFromImage(const QImage& source)
{
    const QImage image = source.convertToFormat(QImage::Format_ARGB32);
    const int w = image.width();
    const int h = image.height();
    HBITMAP color = CreateBitmap(w, h, 1, 32, image.constBits());
    HBITMAP mask = CreateBitmap(w, h, 1, 1, nullptr);
    ICONINFO info{};
    info.fIcon = TRUE;
    info.hbmColor = color;
    info.hbmMask = mask;
    HICON icon = CreateIconIndirect(&info);
    DeleteObject(color);
    DeleteObject(mask);
    return icon;
}

void fillThumbButton(THUMBBUTTON& button, UINT id, HICON icon, const wchar_t* tip)
{
    button.iId = id;
    button.iBitmap = 0;
    button.dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
    button.dwFlags = THBF_ENABLED;
    button.hIcon = icon;
    wcsncpy_s(button.szTip, tip, _TRUNCATE);
}

}  // namespace
#endif

ShellIntegration::ShellIntegration(PlayerClient* player, QObject* parent)
    : QObject(parent), player_(player), d_(new Private)
{
    if (qApp) qApp->installNativeEventFilter(this);
    if (player_) connect(player_, &PlayerClient::stateChanged, this, &ShellIntegration::updateMedia);
}

ShellIntegration::~ShellIntegration()
{
    if (qApp) qApp->removeNativeEventFilter(this);
    detach();
#ifdef Q_OS_WIN
    if (d_->iconPrev) DestroyIcon(d_->iconPrev);
    if (d_->iconNext) DestroyIcon(d_->iconNext);
    if (d_->iconPlay) DestroyIcon(d_->iconPlay);
    if (d_->iconPause) DestroyIcon(d_->iconPause);
#endif
    delete d_;
}

void ShellIntegration::attach(QQuickWindow* window)
{
    detach();
    if (!window || !player_) return;
    window_ = window;
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    d_->hwnd = hwnd;

    // System Media Transport Controls bound to this window handle.
    try {
        winrt::hstring className = L"Windows.Media.SystemMediaTransportControls";
        winrt::com_ptr<::IActivationFactory> base;
        winrt::check_hresult(RoGetActivationFactory(reinterpret_cast<HSTRING>(winrt::get_abi(className)),
                                                   IID_PPV_ARGS(base.put())));
        winrt::com_ptr<ISystemMediaTransportControlsInterop> interop;
        winrt::check_hresult(base->QueryInterface(IID_PPV_ARGS(interop.put())));
        winrt::Windows::Media::SystemMediaTransportControls smtc{nullptr};
        winrt::check_hresult(interop->GetForWindow(
            hwnd, winrt::guid_of<winrt::Windows::Media::ISystemMediaTransportControls>(),
            winrt::put_abi(smtc)));
        d_->smtc = smtc;
        smtc.IsEnabled(true);
        smtc.IsPlayEnabled(true);
        smtc.IsPauseEnabled(true);
        smtc.IsStopEnabled(true);
        smtc.IsNextEnabled(true);
        smtc.IsPreviousEnabled(true);
        d_->buttonToken = smtc.ButtonPressed(
            [this](winrt::Windows::Media::SystemMediaTransportControls const&,
                   winrt::Windows::Media::SystemMediaTransportControlsButtonPressedEventArgs const& args) {
                const auto button = args.Button();
                QMetaObject::invokeMethod(
                    this,
                    [this, button]() {
                        if (!player_) return;
                        using Button = winrt::Windows::Media::SystemMediaTransportControlsButton;
                        switch (button) {
                        case Button::Play: player_->play(); break;
                        case Button::Pause: player_->pause(); break;
                        case Button::Stop: player_->stop(); break;
                        case Button::Next: player_->next(); break;
                        case Button::Previous: player_->previous(); break;
                        default: break;
                        }
                    },
                    Qt::QueuedConnection);
            });
        d_->hasSmtc = true;
        d_->trackKey.clear();
        updateMedia();
    } catch (const winrt::hresult_error& error) {
        qWarning("nyx: System Media Transport Controls unavailable (0x%08lx)",
                 static_cast<unsigned long>(error.code().value));
    }

    // Taskbar thumbnail buttons.
    try {
        if (!d_->taskbar) {
            winrt::com_ptr<ITaskbarList3> taskbar;
            winrt::check_hresult(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                                  IID_PPV_ARGS(taskbar.put())));
            winrt::check_hresult(taskbar->HrInit());
            d_->taskbar = taskbar;
        }
        if (!d_->iconPrev) d_->iconPrev = iconFromImage(glyphImage(0));
        if (!d_->iconNext) d_->iconNext = iconFromImage(glyphImage(1));
        if (!d_->iconPlay) d_->iconPlay = iconFromImage(glyphImage(2));
        if (!d_->iconPause) d_->iconPause = iconFromImage(glyphImage(3));
        const bool playing = player_->playbackState() == QLatin1String("playing");
        const bool paused = player_->playbackState() == QLatin1String("paused");
        THUMBBUTTON buttons[3]{};
        fillThumbButton(buttons[0], kThumbPrev, d_->iconPrev, L"Previous");
        fillThumbButton(buttons[1], kThumbPlay, playing ? d_->iconPause : d_->iconPlay,
                        playing ? L"Pause" : L"Play");
        fillThumbButton(buttons[2], kThumbNext, d_->iconNext, L"Next");
        d_->buttonsAdded = SUCCEEDED(d_->taskbar->ThumbBarAddButtons(hwnd, 3, buttons));
        d_->thumbState = playing ? 1 : (paused ? 2 : 0);
    } catch (const winrt::hresult_error& error) {
        qWarning("nyx: taskbar thumbnail buttons unavailable (0x%08lx)",
                 static_cast<unsigned long>(error.code().value));
    }
#endif
}

void ShellIntegration::detach()
{
#ifdef Q_OS_WIN
    if (d_->hasSmtc) {
        try {
            auto smtc = d_->smtc;
            smtc.ButtonPressed(d_->buttonToken);
            smtc.IsEnabled(false);
        } catch (const winrt::hresult_error&) {
        }
        d_->hasSmtc = false;
        d_->smtc = nullptr;
    }
    d_->taskbar = nullptr;
    d_->buttonsAdded = false;
    d_->thumbState = -1;
    d_->trackKey.clear();
    d_->hwnd = nullptr;
#endif
    window_.clear();
}

bool ShellIntegration::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result)
{
    Q_UNUSED(eventType);
    Q_UNUSED(result);
#ifdef Q_OS_WIN
    if (!message || !player_) return false;
    MSG* msg = static_cast<MSG*>(message);
    if (msg->message != WM_COMMAND || HIWORD(msg->wParam) != THBN_CLICKED) return false;
    switch (LOWORD(msg->wParam)) {
    case kThumbPrev:
        player_->previous();
        return true;
    case kThumbPlay:
        if (player_->playbackState() == QLatin1String("playing")) player_->pause();
        else player_->play();
        return true;
    case kThumbNext:
        player_->next();
        return true;
    default:
        return false;
    }
#else
    return false;
#endif
}

void ShellIntegration::updateMedia()
{
    if (!player_ || !d_) return;
#ifdef Q_OS_WIN
    const QString state = player_->playbackState();
    const bool playing = state == QLatin1String("playing");
    const bool paused = state == QLatin1String("paused");

    if (d_->hasSmtc) {
        try {
            using Status = winrt::Windows::Media::MediaPlaybackStatus;
            auto smtc = d_->smtc;
            Status status = Status::Closed;
            if (playing) status = Status::Playing;
            else if (paused) status = Status::Paused;
            else if (player_->hasTrack()) status = Status::Stopped;
            smtc.PlaybackStatus(status);

            const QString key = QString::number(player_->trackId()) + QLatin1Char('|')
                + (player_->hasTrack() ? player_->title() : QString()) + QLatin1Char('|')
                + player_->artist() + QLatin1Char('|') + player_->album();
            if (key != d_->trackKey) {
                d_->trackKey = key;
                auto updater = smtc.DisplayUpdater();
                updater.Type(winrt::Windows::Media::MediaPlaybackType::Music);
                auto music = updater.MusicProperties();
                const QString title = player_->hasTrack() ? player_->title() : QString();
                music.Title(toHString(title));
                music.Artist(toHString(player_->artist()));
                music.AlbumArtist(toHString(player_->artist()));
                music.AlbumTitle(toHString(player_->album()));
                updater.Update();
            }

            const auto ticks = [](qint64 ms) {
                return winrt::Windows::Foundation::TimeSpan{ms * 10000LL};
            };
            winrt::Windows::Media::SystemMediaTransportControlsTimelineProperties timeline;
            timeline.StartTime(ticks(0));
            timeline.MinSeekTime(ticks(0));
            timeline.MaxSeekTime(ticks(player_->durationMs()));
            timeline.EndTime(ticks(player_->durationMs()));
            timeline.Position(ticks(player_->positionMs()));
            smtc.UpdateTimelineProperties(timeline);
        } catch (const winrt::hresult_error&) {
        }
    }

    if (d_->taskbar && d_->buttonsAdded && d_->hwnd) {
        const int thumbState = playing ? 1 : (paused ? 2 : 0);
        if (thumbState != d_->thumbState) {
            d_->thumbState = thumbState;
            THUMBBUTTON button{};
            fillThumbButton(button, kThumbPlay, thumbState == 1 ? d_->iconPause : d_->iconPlay,
                            thumbState == 1 ? L"Pause" : L"Play");
            d_->taskbar->ThumbBarUpdateButtons(d_->hwnd, 1, &button);
        }
    }
#endif
}

SingleInstance::SingleInstance(QObject* parent)
    : QObject(parent)
{
}

SingleInstance::~SingleInstance()
{
    if (server_) server_->close();
}

bool SingleInstance::forwardIfRunning(const QString& name, const QStringList& files)
{
    QLocalSocket socket;
    socket.connectToServer(name);
    if (!socket.waitForConnected(300)) return false;
    QJsonObject root;
    root.insert(QStringLiteral("files"), QJsonArray::fromStringList(files));
    QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Compact);
    data.append('\n');
    socket.write(data);
    socket.flush();
    socket.waitForBytesWritten(300);
    socket.disconnectFromServer();
    return true;
}

bool SingleInstance::listen(const QString& name)
{
    if (server_) return true;
    server_ = new QLocalServer(this);
    server_->setSocketOptions(QLocalServer::UserAccessOption);
    if (!server_->listen(name)) {
        // A previous instance may have left the endpoint behind; clear and retry.
        QLocalServer::removeServer(name);
        if (!server_->listen(name)) {
            qWarning("nyx: single-instance endpoint \"%s\" unavailable: %s",
                     qPrintable(name), qPrintable(server_->errorString()));
            delete server_;
            server_ = nullptr;
            return false;
        }
    }
    connect(server_, &QLocalServer::newConnection, this, [this]() {
        while (QLocalSocket* socket = server_->nextPendingConnection()) {
            connect(socket, &QLocalSocket::readyRead, this, [this, socket]() {
                buffer_.append(socket->readAll());
                int newline = 0;
                while ((newline = buffer_.indexOf('\n')) >= 0) {
                    const QByteArray line = buffer_.left(newline).trimmed();
                    buffer_.remove(0, newline + 1);
                    if (line.isEmpty()) continue;
                    const QJsonDocument document = QJsonDocument::fromJson(line);
                    if (!document.isObject()) continue;
                    QStringList files;
                    const QJsonArray items = document.object().value(QStringLiteral("files")).toArray();
                    for (const QJsonValue& value : items) files << value.toString();
                    emit activated(files);
                }
            });
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        }
    });
    return true;
}

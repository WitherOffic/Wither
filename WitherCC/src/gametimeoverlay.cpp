#include "gametimeoverlay.h"
#include <QPainter>
#include <QPainterPath>
#include <QHash>
#include <QtMath>
#include <cstring>
#include <utility>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef Q_OS_WIN
namespace {
thread_local QHash<HWINEVENTHOOK,GameTimeOverlay *> foregroundHooks;
void CALLBACK onForeground(HWINEVENTHOOK handle,DWORD,HWND,LONG,LONG,DWORD,DWORD) {
    if(auto *overlay=foregroundHooks.value(handle,nullptr)) overlay->refresh();
}
}
#endif
struct GameTimeOverlay::Surface {
    QRect area;
    QString text;
    int dpi=0;
#ifdef Q_OS_WIN
    HWND hwnd=nullptr;
    HWINEVENTHOOK hook=nullptr;
    void stopWatching() {
        if(!hook) return;
        foregroundHooks.remove(hook);
        UnhookWinEvent(hook);
        hook=nullptr;
    }
    ~Surface() { stopWatching(); if(hwnd) DestroyWindow(hwnd); }
#endif
};
GameTimeOverlay::GameTimeOverlay(Lookup lookup,Foreground foreground)
    :lookup_(std::move(lookup)),foreground_(std::move(foreground)),surface_(std::make_unique<Surface>()) {
    // Probe only during a live, authorized game with confirmed time. State changes refresh synchronously.
    timer_.setInterval(125);
    connect(&timer_,&QTimer::timeout,this,&GameTimeOverlay::refresh);
}
GameTimeOverlay::~GameTimeOverlay()=default;
bool GameTimeOverlay::supported() {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}
void GameTimeOverlay::setEnabled(bool enabled) {
    if(enabled_==enabled) return;
    enabled_=enabled;
    refresh();
    emit enabledChanged();
}
QString GameTimeOverlay::format(qint64 value) {
    const auto s=qMax<qint64>(0,value);
    return QStringLiteral("%1:%2:%3").arg(s/3600,2,10,QLatin1Char('0')).arg(s/60%60,2,10,QLatin1Char('0')).arg(s%60,2,10,QLatin1Char('0'));
}
QRect GameTimeOverlay::placement(const QRect &client,int dpi,const QString &text) {
    const qreal scale=qBound(96,dpi,768)/96.;
    const int w=qCeil(qMax(86,24+int(text.size())*8)*scale), h=qCeil(26*scale),g=qRound(11*scale);
    if(client.width()<w+g*2 || client.height()<h+g*2) return {};
    return {client.x()+g,client.y()+g,w,h};
}
QImage GameTimeOverlay::render(const QSize &pixels,int dpi,const QString &text) {
    QImage img(pixels,QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    const qreal scale=qBound(96,dpi,768)/96.;
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const QRectF frame(QPointF(0,0),QSizeF(pixels));
    // WPF's Border paints a white translucent ring, not white composited on the dark fill.
    QPainterPath outside,inside;
    outside.addRoundedRect(frame,8.5*scale,8.5*scale);
    inside.addRoundedRect(frame.adjusted(scale,scale,-scale,-scale),7.5*scale,7.5*scale);
    outside.addPath(inside); // Odd-even fill leaves the centre open.
    p.fillPath(outside,QColor(255,255,255,82));
    p.fillPath(inside,QColor(16,13,23,196));
    QFont font(QStringLiteral("Consolas"));
    font.setPixelSize(qRound(14*scale));
    font.setWeight(QFont::DemiBold);
    p.setFont(font);
    p.setPen(Qt::white);
    p.drawText(frame,Qt::AlignCenter,text);
    return img;
}
#ifdef Q_OS_WIN
namespace {
LRESULT CALLBACK surfaceProc(HWND h,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_NCHITTEST) return HTTRANSPARENT;
    if(message==WM_MOUSEACTIVATE) return MA_NOACTIVATEANDEAT;
    return DefWindowProcW(h,message,w,l);
}
HWND makeSurface() {
    constexpr wchar_t name[]=L"Wither.GameTimeOverlay.1";
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance=instance; cls.lpfnWndProc=surfaceProc; cls.lpszClassName=name;
    if(!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    return CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        name,L"Wither modpack playtime",WS_POPUP,0,0,0,0,nullptr,nullptr,instance,nullptr);
}
bool paintSurface(HWND hwnd,const QRect &at,const QImage &frame) {
    BITMAPINFO info{};
    auto &b=info.bmiHeader;
    b.biSize=sizeof(b); b.biWidth=at.width(); b.biHeight=-at.height(); b.biPlanes=1;
    b.biBitCount=32; b.biCompression=BI_RGB;
    const auto screen=GetDC(nullptr);
    if(!screen) return false;
    const auto dc=CreateCompatibleDC(screen);
    void *bits=nullptr;
    const auto bitmap=dc?CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0):nullptr;
    bool ok=false;
    if(bitmap && bits) {
        const auto old=SelectObject(dc,bitmap);
        if(old && old!=HGDI_ERROR) {
            std::memcpy(bits,frame.constBits(),size_t(frame.sizeInBytes()));
            POINT pos{at.x(),at.y()}, from{0,0};
            SIZE size{at.width(),at.height()};
            BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
            ok=UpdateLayeredWindow(hwnd,screen,&pos,&size,dc,&from,0,&blend,ULW_ALPHA);
            SelectObject(dc,old);
        }
    }
    if(bitmap) DeleteObject(bitmap);
    if(dc) DeleteDC(dc);
    ReleaseDC(nullptr,screen);
    return ok;
}
}
#endif
quintptr GameTimeOverlay::windowHandle() const {
#ifdef Q_OS_WIN
    return reinterpret_cast<quintptr>(surface_->hwnd);
#else
    return 0;
#endif
}
void GameTimeOverlay::hide() {
#ifdef Q_OS_WIN
    if(surface_->hwnd && !surface_->area.isNull()) ShowWindow(surface_->hwnd,SW_HIDE);
#endif
    surface_->area={};
    surface_->text.clear();
}
void GameTimeOverlay::refresh() {
#ifdef Q_OS_WIN
    const auto sample=enabled_ && lookup_ ? lookup_() : std::nullopt;
    if(!sample || sample->pid<=0 || sample->seconds<0) {
        surface_->stopWatching(); timer_.stop(); hide(); return;
    }
    if(!timer_.isActive()) {
        // OUTOFCONTEXT is delivered on the UI thread; nothing is loaded into the foreground app.
        if(!foreground_) surface_->hook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,
            nullptr,onForeground,0,0,WINEVENT_OUTOFCONTEXT);
        if(surface_->hook) foregroundHooks.insert(surface_->hook,this);
        timer_.start(surface_->hook?1000:125);
    }
    const auto target=foreground_?reinterpret_cast<HWND>(foreground_()):GetForegroundWindow();
    DWORD pid=0;
    RECT rect{};
    POINT pt{};
    if(!target || !IsWindowVisible(target) || IsIconic(target) ||
       !GetWindowThreadProcessId(target,&pid) || pid!=sample->pid ||
       !GetClientRect(target,&rect) || !ClientToScreen(target,&pt)) { hide(); return; }
    const int dpi=int(GetDpiForWindow(target));
    const auto text=format(sample->seconds);
    const auto area=placement({pt.x,pt.y,rect.right-rect.left,rect.bottom-rect.top},dpi,text);
    if(area.isEmpty()) { hide(); return; }
    if(surface_->area==area && surface_->text==text && surface_->dpi==dpi) return;
    if(!surface_->hwnd) surface_->hwnd=makeSurface();
    if(!surface_->hwnd || !paintSurface(surface_->hwnd,area,render(area.size(),dpi,text)) ||
       !SetWindowPos(surface_->hwnd,HWND_TOPMOST,area.x(),area.y(),area.width(),area.height(),SWP_SHOWWINDOW|SWP_NOACTIVATE)) {
        hide(); return;
    }
    surface_->area=area; surface_->text=text; surface_->dpi=dpi;
#endif
}

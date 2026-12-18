#include "gametimeoverlay.h"
#include <QPainter>
#include <QPainterPath>
#include <QElapsedTimer>
#include <QHash>
#include <limits>
#include <QtMath>
#include <cstring>
#include <utility>
#ifdef Q_OS_MACOS
#include "macgametimeoverlay.h"
#include <QGuiApplication>
#endif
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef Q_OS_WIN
namespace {
struct OverlayHook { GameTimeOverlay *overlay; HWND target; };
thread_local QHash<HWINEVENTHOOK,OverlayHook> overlayHooks;
void CALLBACK onWindowEvent(HWINEVENTHOOK handle,DWORD event,HWND window,LONG object,LONG child,DWORD,DWORD) {
    const auto watch=overlayHooks.value(handle,{nullptr,nullptr});
    if(!watch.overlay) return;
    if(event==EVENT_SYSTEM_FOREGROUND ||
       (window==watch.target && object==OBJID_WINDOW && child==CHILDID_SELF))
        watch.overlay->refresh();
}
void unwatch(HWINEVENTHOOK &hook) {
    if(!hook) return;
    overlayHooks.remove(hook);
    UnhookWinEvent(hook);
    hook=nullptr;
}
}
#endif
struct GameTimeOverlay::Surface {
    QRect area;
    QString text;
    int dpi=0;
    QElapsedTimer clock;
    qint64 clockPid=0, baseline=0;
#ifdef Q_OS_MACOS
    MacGameTimeOverlay::Surface *mac=nullptr;
    ~Surface() { MacGameTimeOverlay::destroy(mac); }
#endif
#ifdef Q_OS_WIN
    HWND hwnd=nullptr;
    HWINEVENTHOOK hook=nullptr, geometryHook=nullptr;
    HWND watched=nullptr;
    void watchGeometry(GameTimeOverlay *owner,HWND target,DWORD pid,DWORD thread) {
        if(watched==target) return;
        unwatch(geometryHook);
        watched=target;
        if(!target) return;
        geometryHook=SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE,EVENT_OBJECT_LOCATIONCHANGE,
            nullptr,onWindowEvent,pid,thread,WINEVENT_OUTOFCONTEXT);
        if(geometryHook) overlayHooks.insert(geometryHook,{owner,target});
    }
    void stopWatching() {
        unwatch(hook);
        unwatch(geometryHook);
        watched=nullptr;
        clock.invalidate();
        clockPid=0;
    }
    ~Surface() { stopWatching(); if(hwnd) DestroyWindow(hwnd); }
#endif
    qint64 displaySeconds(Sample sample,qint64 &elapsedMs) {
        if(!clock.isValid() || clockPid!=sample.pid) {
            clockPid=sample.pid;
            baseline=sample.seconds;
            clock.start();
        }
        // The local projection is display-only. A later receipt can catch up but is never
        // added on top of elapsed time (which would count the same interval twice).
        elapsedMs=clock.elapsed();
        const auto elapsed=elapsedMs/1000;
        const auto projected=baseline+qMin(elapsed,std::numeric_limits<qint64>::max()-baseline);
        if(sample.seconds<=projected) return projected;
        baseline=sample.seconds;
        clock.restart();
        elapsedMs=0;
        return baseline;
    }
};
GameTimeOverlay::GameTimeOverlay(Lookup lookup,Foreground foreground)
    :lookup_(std::move(lookup)),foreground_(std::move(foreground)),surface_(std::make_unique<Surface>()) {
    // One text tick per second during a tracked session; WinEvents drive position independently.
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_,&QTimer::timeout,this,&GameTimeOverlay::refresh);
}
GameTimeOverlay::~GameTimeOverlay()=default;
bool GameTimeOverlay::supported() {
#ifdef Q_OS_WIN
    return true;
#elif defined(Q_OS_MACOS)
    return QGuiApplication::platformName()==QStringLiteral("cocoa");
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
#elif defined(Q_OS_MACOS)
    MacGameTimeOverlay::hide(surface_->mac);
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
    if(!foreground_ && !surface_->hook) {
        // OUTOFCONTEXT is delivered on the UI thread; nothing is loaded into the foreground app.
        surface_->hook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,
            nullptr,onWindowEvent,0,0,WINEVENT_OUTOFCONTEXT);
        if(surface_->hook) overlayHooks.insert(surface_->hook,{this,nullptr});
    }
    const auto target=foreground_?reinterpret_cast<HWND>(foreground_()):GetForegroundWindow();
    DWORD pid=0;
    RECT rect{};
    POINT pt{};
    qint64 elapsedMs=0;
    const auto text=format(surface_->displaySeconds(*sample,elapsedMs));
    // Align the single-shot timer to this sample clock. Repeating timers can tick just
    // before each second boundary and leave the first second appearing stuck.
    const int nextTick=1000-int(elapsedMs%1000);
    if(!timer_.isActive() || timer_.remainingTime()>nextTick+5) timer_.start(nextTick);
    const auto thread=target?GetWindowThreadProcessId(target,&pid):0;
    if(!thread || pid!=sample->pid || !IsWindowVisible(target) || IsIconic(target) ||
       !GetClientRect(target,&rect) || !ClientToScreen(target,&pt)) {
        surface_->watchGeometry(this,nullptr,0,0);
        hide(); return;
    }
    surface_->watchGeometry(this,target,pid,thread);
    const int dpi=int(GetDpiForWindow(target));
    const auto area=placement({pt.x,pt.y,rect.right-rect.left,rect.bottom-rect.top},dpi,text);
    if(area.isEmpty()) { hide(); return; }
    if(surface_->text==text && surface_->dpi==dpi && surface_->area.size()==area.size()) {
        const auto badge=surface_->hwnd;
        // A borderless game can raise itself within the topmost group without moving.
        // Reuse the bitmap, but put the badge back above that game without taking focus.
        bool raise=false;
        if(GetWindowLongPtrW(target,GWL_EXSTYLE)&WS_EX_TOPMOST) {
            for(auto w=GetWindow(badge,GW_HWNDPREV); w; w=GetWindow(w,GW_HWNDPREV)) {
                if(w==target) { raise=true; break; }
            }
        }
        const bool show=!IsWindowVisible(badge);
        if(!raise && !show && surface_->area==area) return;
        // Don't allocate a bitmap on every native mouse-move event.
        const UINT flags=SWP_NOSIZE|SWP_NOACTIVATE|(raise?0:SWP_NOZORDER)|(show?SWP_SHOWWINDOW:0);
        if(SetWindowPos(badge,raise?HWND_TOPMOST:nullptr,area.x(),area.y(),0,0,flags)) {
            surface_->area=area;
            return;
        }
    }
    if(!surface_->hwnd) surface_->hwnd=makeSurface();
    if(!surface_->hwnd || !paintSurface(surface_->hwnd,area,render(area.size(),dpi,text)) ||
       !SetWindowPos(surface_->hwnd,HWND_TOPMOST,area.x(),area.y(),area.width(),area.height(),SWP_SHOWWINDOW|SWP_NOACTIVATE)) {
        hide(); return;
    }
    if(surface_->text!=text) SetWindowTextW(surface_->hwnd,
        reinterpret_cast<LPCWSTR>((QStringLiteral("Wither modpack playtime ")+text).utf16()));
    surface_->area=area; surface_->text=text; surface_->dpi=dpi;
#elif defined(Q_OS_MACOS)
    const auto sample=enabled_ && lookup_ ? lookup_() : std::nullopt;
    if(!sample || sample->pid<=0 || sample->seconds<0 || !supported()) {
        surface_->clock.invalidate();
        timer_.stop();
        hide();
        return;
    }
    // Position is polled only during a tracked game; no input or game hooks.
    if(!timer_.isActive()) timer_.start(250);
    qint64 elapsedMs=0;
    const auto text=format(surface_->displaySeconds(*sample,elapsedMs));
    if(!surface_->mac) surface_->mac=MacGameTimeOverlay::create();
    const auto utf8=text.toUtf8();
    MacGameTimeOverlay::update(surface_->mac,sample->pid,utf8.constData());
#endif
}

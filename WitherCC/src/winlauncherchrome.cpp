#include "winlauncherchrome.h"
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QPointer>
#include <QLibrary>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>

namespace {
constexpr UINT_PTR ChromeId=1;
constexpr DWORD NativeStyle=WS_CAPTION|WS_THICKFRAME|WS_SYSMENU|WS_MINIMIZEBOX|WS_MAXIMIZEBOX;
DWORD withNativeFrame(DWORD style) { return (style & ~DWORD(WS_POPUP)) | NativeStyle; }
struct State { QQuickWindow *window; QPointer<QQuickItem> switcher,actions; };
bool hits(const QPointer<QQuickItem> &item,const QPointF &scene) {
    return item && item->isVisible() && item->contains(item->mapFromScene(scene));
}
LRESULT CALLBACK chrome(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto *s=reinterpret_cast<State *>(data);
    if(msg==WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd,chrome,id);
        delete s;
    } else if(msg==WM_STYLECHANGING && int(wp)==GWL_STYLE) {
        auto *styles=reinterpret_cast<STYLESTRUCT *>(lp);
        styles->styleNew=withNativeFrame(styles->styleNew);
    } else if(msg==WM_NCCALCSIZE) {
        // Draw client-side chrome without dropping the native caption and sizing styles.
        auto *rect=wp ? &reinterpret_cast<NCCALCSIZE_PARAMS *>(lp)->rgrc[0] : reinterpret_cast<RECT *>(lp);
        if(IsZoomed(hwnd)) {
            MONITORINFO info{};
            info.cbSize=sizeof(info);
            if(GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&info)) *rect=info.rcWork;
        }
        return 0;
    } else if(msg==WM_NCHITTEST) {
        const auto scale=s->window->devicePixelRatio();
        POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        RECT window;
        if(!GetWindowRect(hwnd,&window)) return DefSubclassProc(hwnd,msg,wp,lp);
        if(!IsZoomed(hwnd)) {
            const int edge=qRound(6*scale);
            const bool left=point.x<window.left+edge,right=point.x>=window.right-edge;
            const bool top=point.y<window.top+edge,bottom=point.y>=window.bottom-edge;
            if(top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
            if(bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
            if(left) return HTLEFT;
            if(right) return HTRIGHT;
        }
        ScreenToClient(hwnd,&point);
        const QPointF scene(point.x/scale,point.y/scale);
        return scene.y()>=0 && scene.y()<48 && !hits(s->switcher,scene) && !hits(s->actions,scene) ? HTCAPTION : HTCLIENT;
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}
}
bool WinLauncherChrome::available() { return QGuiApplication::platformName()==QStringLiteral("windows"); }
bool WinLauncherChrome::install(QQuickWindow *window) {
    if(!window || !available()) return false;
    auto *switcher=window->findChild<QQuickItem *>(QStringLiteral("WorkspaceSwitcher"));
    auto *actions=window->findChild<QQuickItem *>(QStringLiteral("launcherHeaderActions"));
    if(!switcher || !actions) return false;
    const auto hwnd=reinterpret_cast<HWND>(window->winId());
    auto *s=new State{window,switcher,actions};
    if(!SetWindowSubclass(hwnd,chrome,ChromeId,reinterpret_cast<DWORD_PTR>(s))) { delete s; return false; }
    // Qt must keep frameless geometry; otherwise it reserves a second, black frame.
    SetWindowLongPtr(hwnd,GWL_STYLE,LONG_PTR(withNativeFrame(DWORD(GetWindowLongPtr(hwnd,GWL_STYLE)))));
    // DWM restores the rounded contour on return to a normal Windows 11 window
    // and leaves snapped/maximized windows squared. Older Windows ignores this attribute.
    using DwmAttribute=HRESULT (WINAPI *)(HWND,DWORD,LPCVOID,DWORD);
    if(auto setAttribute=reinterpret_cast<DwmAttribute>(QLibrary::resolve(QStringLiteral("dwmapi"),"DwmSetWindowAttribute"))) {
        const DWORD preference=2; // DWMWCP_ROUND
        setAttribute(hwnd,33,&preference,sizeof(preference)); // DWMWA_WINDOW_CORNER_PREFERENCE
    }
    SetWindowPos(hwnd,nullptr,0,0,0,0,SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    return true;
}
void WinLauncherChrome::ensureVisible(QQuickWindow *window) {
    if(!window) return;
    window->setVisible(true);
    // Launchers that supply SW_HIDE in STARTUPINFO consume the first show call.
    const auto hwnd=reinterpret_cast<HWND>(window->winId());
    if(!IsWindowVisible(hwnd)) ShowWindow(hwnd,SW_SHOWNOACTIVATE);
}
bool WinLauncherChrome::test(QQuickWindow *window) {
    if(!available()) return true;
    const auto hwnd=reinterpret_cast<HWND>(window->winId());
    constexpr LONG_PTR expected=WS_CAPTION|WS_THICKFRAME|WS_SYSMENU|WS_MINIMIZEBOX|WS_MAXIMIZEBOX;
    if((GetWindowLongPtr(hwnd,GWL_STYLE)&expected)!=expected) return false;
    RECT client{};
    if(!GetClientRect(hwnd,&client) || qAbs(client.right-qRound(window->width()*window->devicePixelRatio()))>1 ||
       qAbs(client.bottom-qRound(window->height()*window->devicePixelRatio()))>1) return false;
    const auto hit=[&](QPointF logical) {
        POINT p{qRound(logical.x()*window->devicePixelRatio()),qRound(logical.y()*window->devicePixelRatio())};
        ClientToScreen(hwnd,&p);
        return SendMessageW(hwnd,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y));
    };
    const auto *switcher=window->findChild<QQuickItem *>(QStringLiteral("WorkspaceSwitcher"));
    return switcher && hit({45,24})==HTCAPTION && hit({2,2})==HTTOPLEFT &&
        hit({window->width()/2.0,24})==HTCAPTION && hit({window->width()-18.0,24})==HTCLIENT &&
        hit(switcher->mapToScene(switcher->boundingRect().center()))==HTCLIENT;
}
#else
bool WinLauncherChrome::available() { return false; }
bool WinLauncherChrome::install(QQuickWindow *) { return false; }
bool WinLauncherChrome::test(QQuickWindow *) { return true; }
void WinLauncherChrome::ensureVisible(QQuickWindow *) {}
#endif

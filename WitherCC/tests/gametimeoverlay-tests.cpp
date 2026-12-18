#include "gametimeoverlay.h"
#include <QGuiApplication>
#include <QDir>
#include <QDebug>
#include <QElapsedTimer>
#include <QThread>
#include <windows.h>

#define CHECK(test) do { if(!(test)) {qWarning()<<"Overlay check failed:"<<__LINE__<<#test; return 1;} } while(false)

int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    CHECK(GameTimeOverlay::supported());
    CHECK(GameTimeOverlay::format(0)=="00:00:00" && GameTimeOverlay::format(7350)=="02:02:30");
    CHECK(GameTimeOverlay::format(360001)=="100:00:01");
    CHECK(GameTimeOverlay::placement({12,18,800,540},96,"02:02:30")==QRect(23,29,88,26));
    CHECK(GameTimeOverlay::placement({12,18,800,540},120,"02:02:30")==QRect(26,32,110,33));
    CHECK(GameTimeOverlay::placement({12,18,800,540},144,"02:02:30")==QRect(29,35,132,39));
    CHECK(GameTimeOverlay::placement({0,0,100,26},96,"02:02:30").isEmpty());
    const auto normal=GameTimeOverlay::render({88,26},96,"02:02:30");
    CHECK(qAlpha(normal.pixel(0,0))==0 && qAlpha(normal.pixel(5,13))==196);
    const auto next=GameTimeOverlay::render({88,26},96,"02:15:23");
    CHECK(normal!=next && qAlpha(next.pixel(0,0))==0);
    if(app.arguments().size()==2) {
        const QDir out(app.arguments().at(1));
        for(const int dpi:{96,120,144}) {
            const auto geom=GameTimeOverlay::placement({0,0,800,540},dpi,"02:02:30");
            CHECK(GameTimeOverlay::render(geom.size(),dpi,"02:02:30").save(out.filePath(QString("qt-%1.png").arg(dpi))));
        }
    }

    // Off-screen fixture windows: no mouse movement, keyboard input, or foreground changes.
    const HWND prevFocus=GetForegroundWindow();
    const int x=GetSystemMetrics(SM_XVIRTUALSCREEN)-900;
    const int y=GetSystemMetrics(SM_YVIRTUALSCREEN)-700;
    const auto h=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"Wither test game",
        WS_POPUP,x,y,768,520,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    CHECK(h);
    ShowWindow(h,SW_SHOWNOACTIVATE);
    HWND foreground=h;
    std::optional<GameTimeOverlay::Sample> selected;
    GameTimeOverlay overlay([&]{return selected;},[&]{return reinterpret_cast<quintptr>(foreground);});
    overlay.setEnabled(true);
    CHECK(!overlay.windowHandle()); // Unknown is not presented as zero.
    selected=GameTimeOverlay::Sample{GetCurrentProcessId()+1,7350};
    overlay.refresh();
    CHECK(!overlay.windowHandle()); // Wrong PID.
    selected=GameTimeOverlay::Sample{GetCurrentProcessId(),0};
    overlay.refresh();
    const auto badge=reinterpret_cast<HWND>(overlay.windowHandle());
    CHECK(IsWindowVisible(badge));
    const auto ex=GetWindowLongPtrW(badge,GWL_EXSTYLE);
    for(const auto flag:std::initializer_list<LONG_PTR>{WS_EX_LAYERED,WS_EX_TRANSPARENT,WS_EX_NOACTIVATE,WS_EX_TOOLWINDOW,WS_EX_TOPMOST}) CHECK(ex&flag);
    CHECK(SendMessageW(badge,WM_NCHITTEST,0,0)==HTTRANSPARENT && GetForegroundWindow()==prevFocus);
    RECT client{}, actual{};
    POINT pt{};
    CHECK(GetClientRect(h,&client)&&ClientToScreen(h,&pt)&&GetWindowRect(badge,&actual));
    const auto expected=GameTimeOverlay::placement({pt.x,pt.y,client.right-client.left,client.bottom-client.top},
        int(GetDpiForWindow(h)),"00:00:00");
    CHECK(expected==QRect(actual.left,actual.top,actual.right-actual.left,actual.bottom-actual.top));
    const auto badgeRect=[&] {
        RECT r{};
        GetWindowRect(badge,&r);
        return QRect(r.left,r.top,r.right-r.left,r.bottom-r.top);
    };
    const auto text=[&] {
        wchar_t title[128]{};
        GetWindowTextW(badge,title,128);
        return QString::fromWCharArray(title).section(' ',-1);
    };
    const auto waitFor=[&](auto predicate,int timeout) {
        QElapsedTimer wait;
        wait.start();
        while(!predicate() && wait.elapsed()<timeout) {
            app.processEvents();
            QThread::msleep(5);
        }
        return predicate();
    };
    // Inject no foreground or timer refresh: native tracking must beat the 1 s text tick.
    CHECK(SetWindowPos(h,nullptr,x+91,y+67,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER));
    CHECK(waitFor([&]{return badgeRect()==expected.translated(91,67);},450));
    CHECK(waitFor([&]{return text()=="00:00:01";},1600));
    CHECK(selected->seconds==0); // Display time advanced without changing a receipt.
    selected->seconds=7350;
    overlay.refresh();
    CHECK(IsWindowVisible(badge));
    CHECK(text()=="02:02:30");
    selected->seconds=7340; // A stale receipt must not make the display rewind.
    overlay.refresh();
    CHECK(text()=="02:02:30");
    CHECK(waitFor([&]{return text()=="02:02:31";},2200));
    const auto badgeAboveGame=[&] {
        for(auto w=GetWindow(h,GW_HWNDPREV); w; w=GetWindow(w,GW_HWNDPREV))
            if(w==badge) return true;
        return false;
    };
    // Borderless fullscreen can promote the game above other topmost windows.
    CHECK(SetWindowPos(h,HWND_TOPMOST,x,y,820,590,SWP_NOACTIVATE));
    CHECK(!badgeAboveGame());
    overlay.refresh();
    CHECK(IsWindowVisible(badge) && badgeAboveGame());
    // The game can promote itself again without moving or changing style/size.
    CHECK(SetWindowPos(h,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE));
    CHECK(!badgeAboveGame());
    CHECK(waitFor([&]{return badgeAboveGame();},1800));
    CHECK(GetForegroundWindow()==prevFocus);
    CHECK(SetWindowPos(h,HWND_NOTOPMOST,x,y,768,520,SWP_NOACTIVATE));
    CHECK(waitFor([&]{return badgeRect()==expected;},450));
    CHECK(IsWindowVisible(badge) && badgeAboveGame());
    qInfo()<<"Borderless enter, same-size topmost recovery, and return passed.";
    foreground=nullptr;
    overlay.refresh();
    CHECK(!IsWindowVisible(badge));
    foreground=h;
    overlay.refresh();
    CHECK(IsWindowVisible(badge));
    ShowWindow(h,SW_SHOWMINNOACTIVE);
    overlay.refresh();
    CHECK(IsIconic(h) && !IsWindowVisible(badge));
    ShowWindow(h,SW_SHOWNOACTIVATE);
    overlay.refresh();
    CHECK(IsWindowVisible(badge));
    overlay.setEnabled(false);
    CHECK(!IsWindowVisible(badge));
    overlay.setEnabled(true);
    CHECK(IsWindowVisible(badge));
    selected.reset(); // Account logout, or loss of the exact Java process.
    overlay.refresh();
    CHECK(!IsWindowVisible(badge));
    DestroyWindow(h);
    qInfo()<<"Overlay: real independent HWND, click-through and no activation; wrong PID, absent total, focus, minimized, settings and logout checks passed.";
}

#include "launchertray.h"
#include <QCryptographicHash>
#include <QFileInfo>
#include <QDir>
#include <QLocalSocket>
#include <QGuiApplication>
#include <QTimer>
#include <QElapsedTimer>
#include <QThread>
#include <QRegularExpression>
#ifdef Q_OS_WIN
#include <QWinEventNotifier>
#endif
#include <QCollator>
#include <QLocale>
#include <QSet>
#include <algorithm>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <cwchar>
#endif

QString LauncherWake::nameFor(const QString &root) {
    auto absolute=QFileInfo(root).canonicalFilePath();
    if(absolute.isEmpty()) return {};
#ifdef Q_OS_WIN
    absolute=absolute.toCaseFolded();
#endif
    QString identity=QDir::homePath()+QChar(0)+absolute;
#ifdef Q_OS_WIN
    DWORD session=0;
    if(!ProcessIdToSessionId(GetCurrentProcessId(),&session)) return {};
    identity+=QChar(0)+QString::number(session);
#endif
    const auto scope=identity.toUtf8();
    return QStringLiteral("Wither-restore-v1-")+QString::fromLatin1(QCryptographicHash::hash(scope,QCryptographicHash::Sha256).toHex());
}
bool LauncherWake::listenFor(const QString &root,std::function<void()> restore) {
    const auto name=nameFor(root);
    if(name.isEmpty() || isListening()) return false;
    setSocketOptions(QLocalServer::UserAccessOption);
    setMaxPendingConnections(4);
    if(!listen(name)) return false;
    connect(this,&QLocalServer::newConnection,this,[this,restore=std::move(restore)]{
        if(!hasPendingConnections()) return;
        while(auto *peer=nextPendingConnection()) {
            peer->abort();peer->deleteLater();
        }
        // The channel cannot make a command or transfer data. It only raises the window.
        restore();
    });
    return true;
}
bool LauncherWake::notify(const QString &root) {
    const auto name=nameFor(root);
    if(name.isEmpty()) return false;
#ifdef Q_OS_WIN
    QElapsedTimer age;age.start();
    do {
        QLocalSocket peer;
        peer.connectToServer(name,QIODevice::WriteOnly);
        if(peer.waitForConnected(120)) return true;
        QThread::msleep(40);
    } while(age.elapsed()<1300);
    return false;
#else
    QLocalSocket peer;
    peer.connectToServer(name,QIODevice::WriteOnly);
    return peer.waitForConnected(160);
#endif
}
#ifdef Q_OS_WIN
bool LauncherWake::observeShortcut(std::function<void()> restore) {
    const QString name=qEnvironmentVariable("WITHER_DESKTOP_WAKE_EVENT");
    if(!QRegularExpression(QStringLiteral(R"(\ALocal\\Wither\.Desktop\.Wake\.v1\.[0-9a-f]{64}\z)")).match(name).hasMatch()) return false;
    HANDLE native=OpenEventW(SYNCHRONIZE,FALSE,reinterpret_cast<const wchar_t *>(name.utf16()));
    if(!native) return false;
    auto held=std::shared_ptr<void>(native,[](void *event){CloseHandle(event);});
    auto *notify=new QWinEventNotifier(native,this);
    QObject::connect(notify,&QWinEventNotifier::activated,this,[held,restore=std::move(restore)]{restore();});
    return true;
}
#endif
struct LauncherTray::Native {
    explicit Native(LauncherTray &self):self(self) {}
    LauncherTray &self;
#ifdef Q_OS_WIN
    constexpr static UINT message=WM_APP+571;
    constexpr static UINT iconId=1;
    constexpr static UINT_PTR tag=571;
    HWND hwnd=nullptr;
    HICON icon=nullptr;
    UINT taskbarCreated=0;
    bool registered=false,menuOpen=false,english=false;
    NOTIFYICONDATAW data() const {
        NOTIFYICONDATAW result{};
        result.cbSize=sizeof(result);result.hWnd=hwnd;result.uID=iconId;
        return result;
    }
    bool add() {
        if(!hwnd || !icon) return false;
        auto d=data();
        d.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE|NIF_SHOWTIP;
        d.hIcon=icon;d.uCallbackMessage=message;
        std::wcsncpy(d.szTip,L"Wither",sizeof(d.szTip)/sizeof(d.szTip[0])-1);
        registered=Shell_NotifyIconW(NIM_ADD,&d);
        if(registered) {
            d.uVersion=NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION,&d);
        }
        return registered;
    }
    void tip(const wchar_t *text) {
        if(!registered) return;
        auto d=data();d.uFlags=NIF_TIP|NIF_SHOWTIP;std::wcsncpy(d.szTip,text,sizeof(d.szTip)/sizeof(d.szTip[0])-1);
        if(!Shell_NotifyIconW(NIM_MODIFY,&d)) registered=false;
    }
    void attach(QWindow *window) {
        if(!window || QGuiApplication::platformName()!="windows") return;
        hwnd=reinterpret_cast<HWND>(window->winId());
        if(!hwnd || !SetWindowSubclass(hwnd,dispatch,tag,reinterpret_cast<DWORD_PTR>(this))) {hwnd=nullptr;return;}
        icon=static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1),IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_DEFAULTCOLOR));
        taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
        add();
    }
    ~Native() {
        if(hwnd) {
            auto d=data();
            if(registered) Shell_NotifyIconW(NIM_DELETE,&d);
            RemoveWindowSubclass(hwnd,dispatch,tag);
        }
        if(icon) DestroyIcon(icon);
    }
    struct Target {bool server;QString id;};
    HMENU makeMenu(QList<Target> &targets) const {
        HMENU menu=CreatePopupMenu();
        if(!menu) return nullptr;
        for(const bool server:{true,false}) {
            auto sub=CreatePopupMenu();
            if(!sub) {DestroyMenu(menu);return nullptr;}
            const auto records=self.entries(server);
            int items=0;
            for(const auto &item:records) {
                const auto row=item.toMap();
                auto label=row.value("name").toString();
                label.replace('&',"&&");
                targets.append({server,row.value("id").toString()});
                const auto native=label.toStdWString();
                if(AppendMenuW(sub,MF_STRING,UINT_PTR(targets.size()+2),native.c_str())) ++items;
            }
            if(items==0) AppendMenuW(sub,MF_STRING|MF_GRAYED,0,english?L"Nothing added yet":L"Пока ничего не добавлено");
            if(!AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),
                   server ? (english?L"Servers":L"Серверы") : (english?L"Modpacks":L"Сборки"))) {
                DestroyMenu(sub);DestroyMenu(menu);return nullptr;
            }
        }
        constexpr UINT open=1,exit=2;
        AppendMenuW(menu,MF_STRING,open,english?L"Open Wither":L"Открыть Wither");
        AppendMenuW(menu,MF_STRING,exit,english?L"Close":L"Закрыть");
        SetMenuDefaultItem(menu,open,FALSE);
        return menu;
    }
    void showMenu() {
        if(menuOpen || !hwnd) return;
        QList<Target> targets;
        HMENU menu=makeMenu(targets);
        if(!menu) return;
        POINT at{};GetCursorPos(&at);
        SetForegroundWindow(hwnd);
        menuOpen=true;
        const auto cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,at.x,at.y,0,hwnd,nullptr);
        menuOpen=false;
        PostMessageW(hwnd,WM_NULL,0,0);
        DestroyMenu(menu);
        if(cmd==1) self.restore();
        else if(cmd==2) self.exitFromTray();
        else if(cmd>=3 && qsizetype(cmd-3)<targets.size()) {
            const auto target=targets.at(cmd-3);
            self.openEntry(target.server,target.id);
        } else {auto d=data();Shell_NotifyIconW(NIM_SETFOCUS,&d);}
    }
    static LRESULT CALLBACK dispatch(HWND hwnd,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR context) {
        auto *native=reinterpret_cast<Native *>(context);
        if(m==WM_NCDESTROY) {
            auto d=native->data();
            if(native->registered) Shell_NotifyIconW(NIM_DELETE,&d);
            native->registered=false;native->hwnd=nullptr;
            RemoveWindowSubclass(hwnd,dispatch,tag);
        } else if(native->taskbarCreated && m==native->taskbarCreated) {
            native->registered=false;
            if(!native->add() && native->self.hidden_) QTimer::singleShot(0,&native->self,[native]{native->self.restore();});
        } else if(m==message && (HIWORD(lp)==iconId || wp==iconId)) {
            switch(LOWORD(lp)) {
            case WM_LBUTTONDBLCLK:case NIN_KEYSELECT:
                QTimer::singleShot(0,&native->self,[native]{native->self.restore();});return 0;
            case WM_CONTEXTMENU:case WM_RBUTTONUP:
                QTimer::singleShot(0,&native->self,[native]{native->showMenu();});return 0;
            }
        }
        return DefSubclassProc(hwnd,m,wp,lp);
    }
#else
    void attach(QWindow *) {}
    bool registered=false;
#endif
};

LauncherTray::LauncherTray(QWindow *window,Mode mode,std::function<void()> markHint,std::function<bool()> seenHint)
    :native_(std::make_unique<Native>(*this)),window_(window),markHint_(std::move(markHint)),
      seenHint_(std::move(seenHint)),mode_(mode) {
    if(mode_==Mode::Native) native_->attach(window);
}
LauncherTray::~LauncherTray()=default;
bool LauncherTray::available() const {
    return mode_==Mode::TestAvailable || (mode_==Mode::Native && native_->registered);
}
void LauncherTray::setEntries(Records records,OpenEntry open) {
    records_=std::move(records);open_=std::move(open);
}
QVariantList LauncherTray::entries(bool server) const {
    QVariantList list;
    if(!records_) return list;
    QSet<QString> seen;
    for(const auto &item:records_(server)) {
        const auto row=item.toMap();
        const auto id=row.value("id").toString();
        const auto name=row.value("name").toString().simplified();
        if(id.isEmpty() || name.isEmpty() || seen.contains(id)) continue;
        seen.insert(id);
        list.append(QVariantMap{{"id",id},{"name",name}});
    }
    QCollator collator(english_ ? QLocale(QLocale::English) : QLocale(QLocale::Russian));
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(list.begin(),list.end(),[&](const auto &a,const auto &b){
        const auto left=a.toMap(),right=b.toMap();
        const auto order=collator.compare(left.value("name").toString(),right.value("name").toString());
        return order<0 || (order==0 && left.value("id").toString()<right.value("id").toString());
    });
    return list;
}
bool LauncherTray::openEntry(bool server,const QString &id) {
    if(!open_ || id.isEmpty()) return false;
    const auto fresh=entries(server);
    if(std::none_of(fresh.cbegin(),fresh.cend(),[&](const auto &row){return row.toMap().value("id").toString()==id;}))
        return false;
    restore();
    return !hasDialog() && open_(server,id);
}
bool LauncherTray::testNativeMenu() const {
#ifdef Q_OS_WIN
    QList<Native::Target> targets;
    auto menu=native_->makeMenu(targets);
    if(!menu) return false;
    bool ok=GetMenuItemCount(menu)==4 && GetMenuItemID(menu,2)==1 && GetMenuItemID(menu,3)==2;
    qsizetype size=0;
    for(int i=0;i<2;++i) {
        const auto sub=GetSubMenu(menu,i);
        const auto expected=entries(i==0);
        ok &= sub && GetMenuItemCount(sub)==qMax(qsizetype(1),expected.size());
        for(qsizetype j=0;ok && j<expected.size();++j) {
            const auto command=GetMenuItemID(sub,int(j));
            ok &= command==size+3 && size<targets.size() && targets[size].server==(i==0) &&
                targets[size].id==expected[j].toMap().value("id").toString();
            ++size;
        }
    }
    DestroyMenu(menu);
    return ok && size==targets.size();
#else
    return true;
#endif
}
void LauncherTray::setLanguage(bool english) {
    english_=english;
#ifdef Q_OS_WIN
    native_->english=english;
#else
    Q_UNUSED(english);
#endif
}
bool LauncherTray::hasDialog() const {
    if(!window_) return false;
    for(const auto *other:QGuiApplication::topLevelWindows())
        if(other!=window_ && other->isVisible() && other->transientParent()==window_) return true;
    for(const auto *child:window_->findChildren<QObject *>()) {
        const auto *meta=child->metaObject();
        if(meta->indexOfProperty("opened")>=0 && meta->indexOfProperty("modal")>=0 &&
           child->property("visible").toBool() && child->property("modal").toBool()) return true;
    }
    return false;
}
namespace {
// QWindow::visibility() reports Minimized even if the native presentation
// is still maximized or fullscreen underneath it.
QWindow::Visibility restoredVisibility(const QWindow &window) {
    const auto state=window.windowStates();
    if(state.testFlag(Qt::WindowFullScreen)) return QWindow::FullScreen;
    if(state.testFlag(Qt::WindowMaximized)) return QWindow::Maximized;
    return QWindow::Windowed;
}
}
bool LauncherTray::hideToTray(bool hint,bool english) {
    if(!window_ || !available() || exiting_ || hasDialog()) return false;
    if(hidden_ && !window_->isVisible()) return true;
    const bool announce=hint && !announced_ && !seenHint_();
#ifdef Q_OS_WIN
    native_->english=english;
    if(mode_==Mode::Native) native_->tip(announce
        ? (english ? L"Wither · Double-click to open" : L"Wither · Двойной клик, чтобы открыть") : L"Wither");
    if(!available()) return false;
#endif
    if(announce) {announced_=true;markHint_();}
    presentation_=restoredVisibility(*window_);
    hidden_=true;window_->hide();
    return true;
}
void LauncherTray::restore() {
    if(!window_) return;
#ifdef Q_OS_WIN
    if(mode_==Mode::Native) native_->tip(L"Wither");
#endif
    if(hidden_) {
        hidden_=false;
        window_->setVisibility(presentation_);
    } else if(!window_->isVisible() || window_->visibility()==QWindow::Minimized) {
        window_->setVisibility(restoredVisibility(*window_));
    }
    QWindow *target=window_.data();
    for(const auto &candidate:QGuiApplication::topLevelWindows())
        if(candidate->isVisible() && candidate->transientParent()==target) target=candidate;
    target->raise();
    target->requestActivate();
#ifdef Q_OS_WIN
    if(mode_==Mode::Native && !target->isActive()) FlashWindow(reinterpret_cast<HWND>(window_->winId()),TRUE);
#endif
}
bool LauncherTray::exitFromTray() {
    if(!window_ || exiting_) return false;
    restore();
    if(hasDialog()) return false;
    exiting_=true;
    const auto result=window_->close();
    exiting_=false;
    return result;
}

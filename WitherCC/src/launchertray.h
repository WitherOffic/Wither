#pragma once
#include <QObject>
#include <QPointer>
#include <QLocalServer>
#include <QWindow>
#include <QVariantList>
#include <functional>
#include <memory>

class LauncherWake final : public QLocalServer {
public:
    bool listenFor(const QString &root,std::function<void()> restore);
    static bool notify(const QString &root);
#ifdef Q_OS_WIN
    bool observeShortcut(std::function<void()> restore);
#endif
private:
    static QString nameFor(const QString &root);
};

class LauncherTray final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool explicitExit READ explicitExit)
public:
    enum class Mode { Native, TestAvailable, TestUnavailable };
    LauncherTray(QWindow *window,Mode mode,std::function<void()> markHint,std::function<bool()> seenHint);
    ~LauncherTray() override;
    bool available() const;
    bool explicitExit() const { return exiting_; }
    Q_INVOKABLE bool hasDialog() const;
    Q_INVOKABLE void setLanguage(bool english);
    void setPendingWork(std::function<bool()> check) { pendingWork_=std::move(check); }
    using Records=std::function<QVariantList(bool)>;
    using OpenEntry=std::function<bool(bool,const QString &)>;
    void setEntries(Records records,OpenEntry open);
    QVariantList entries(bool server) const;
    bool openEntry(bool server,const QString &id);
    bool testNativeMenu() const;
    Q_INVOKABLE bool workPending() const { return pendingWork_ && pendingWork_(); }
    Q_INVOKABLE bool hideToTray(bool hint,bool english);
    Q_INVOKABLE void restore();
    Q_INVOKABLE bool exitFromTray();
private:
    struct Native;
    std::unique_ptr<Native> native_;
    QPointer<QWindow> window_;
    std::function<void()> markHint_;
    std::function<bool()> seenHint_,pendingWork_;
    Mode mode_;
    Records records_;
    OpenEntry open_;
    bool english_=false;
    QWindow::Visibility presentation_=QWindow::Windowed;
    bool announced_=false,exiting_=false,hidden_=false;
};

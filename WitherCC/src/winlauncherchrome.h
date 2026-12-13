#pragma once
class QQuickWindow;
namespace WinLauncherChrome {
bool available();
bool install(QQuickWindow *);
bool test(QQuickWindow *);
void ensureVisible(QQuickWindow *);
}

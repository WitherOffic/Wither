#pragma once
#include <QString>
#include <QStringList>
#include <functional>
struct ContentTransfer;
namespace PackLanSend {
bool available();
QStringList addresses();
QString serve(const QString &address,const QString &archive,const QString &title,int mods,ContentTransfer &meter,
              const std::function<void(const QString &)> &publish);
struct InternetEndpoint {
    QString bindAddress,publicAddress;
    quint16 localPort=0,publicPort=0;
};
QStringList internetAddresses();
bool validInternetEndpoint(const InternetEndpoint &endpoint);
QString serveInternet(const InternetEndpoint &endpoint,const QString &archive,const QString &title,int mods,
                      ContentTransfer &meter,const std::function<void(const QString &)> &publish);
#ifdef WITHER_DIRECT_TEST
QString serveInternetFixture(quint16 port,const QString &archive,const QString &title,int mods,
                             ContentTransfer &meter,const std::function<void(const QString &)> &publish);
#endif
}
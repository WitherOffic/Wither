#pragma once
#include "serveraddoncatalog.h"

namespace ServerCurseForge {
using Target=ServerAddonCatalog::Target;
using Read=ServerAddonCatalog::Read;
struct File {
    int project=0,id=0;
    QString name;
    qint64 size=0;
    QByteArray hash;
    QDateTime date;
    QList<int> required;
    bool conflict=false,restricted=false;
};
struct Result { QString error; QVariantList projects; QList<File> files; };
bool keyAvailable();
Read manualApi(QNetworkAccessManager &,QDeadlineTimer &);
Result search(const Target &,const QString &,const Read &,ContentTransfer &);
Result releases(const Target &,int,const Read &,ContentTransfer &);
Result plan(const Target &,int,int,const Read &,ContentTransfer &);
ServerAddonImport::Result prepare(const QString &root,const QString &profile,const QString &dir,const QString &loader,
    const Target &,const QList<File> &,const QUrl &,ContentTransfer &);
}

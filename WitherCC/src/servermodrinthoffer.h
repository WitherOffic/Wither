#pragma once
#include <QUrl>
#include <QStringList>
namespace ServerModrinth {
struct Offer {
    QString error,link,title,release,id,project;
    QUrl archive;
    QStringList games,loaders;
    QString digest, filename;
    qint64 size=0;
};
}

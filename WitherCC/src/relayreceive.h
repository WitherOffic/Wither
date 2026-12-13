#pragma once
#include "relaycode.h"
#include "contenttransfer.h"
#include <QUrl>

namespace PackShareImport { struct Prepared; }

namespace RelayReceive {
using Chunk = std::function<int(int,qint64,QByteArray &,ContentTransfer &)>;
bool available();
PackShareImport::Prepared preparePack(const RelayCode::Ticket &,const QString &libraryRoot,const Chunk &,ContentTransfer &);
struct Picture { QByteArray original; QString source,format,error; };
Picture picture(const RelayCode::Ticket &code,const Chunk &read,ContentTransfer &task);
QString savePicture(const Picture &picture,const QUrl &destination,ContentTransfer &task);
QString save(const RelayCode::Ticket &code,const QUrl &destination,const Chunk &read,ContentTransfer &task);
}


#include "../src/witherhttp.h"
#include "../src/relayuploadhttp.h"
#include "../src/relayreceive.h"
#include "../src/chatpage.h"
#include "../src/packshareimport.h"
#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto a=app.arguments();
    if(a.size()!=9) return 2;
    const auto mode=a[1],kind=a[5],label=a[6],path=a[7];
    const QUrl origin(a[2]);
    const auto bearer=a[3].toLatin1();
    const QUuid peer(a[4]);
    const QUuid nonce(a[8]);
    const bool pack=kind=="zip";
    if(!WitherHttp::loopback(origin) || origin.host()!="127.0.0.1" || origin.port()<1 ||
       origin.path()!="/" || origin.hasQuery() || origin.hasFragment() || !bearer.startsWith("local-") ||
       peer.isNull() || nonce.isNull() || (!pack && kind!="png" && kind!="jpeg")) return 3;
    WitherHttp::Api api(origin);
    if(mode=="send" || mode=="cancel-send") {
        QFile input(path);
        if(!input.open(QIODevice::ReadOnly)) return 4;
        QJsonObject view{{"Name",pack?QStringLiteral("Interop fixture"):QFileInfo(path).fileName()},
            {"ModCount",0},{"Folders",pack?QJsonArray{"config"}:QJsonArray{}}};
        if(!pack) view.insert("Kind","screenshot");
        auto transport=RelayUploadHttp::loopbackFixture(origin,bearer);
        ContentTransfer upload;
        if(mode=="cancel-send") {
            const auto put=transport.put;
            transport.put=[put](const QUrl &u,const QByteArray &t,const QByteArray &id,int index,
                                const QByteArray &data,ContentTransfer &m) {
                if(index==1) {m.cancel();return 0;}
                return put(u,t,id,index,data,m);
            };
        }
        const auto sent=RelayUpload::send(input,input.size(),view,transport,upload);
        if(mode=="cancel-send") return !sent && upload.cancelled() && sent.code.isEmpty()?0:5;
        if(!sent) {std::fprintf(stderr,"%s\n",qUtf8Printable(sent.error));return 6;}
        ContentTransfer chat;
        auto message=api.sendChat(peer,nonce,label,bearer,chat,sent.code);
        if(message.status==503) message=api.sendChat(peer,nonce,label,bearer,chat,sent.code);
        if(!message.ok || !message.body["message"].toObject()["mine"].toBool() ||
           message.body["message"].toObject()["share_code"].toString()!=sent.code) return 7;
        return 0;
    }
    ContentTransfer chat;
    const auto history=api.readChat(peer,0,bearer,chat);
    if(mode=="denied") return history.status==403?0:8;
    const auto page=parseChatPage(history.body,0);
    if(!history.ok || !page) return 9;
    QString codeText;
    int matches=0;
    for(const auto &row:page->lines) {
        const auto view=row.toMap();
        if(view.value("text")!=label) continue;
        if(view.value("mine").toBool() || view.contains("share_code")) return 10;
        codeText=page->attachments.value(view.value("attachmentId").toString());
        ++matches;
    }
    const auto parsed=RelayCode::parse(codeText);
    if(matches!=1 || !parsed || parsed->screenshot==pack) return 11;
    const auto info=api.read(WitherHttp::Read::TransferConfig,bearer,chat);
    const QUrl data(info.body["origin"].toString());
    if(!info.ok || data!=origin) return 12;
    const auto read=[&](int index,qint64 count,QByteArray &bytes,ContentTransfer &meter) {
        if(mode=="cancel" && index==1) {meter.cancel();return 0;}
        return api.relayChunk(data,parsed->bearer,parsed->id,index,count,bytes,meter);
    };
    ContentTransfer download;
    const auto destination=QUrl::fromLocalFile(path);
    QString error;
    if(pack) {
        if(mode=="import") {
            const auto root=QFileInfo(path).absolutePath();
            auto prepared=RelayReceive::preparePack(*parsed,root,read,download);
            if(!prepared.error.isEmpty() || !prepared.stage || prepared.game!="1.20.1") return 13;
            QFile expected(prepared.stage->filePath("instance/game/config/sample.txt"));
            if(!expected.open(QIODevice::ReadOnly) || expected.readAll()!="preserve these settings") return 14;
            expected.close();
            // The test principle is the same as the app: only explicit successful commit consumes a ZIP.
            if(!PackShareImport::directoryMove(prepared.stage->filePath("instance"),path)) return 15;
            ContentTransfer mark;
            return api.relayComplete(data,parsed->bearer,parsed->id,mark)?0:16;
        }
        error=RelayReceive::save(*parsed,destination,read,download);
    } else {
        const auto picture=RelayReceive::picture(*parsed,read,download);
        if(!picture.error.isEmpty()) error=picture.error;
        else if(picture.format!=kind || !picture.source.startsWith("data:image/png;base64,")) return 17;
        else {
            ContentTransfer save;
            error=RelayReceive::savePicture(picture,destination,save);
        }
    }
    if(mode=="cancel") return download.cancelled() && !error.isEmpty() && !QFile::exists(path)?0:18;
    if(mode=="reject") {
        if(error.isEmpty() || QFile::exists(path)) return 19;
        std::puts(qUtf8Printable(error));
        return 0;
    }
    if(!error.isEmpty()) {std::fprintf(stderr,"%s\n",qUtf8Printable(error));return 20;}
    return mode=="receive"?0:21;
}

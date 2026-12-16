#include "../src/worldzip.h"
#include <QTemporaryFile>
#include <QtEndian>
#include <cstring>

struct Row { QByteArray path; quint16 flags=0; };
template <typename T> void put(QByteArray &b,int at,T value) {
    qToLittleEndian(value,b.data()+at);
}
static bool inspect(const QList<Row> &rows,bool world=false) {
    QByteArray contents,central;
    for(const auto &[name,flags]:rows) {
        QByteArray a(30,'\0'),c(46,'\0');
        put(a,0,quint32(0x04034b50)); put(a,6,flags); put(a,26,quint16(name.size()));
        put(c,0,quint32(0x02014b50)); put(c,8,flags); put(c,28,quint16(name.size()));
        put(c,42,quint32(contents.size()));
        contents+=a+name; central+=c+name;
    }
    const auto offset=contents.size(); contents+=central;
    QByteArray end(22,'\0');put(end,0,quint32(0x06054b50));put(end,8,quint16(rows.size()));
    put(end,10,quint16(rows.size()));put(end,12,quint32(central.size()));put(end,16,quint32(offset));contents+=end;
    QTemporaryFile f;
    if(!f.open() || f.write(contents)!=contents.size() || !f.flush()) return false;
    WorldZip::Layout out;ContentTransfer transfer;
    return WorldZip::inspect(f,out,transfer,world);
}
int main(int argc,char **argv) {
    if(argc>1) {
        for(int i=1;i<argc;++i) {
            QFile f(QString::fromLocal8Bit(argv[i]));
            WorldZip::Layout out;ContentTransfer transfer;
            if(!f.open(QIODevice::ReadOnly) || !WorldZip::inspect(f,out,transfer,false)) return 20;
        }
    }
    const auto legacy=QByteArray::fromHex("8ca8e02e747874");
    const auto modern=QStringLiteral("\u041c\u0438\u0440.txt").toUtf8();
    if(WorldZip::archiveName(legacy,0,0,true)!=QString::fromUtf8(modern)) return 1;
    if(!inspect({{legacy}}) || inspect({{legacy,0x0800}})) return 2;
    if(inspect({{legacy},{modern,0x0800}})) return 3;
    if(inspect({{"../"+legacy}})) return 4;
    const auto decorated=QByteArray("Pack/resourcepacks/")+char(0x15)+"eColor.zip";
    const auto section=QStringLiteral("Pack/resourcepacks/\u00a7eColor.zip").toUtf8();
    if(!inspect({{decorated}}) || inspect({{decorated,0x0800}}) || inspect({{decorated},{section,0x0800}})) return 5;
    if(inspect({{QByteArray("Pack/mods/")+char(0x15)+"eColor.jar"}})) return 6;
    if(inspect({{QByteArray("Pack/resourcepacks/")+char(0x15)+"zColor.zip"}})) return 7;
    if(!WorldZip::archiveName(legacy,0,3,true).isEmpty() ||
       !WorldZip::archiveName(legacy,0,0,false).isEmpty()) return 8;
    return 0;
}
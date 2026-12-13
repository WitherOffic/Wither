#pragma once
#include "packshareimport.h"
#include "modmetadata.h"
#include <QMap>
#include <QVariantMap>

namespace PackComparison {
struct Row { QString path, absolute; qint64 size; QDateTime modified; };
constexpr qint64 maxWork=16LL*1024*1024*1024;
inline QString cancelled() { return QStringLiteral("Сравнение отменено."); }
inline QString index(const QString &game,QMap<QString,Row> &rows,ContentTransfer &meter,qint64 &bytes) {
    if(game.isEmpty() || !PackFiles::plainDirectoryTree(game))
        return QStringLiteral("У одной из сборок пока нет локальной папки игры.");
    const auto invalid=QStringLiteral("Не удалось прочитать список файлов сборки: недоступная папка, ссылка или совпадающие имена.");
    const auto large=QStringLiteral("Сборки превышают лимит сравнения: 50 000 файлов и 16 ГиБ суммарно.");
    int walked=0;
    const auto visit=[&](auto &&self,const QString &sub,int depth)->QString {
        const auto absolute=QDir(game).filePath(sub);
        if(depth>32 || !PackFiles::plainDirectoryTree(absolute) || !QFileInfo(absolute).isReadable()) return invalid;
        QDirIterator entries(absolute,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
        while(entries.hasNext()) {
            if(meter.cancelled()) return cancelled();
            entries.next();
            if(++walked>50000) return large;
            const auto info=entries.fileInfo();
            const auto name=info.fileName();
            if(PackShareZip::privateName(name)) continue;
            const auto rel=sub+"/"+name;
            if(rel.size()>800 || !WorldZip::safeName(name) || PackFiles::redirected(info)) return invalid;
            if(info.isDir()) {
                const auto reason=self(self,rel,depth+1);
                if(!reason.isEmpty()) return reason;
                continue;
            }
            if(sub.startsWith("mods",Qt::CaseInsensitive) && !name.endsWith(".jar",Qt::CaseInsensitive)) continue;
            const auto key=WorldZip::portableKey(rel);
            if(!info.isFile() || rows.contains(key)) return invalid;
            const qint64 size=info.size();
            if(size<0 || size>maxWork-bytes) return large;
            bytes+=size;
            rows.insert(key,{rel,info.absoluteFilePath(),size,info.lastModified()});
        }
        return {};
    };
    QDirIterator dirs(game,QDir::Dirs|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
    QSet<QString> categories;
    while(dirs.hasNext()) {
        if(meter.cancelled()) return cancelled();
        dirs.next();
        const auto name=dirs.fileName();
        const auto key=name.toCaseFolded();
        if(key!="mods" && key!="config" && key!="defaultconfigs") continue;
        if(categories.contains(key)) return invalid;
        categories.insert(key);
        const auto reason=visit(visit,name,1);
        if(!reason.isEmpty()) return reason;
    }
    return {};
}
inline QByteArray digest(const Row &row,ContentTransfer &meter) {
    const auto stable=[&]{
        const QFileInfo f(row.absolute);
        return f.isFile() && !PackFiles::redirected(f) && PackFiles::plainDirectoryTree(f.absolutePath()) &&
            f.size()==row.size && f.lastModified()==row.modified;
    };
    QFile f(row.absolute);
    if(meter.cancelled() || !stable() || !f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash sha(QCryptographicHash::Sha256);
    QByteArray buf(128*1024,Qt::Uninitialized);
    qint64 remaining=row.size;
    while(remaining>0 && !meter.cancelled()) {
        const auto n=f.read(buf.data(),qMin<qint64>(buf.size(),remaining));
        if(n<=0) return {};
        sha.addData(QByteArrayView(buf.constData(),n));
        remaining-=n; meter.copied.fetch_add(n);
    }
    return !remaining && !meter.cancelled() && f.atEnd() && stable() ? sha.result() : QByteArray{};
}
inline QVariantMap run(const QString &a,const QString &b,const QVariantMap &other,ContentTransfer &meter) {
    const auto fail=[](const QString &e){return QVariantMap{{"error",e}};};
    QMap<QString,Row> left,right;
    qint64 total=0;
    auto problem=index(a,left,meter,total);
    if(problem.isEmpty()) problem=index(b,right,meter,total);
    if(!problem.isEmpty()) return fail(problem);
    QStringList names=left.keys();
    for(auto it=right.cbegin();it!=right.cend();++it) if(!left.contains(it.key())) names.append(it.key());
    std::sort(names.begin(),names.end());
    qint64 toHash=0;
    for(const auto &name:names) {
        const auto x=left.constFind(name), y=right.constFind(name);
        if(x!=left.cend() && y!=right.cend() && x->size==y->size) toHash+=x->size+y->size;
    }
    meter.copied=0; meter.expected=toHash;
    QVariantList rows;
    int counts[3]{}, budgets[3]{600,600,600}, metadataBudget=160;
    const auto version=[&](const Row *f,int kind){
        if(!f || kind!=1 || metadataBudget<=0 || f->size>32*1024*1024) return QString{};
        --metadataBudget;
        return ModMetadata::read(QFileInfo(f->absolute)).version;
    };
    for(const auto &name:names) {
        if(meter.cancelled()) return fail(cancelled());
        const auto x=left.constFind(name),y=right.constFind(name);
        const Row *mine=x==left.cend()?nullptr:&x.value(), *theirs=y==right.cend()?nullptr:&y.value();
        if(mine && theirs && mine->size==theirs->size) {
            const auto leftHash=digest(*mine,meter),rightHash=digest(*theirs,meter);
            if(leftHash.isEmpty() || rightHash.isEmpty())
                return fail(meter.cancelled()?cancelled():QStringLiteral("Один из файлов изменился или не читается. Повтори сравнение."));
            if(leftHash==rightHash) continue;
        }
        const int kind=name.startsWith("mods/")?1:2;
        ++counts[0]; ++counts[kind];
        const bool inAll=budgets[0]-->0, inCategory=budgets[kind]-->0;
        if(!inAll && !inCategory) continue;
        const auto mineVersion=version(mine,kind), theirVersion=version(theirs,kind);
        const QString mark=mine && theirs?QStringLiteral("≠"):theirs?QStringLiteral("+"):QStringLiteral("−");
        rows.append(QVariantMap{{"kind",kind},{"mark",mark},{"path",mine?mine->path:theirs->path},
            {"inAll",inAll},{"inCategory",inCategory},{"yoursVersion",mineVersion},{"friendVersion",theirVersion}});
    }
    return {{"other",other},{"rows",rows},{"all",counts[0]},{"mods",counts[1]},{"configs",counts[2]}};
}
}

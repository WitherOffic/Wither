#include "serverlibraryrepair.h"
#include "packmodstaging_p.h"
#include "packreadiness.h"
#include <QStorageInfo>
#include <QThread>
#include <vector>

namespace ServerLibraryRepair {
namespace {
namespace Staging=PackModInstall::Staging;
namespace Journal=PackModInstall::Journal;
constexpr qint64 maxFile=512LL<<20,maxBatch=2LL<<30;
constexpr int maxFiles=256;
const auto cancelled=QStringLiteral("Восстановление библиотек отменено. Java не запускалась.");

struct File {
    QString relative;
    QUrl url;
    qint64 size=0;
    QByteArray sha512,sha256,sha1;
};

bool digest(const QJsonObject &artifact,const QString &key,int length,QByteArray &value) {
    if(!artifact.contains(key)) return true;
    const auto text=artifact[key].toString().toLatin1();
    value=QByteArray::fromHex(text);
    return text.size()==length && value.toHex()==text.toLower();
}

QString catalogueFiles(const ServerLoader::Plan &plan,const QJsonObject &doc,
                       QList<File> &files,qint64 &total) {
    const auto rows=doc["libraries"].toArray();
    if(doc["Loader"].toString()!=plan.family || doc["Minecraft"].toString()!=plan.game ||
       doc["LoaderVersion"].toString()!=plan.build || rows.isEmpty() || rows.size()>4096)
        return QStringLiteral("Не получен проверенный каталог библиотек для %1 %2 и Minecraft %3.")
            .arg(plan.family,plan.build,plan.game);

    QHash<QString,QString> wanted;
    QSet<QString> found;
    for(const auto &rel:plan.missing) {
        const auto key=WorldZip::portableKey(rel);
        if(wanted.contains(key)) return QStringLiteral("Конфликт имён библиотек %1.").arg(rel);
        wanted.insert(key,rel);
    }
    const auto shim="forge-"+plan.game+"-"+plan.build+"-shim.jar";
    const auto shimPath="net/minecraftforge/forge/"+plan.game+"-"+plan.build+"/"+shim;
    for(const auto &row:rows) {
        const auto library=row.toObject();
        const auto artifact=library["downloads"].toObject()["artifact"].toObject();
        const auto path=artifact["path"].toString();
        const auto rel=plan.family=="Forge" && path==shimPath && wanted.contains(shim)?shim:"libraries/"+path;
        const auto key=WorldZip::portableKey(rel);
        if(!wanted.contains(key)) continue;
        if(found.contains(key) || wanted.value(key)!=rel || path.isEmpty() ||
           PackReadiness::mavenJar(library["name"].toString())!=path)
            return QStringLiteral("Неоднозначная запись каталога для %1.").arg(rel);
        found.insert(key);
        const auto url=artifact["url"].toString();
        if(url!="https://libraries.minecraft.net/"+path && url!="https://repo.maven.apache.org/maven2/"+path &&
           !(plan.family=="Forge" && url=="https://maven.minecraftforge.net/"+path) &&
           !(plan.family=="NeoForge" && url=="https://maven.neoforged.net/releases/"+path))
            return QStringLiteral("Недопустимый адрес библиотеки %1.").arg(rel);
        File file;
        file.relative=rel;
        file.url=QUrl(url,QUrl::StrictMode);
        file.size=artifact["size"].toInteger(-1);
        if(file.size<22 || file.size>maxFile || file.size>maxBatch-total)
            return QStringLiteral("Недопустимый размер библиотеки %1 или всего набора.").arg(rel);
        if(!digest(artifact,"sha512",128,file.sha512) || !digest(artifact,"sha256",64,file.sha256) ||
           !digest(artifact,"sha1",40,file.sha1) || (file.sha512.isEmpty() && file.sha256.isEmpty()))
            return QStringLiteral("Нужна корректная SHA-256 или SHA-512 из доверенного каталога для %1.").arg(rel);
        total+=file.size;
        files.append(file);
    }
    for(const auto &rel:plan.missing)
        if(!found.contains(WorldZip::portableKey(rel)))
            return QStringLiteral("Библиотека %1 отсутствует в официальном каталоге этой версии.").arg(rel);
    return {};
}

QString verify(QFile &file,const File &expected,ContentTransfer &task,qint64 &expanded) {
    if(!Journal::sync(file) || !file.seek(0) || file.size()!=expected.size)
        return QStringLiteral("Размер файла не совпадает с каталогом.");
    QCryptographicHash sha512(QCryptographicHash::Sha512),sha256(QCryptographicHash::Sha256),sha1(QCryptographicHash::Sha1);
    for(qint64 left=expected.size;left>0;) {
        if(task.cancelled()) return cancelled;
        const auto part=file.read(qMin<qint64>(left,128*1024));
        if(part.isEmpty()) return QStringLiteral("Ошибка чтения загруженного файла.");
        if(!expected.sha512.isEmpty()) sha512.addData(part);
        if(!expected.sha256.isEmpty()) sha256.addData(part);
        if(!expected.sha1.isEmpty()) sha1.addData(part);
        left-=part.size();
    }
    if(!expected.sha512.isEmpty() && sha512.result()!=expected.sha512) return QStringLiteral("Не совпала SHA-512.");
    if(!expected.sha256.isEmpty() && sha256.result()!=expected.sha256) return QStringLiteral("Не совпала SHA-256.");
    if(!expected.sha1.isEmpty() && sha1.result()!=expected.sha1) return QStringLiteral("Не совпала SHA-1.");
    WorldZip::Layout layout;
    if(!WorldZip::inspect(file,layout,task,false) || !Staging::hasJarContent(layout) ||
       layout.payloadBytes>WorldZip::ByteLimit-expanded || !WorldZip::verifyWorldPayload(file,layout,task))
        return QStringLiteral("Библиотека не прошла проверку JAR.");
    expanded+=layout.payloadBytes;
    return {};
}

bool ensureParents(const QDir &root,const QString &relative,QStringList &created) {
    QString parent=root.absolutePath();
    if(!PackFiles::plainDirectoryTree(parent)) return false;
    const auto parts=relative.split('/');
    for(int i=0;i<parts.size()-1;++i) {
        parent+="/"+parts[i];
        const QFileInfo dir(parent);
        if(PackFiles::redirected(dir)) return false;
        if(!dir.exists()) {
            if(!QDir().mkdir(parent)) return false;
            created.prepend(parent);
        }
        if(!PackFiles::plainDirectoryTree(parent)) return false;
    }
    return true;
}
}

struct Batch::State {
    std::unique_ptr<QTemporaryDir> temp;
    std::vector<std::unique_ptr<Staging::Staged>> items;
    QStringList created;

    bool discard() {
        bool ok=true;
        for(auto it=items.rbegin();it!=items.rend();++it) if(!(*it)->discard()) ok=false;
        items.clear();
        for(const auto &dir:created) if(PackFiles::plainDirectoryTree(dir)) QDir().rmdir(dir);
        created.clear();
        return ok;
    }
    ~State() {discard();}
};
Batch::Batch()=default;
Batch::~Batch()=default;
void Batch::abandon() {state_.reset();}

QString Batch::stage(const QDir &root,const ServerLoader::Plan &plan,const Source &source,
                     ContentTransfer &task,QThread *owner) {
    if(!source || !plan.exactBuild || plan.missing.isEmpty() || plan.missing.size()>maxFiles)
        return QStringLiteral("Нет точного плана восстановления или превышен лимит библиотек.");
    if(task.cancelled()) return cancelled;
    const auto doc=source.catalogue(plan.family,plan.game,plan.build,task);
    if(task.cancelled()) return cancelled;
    qint64 total=0,expanded=0,done=0;
    QList<File> files;
    const auto problem=catalogueFiles(plan,doc,files,total);
    if(!problem.isEmpty()) return problem;
    const QStorageInfo disk(root.absolutePath());
    if(disk.isValid() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<total+(16LL<<20))
        return QStringLiteral("Недостаточно места для восстановления библиотек.");
    if(!PackFiles::plainDirectoryTree(root.absolutePath())) return QStringLiteral("Каталог сервера изменился.");
    auto state=std::make_unique<State>();
    state->temp=std::make_unique<QTemporaryDir>(root.filePath(".wither-libraries-XXXXXX"));
    if(!state->temp->isValid()) return QStringLiteral("Не удалось создать временную папку библиотек.");
    task.expected=total;
    for(const auto &file:files) {
        if(task.cancelled()) return cancelled;
        const ModrinthContent::Asset asset{file.relative,file.url,file.size,file.sha512};
        auto &item=*state->items.emplace_back(std::make_unique<Staging::Staged>(asset,
            state->temp->filePath(QString::number(state->items.size())+".part"),root.absolutePath()));
        if(!PackFiles::plainDirectoryTree(state->temp->path()) || !item.create())
            return QStringLiteral("Не удалось подготовить %1.").arg(file.relative);
        ContentDownload::Sink sink(item.file,task,file.size);
        task.downloading=true;
        const bool ok=source.download(file.url,file.size,sink,task);
        task.downloading=false;
        if(task.cancelled()) return cancelled;
        if(sink.failed || !ok) return QStringLiteral("Не удалось загрузить %1 в пределах заявленного размера.").arg(file.relative);
        task.verifying=true;
        const auto error=verify(item.file,file,task,expanded);
        task.verifying=false;
        if(task.cancelled()) return cancelled;
        if(!error.isEmpty()) return file.relative+" — "+error;
        done+=file.size;
        task.expected=total;
        task.copied=done;
    }
    // The UI thread performs only the final no-replace renames. No open
    // device is used from another thread while the worker is active.
    for(const auto &item:state->items) item->file.moveToThread(owner);
    state_=std::move(state);
    return {};
}

QString Batch::publish(const QDir &root,const QJsonObject &server,const QJsonObject &version,
                       const ServerLoader::Plan &plan,ContentTransfer &task) {
    auto state=std::move(state_);
    if(!state || state->items.size()!=size_t(plan.missing.size()))
        return QStringLiteral("Неполный набор библиотек.");
    if(task.cancelled()) return cancelled;
    ServerLoader::Plan current;
    if(!ServerLoader::prepare(root,server,version,current,true).isEmpty() || current!=plan)
        return QStringLiteral("Файлы запуска или набор библиотек изменились. Повтори запуск.");
    if(!task.beginCommit()) return cancelled;
    const auto fail=[&](QString error) {
        if(!state->discard()) error+=QStringLiteral(" Не удалось полностью отменить восстановление.");
        return error;
    };
    for(const auto &item:state->items) {
        const QFileInfo target(item->target);
        if(!ensureParents(root,item->asset.name,state->created) || PackFiles::redirected(target) ||
           target.exists() || !item->publish())
            return fail(QStringLiteral("Не удалось добавить %1 без замены файлов.").arg(item->asset.name));
    }
    auto complete=plan;
    complete.missing.clear();
    if(!ServerLoader::prepare(root,server,version,current).isEmpty() || current!=complete)
        return fail(QStringLiteral("После восстановления проверка запуска не пройдена."));
    bool clean=true;
    for(const auto &item:state->items) if(!item->finish()) clean=false;
    state->items.clear();
    state->created.clear();
    return clean?QString{}:QStringLiteral("Не удалось завершить очистку временных файлов библиотек.");
}
}

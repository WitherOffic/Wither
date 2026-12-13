#pragma once
#include "packcontentfiles.h"
#include <QSaveFile>
#include <QStringDecoder>

namespace PackShaders {
struct Field { QByteArray prefix,value,eol; qsizetype start=0,end=0; };
struct Document {
    bool valid=false, iris=false;
    QString path,revision,current;
    QByteArray bytes;
    QHash<QByteArray,Field> fields;
};
inline QString unescape(const QByteArray &raw) {
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString decoded=utf8.decode(raw);
    const auto text=utf8.hasError()?QString::fromLatin1(raw):decoded;
    QString result;
    for(qsizetype i=0;i<text.size();++i) {
        const auto ch=text[i];
        if(ch!='\\'){result+=ch;continue;}
        if(++i>=text.size()) return {};
        const auto code=text[i];
        if(code=='u') {
            if(i+4>=text.size()) return {};
            bool ok=false;
            const auto v=text.mid(i+1,4).toUShort(&ok,16);
            if(!ok) return {};
            result+=QChar(v);i+=4;
        } else if(code=='t') result+='\t';
        else if(code=='r') result+='\r';
        else if(code=='n') result+='\n';
        else if(code=='f') result+='\f';
        else result+=code;
    }
    return result;
}
inline QByteArray escape(const QString &name) {
    QByteArray text;
    for(const auto ch:name) {
        const auto u=ch.unicode();
        if(u>126 || u<32) text+="\\u"+QByteArray::number(u,16).rightJustified(4,'0').toUpper();
        else {
            if(QByteArray(" \\=:# !").contains(char(u))) text+='\\';
            text+=char(u);
        }
    }
    return text;
}
inline bool white(char c) { return c==' ' || c=='\t' || c=='\f'; }
inline Document read(const QString &instance,const QString &kind) {
    if((kind!="iris" && kind!="optifine") || !PackFiles::plainDirectoryTree(instance)) return {};
    Document doc;
    doc.iris=kind=="iris";
    doc.path=QDir(instance).filePath(doc.iris?"game/config/iris.properties":"game/optionsshaders.txt");
    const QFileInfo info(doc.path);
    QFile file(doc.path);
    constexpr int limit=1024*1024;
    if(!info.isFile() || PackFiles::redirected(info) || !PackFiles::plainDirectoryTree(info.absolutePath()) ||
       info.size()>limit || !file.open(QIODevice::ReadOnly)) return {};
    doc.bytes=file.read(limit+1);
    if(doc.bytes.size()>limit || !file.atEnd() || doc.bytes.contains('\0')) return {};
    const auto &bytes=doc.bytes;
    doc.revision=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
    bool previousContinues=false;
    for(qsizetype start=bytes.startsWith("\xef\xbb\xbf")?3:0;start<bytes.size();) {
        auto end=bytes.indexOf('\n',start);
        const auto next=end<0?bytes.size():end+1;
        if(end<0) end=bytes.size();
        if(end>start && bytes[end-1]=='\r') --end;
        int backslashes=0;
        for(auto z=end;z>start && bytes[z-1]=='\\';--z) ++backslashes;
        const bool continues=(backslashes%2)!=0;
        auto at=start;
        while(at<end && white(bytes[at])) ++at;
        const bool comment=at<end && (bytes[at]=='#' || bytes[at]=='!');
        if(!previousContinues && !comment && at<end) {
            const auto keyStart=at;
            while(at<end && !white(bytes[at]) && bytes[at]!='=' && bytes[at]!=':') {
                if(bytes[at]=='\\' && at+1<end) ++at;
                ++at;
            }
            const auto key=unescape(bytes.mid(keyStart,at-keyStart)).toLatin1();
            if(key=="shaderPack" || (doc.iris && key=="enableShaders")) {
                if(continues || doc.fields.contains(key) || at==end) return {};
                while(at<end && white(bytes[at])) ++at;
                if(at<end && (bytes[at]=='=' || bytes[at]==':')) ++at;
                while(at<end && white(bytes[at])) ++at;
                doc.fields.insert(key,Field{bytes.mid(start,at-start),bytes.mid(at,end-at),bytes.mid(end,next-end),start,next});
            }
        }
        previousContinues=continues && (previousContinues || !comment);
        start=next;
    }
    const auto value=unescape(doc.fields.value("shaderPack").value);
    if(doc.iris) {
        const auto flag=doc.fields.value("enableShaders").value.trimmed().toLower();
        if(flag!="true" && flag!="false") return {};
        if(flag=="true" && !value.isEmpty()) doc.current=value;
    } else {
        if(!doc.fields.contains("shaderPack")) return {};
        if(value!="OFF") doc.current=value;
    }
    doc.valid=true;
    return doc;
}
inline QStringList installed(const QString &instance) {
    const auto path=PackContentFiles::folder(instance,3,false);
    if(path.isEmpty()) return {};
    QDirIterator entries(path,QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot);
    QStringList names;
    for(int count=0;count<4096 && entries.hasNext();++count) {
        const auto info=entries.nextFileInfo();
        const auto leaf=info.fileName();
        if(!WorldZip::safeName(leaf) || PackFiles::redirected(info) || leaf=="OFF" || leaf=="(internal)") continue;
        if(info.isDir()?PackContentFiles::marker(info,"shaders",true):(info.isFile() && leaf.endsWith(".zip",Qt::CaseInsensitive)))
            names.append(leaf);
    }
    std::sort(names.begin(),names.end());
    return names;
}
inline QVariantMap display(const QString &instance,const QString &kind) {
    const auto doc=read(instance,kind);
    if(!doc.valid) return {{"available",false}};
    QVariantList choices{QVariantMap{{"key",QString{}},{"label",QStringLiteral("Выключено")}}};
    const auto names=installed(instance);
    for(const auto &name:names) choices.append(QVariantMap{{"key",name},{"label",name}});
    if(!doc.iris) choices.append(QVariantMap{{"key","(internal)"},{"label",QStringLiteral("Встроенный")}});
    if(!doc.current.isEmpty() && !names.contains(doc.current) && (doc.iris || doc.current!="(internal)"))
        choices.append(QVariantMap{{"key",doc.current},{"label",QStringLiteral("%1 (не найден)").arg(doc.current)},{"unavailable",true}});
    return {{"available",true},{"revision",doc.revision},{"current",doc.current},{"choices",choices}};
}
inline QString save(const QString &instance,const QString &kind,const QString &revision,const QString &name) {
    const auto invalid=QStringLiteral("Поддерживаемая конфигурация шейдеров не найдена или повреждена.");
    const auto conflict=QStringLiteral("Сохранение отменено: настройки шейдеров изменились. Открой их заново.");
    const auto failure=QStringLiteral("Не удалось безопасно сохранить настройки шейдеров.");
    const auto doc=read(instance,kind);
    if(!doc.valid) return invalid;
    if(doc.revision!=revision) return conflict;
    const bool real=!name.isEmpty() && (doc.iris || name!="(internal)");
    if(real && !installed(instance).contains(name)) return QStringLiteral("Выбранный шейдерпак больше не доступен.");
    if(name==doc.current) return {};
    QHash<QByteArray,QByteArray> changes;
    if(doc.iris) changes.insert("enableShaders",name.isEmpty()?"false":"true");
    if(!doc.iris || !name.isEmpty()) changes.insert("shaderPack",name.isEmpty()?"OFF":escape(name));
    QVector<Field> edits;
    QByteArray missing;
    const auto newline=doc.bytes.contains("\r\n")?QByteArray("\r\n"):QByteArray("\n");
    for(auto it=changes.cbegin();it!=changes.cend();++it) {
        if(doc.fields.contains(it.key())) {
            auto field=doc.fields.value(it.key());field.value=it.value();edits.append(field);
        } else missing+=it.key()+"="+it.value()+newline;
    }
    std::sort(edits.begin(),edits.end(),[](auto &a,auto &b){return a.start>b.start;});
    auto result=doc.bytes;
    for(const auto &field:edits) result.replace(field.start,field.end-field.start,field.prefix+field.value+field.eol);
    if(!missing.isEmpty()) {
        if(!result.isEmpty() && !result.endsWith('\n')) result+=newline;
        result+=missing;
    }
    QSaveFile out(doc.path);
    out.setDirectWriteFallback(false);
    if(!out.open(QIODevice::WriteOnly) || out.write(result)!=result.size()) return failure;
    const auto current=read(instance,kind);
    if(!current.valid || current.revision!=revision || (real && !installed(instance).contains(name))) return conflict;
    return out.commit()?QString{}:failure;
}
}

#pragma once
#include "logprivacy.h"
#include "clientcrashadvice.h"
#include <QByteArrayView>
#include <QDir>
#include <QFile>
#include <QUuid>

// The writer only receives already-resolved game scope paths. It never writes raw child output.
class ClientJournal final {
public:
    bool open(const QDir &root,const QByteArray &bearer,bool localOnly=false) {
        if(file_.isOpen() || (bearer.isEmpty()!=localOnly)) return false;
        file_.setFileName(root.filePath("client-"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".log"));
        if(!file_.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
        bearer_=bearer;
        written_=0;
        diagnosis_=ClientCrashAdvice::Kind::None;
        for(auto &channel: channels_) channel={};
        return true;
    }
    QString path() const { return file_.fileName(); }
    void event(QByteArray line,bool diagnosisEvent=false) {
        if(!file_.isOpen() || written_>=fileLimit_) return;
        if(!diagnosisEvent && line.trimmed().startsWith("Wither crash diagnosis: ")) return;
        if(!bearer_.isEmpty()) line.replace(bearer_,"[REDACTED]");
        line=LogPrivacy::redact(QString::fromUtf8(line)).toUtf8();
        line.replace('\0','?');
        // Classify only the already redacted line, then discard its diagnostic text.
        if(const auto kind=ClientCrashAdvice::classify(line); kind!=ClientCrashAdvice::Kind::None) diagnosis_=kind;
        line.append('\n');
        if(line.size()>fileLimit_-written_) return;
        const auto count=file_.write(line);
        if(count>0) written_+=count;
        if(count!=line.size() || !file_.flush()) file_.close();
    }
    void append(int stream,QByteArrayView bytes,bool final=false) {
        if(stream<0 || stream>1) return;
        auto &channel=channels_[stream];
        while(!bytes.isEmpty()) {
            const auto nl=bytes.indexOf('\n');
            const auto size=nl<0?bytes.size():nl;
            if(!channel.overflow) {
                if(size>lineLimit_-channel.tail.size()) {
                    channel.tail.clear();
                    channel.overflow=true;
                } else channel.tail.append(bytes.data(),size);
            }
            if(nl<0) break;
            if(!channel.overflow) event(channel.tail);
            channel={};
            bytes=bytes.sliced(nl+1);
        }
        if(final) {
            if(!channel.overflow && !channel.tail.isEmpty()) event(channel.tail);
            channel={};
        }
    }
    ClientCrashAdvice::Kind exit(int code,bool failed) {
        if(failed && diagnosis_!=ClientCrashAdvice::Kind::None) event(ClientCrashAdvice::marker(diagnosis_),true);
        event("Minecraft exit: "+QByteArray::number(code));
        return failed ? diagnosis_ : ClientCrashAdvice::Kind::None;
    }
    void close() {
        file_.close();
        bearer_.fill('\0');
        bearer_.clear();
        for(auto &channel:channels_) channel={};
    }
    ~ClientJournal(){close();}
private:
    struct Channel {QByteArray tail;bool overflow=false;};
    static constexpr qsizetype lineLimit_=65536;
    static constexpr qint64 fileLimit_=10*1024*1024;
    QFile file_;
    QByteArray bearer_;
    Channel channels_[2];
    qint64 written_=0;
    ClientCrashAdvice::Kind diagnosis_=ClientCrashAdvice::Kind::None;
};

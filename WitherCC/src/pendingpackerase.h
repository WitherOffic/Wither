#pragma once
#include "stagedpackerase.h"
#include "contenttransfer.h"
#include <QList>

namespace StagedPackErase {
struct Pending {
    struct Entry { QString path; bool directory=false; Identity identity; };
    QString stage, receipt, catalog, title, detail;
    QByteArray receiptBytes;
    QList<Entry> entries;
    qsizetype next=0;
    bool awaitingUnlink=false, autoEligible=false, autoQueued=false;
    int autoAttempts=0;
    int autoDelay() const { return autoEligible && autoAttempts<4 ? 1500*(1<<autoAttempts) : 0; }
    Result run(ContentTransfer &meter) {
#ifdef Q_OS_WIN
        meter.expected=entries.size(); meter.copied=next;
        QElapsedTimer retry;
        bool receiptChecked=false;
        while(next<entries.size()) {
            const auto &entry=entries[next];
            detail=entry.path;
            // Only a prior successful disposition on this entry authorizes
            // treating a now-absent name as completion. Never skip a replacement.
            if(awaitingUnlink && missing(entry.path)) {
                awaitingUnlink=false; ++next; meter.copied=next; continue;
            }
            const auto &stageItem=entries.back();
            if(capture(stage,true)!=stageItem.identity) return {};
            if(next<entries.size()-1 && (!receiptChecked || next==entries.size()-2)) {
                const auto &receiptItem=entries[entries.size()-2];
                if(capture(receipt,false)!=receiptItem.identity) return {};
                QFile note(receipt);
                if(!note.open(QIODevice::ReadOnly) || note.read(receiptBytes.size()+1)!=receiptBytes) return {};
                receiptChecked=true;
                if(next==entries.size()-2 &&
                   QDir(stage).entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System)
                        !=QStringList{QFileInfo(receipt).fileName()}) return {};
            }
            const auto parent=entry.path==stage?QFileInfo(stage).absolutePath():stage;
            const auto erased=exactEntry(parent,entry.path,entry.directory,retry,&entry.identity);
            if(!erased.complete){awaitingUnlink |= erased.changed; return erased;}
            awaitingUnlink=false; ++next; meter.copied=next;
        }
        return {true,true,0};
#else
        Q_UNUSED(meter);
        return {};
#endif
    }
};
}

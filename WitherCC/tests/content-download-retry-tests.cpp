#include "contentdownload.h"
#include <QTemporaryFile>
#include <cstdio>
int main() {
    ContentTransfer counter;
    counter.copied=100;
    QTemporaryFile empty;
    if(!empty.open()) return 1;
    ContentDownload::Sink sink(empty,counter,6,true);
    if(sink.write("abc",3)!=3 || counter.copied!=103 || counter.networkBytes!=3) return 2;
    if(!sink.rewindUnpublishedAttempt() || counter.copied!=100 || counter.networkBytes!=3 || empty.size()!=0) return 3;
    if(sink.write("abcdef",6)!=6 || counter.copied!=106 || counter.networkBytes!=9 || !empty.flush() || !empty.seek(0) || empty.readAll()!="abcdef") return 4;
    QTemporaryFile notEmpty;
    if(!notEmpty.open() || notEmpty.write("keep",4)!=4 || !notEmpty.seek(0)) return 5;
    ContentDownload::Sink protectedSink(notEmpty,counter,4);
    if(protectedSink.rewindUnpublishedAttempt() || !notEmpty.seek(0) || notEmpty.readAll()!="keep") return 6;
    QTemporaryFile cancel;
    if(!cancel.open()) return 7;
    ContentDownload::Sink cancelledSink(cancel,counter,6);
    counter.cancel();
    if(cancelledSink.rewindUnpublishedAttempt() || cancelledSink.write("a",1)!=-1) return 8;
    ContentTransfer spooled;
    spooled.copied=100;
    QTemporaryFile output;
    if(!output.open()) return 9;
    ContentDownload::Sink nativeSink(output,spooled,6,true);
    nativeSink.creditStagedBytes(2);
    if(spooled.copied!=102 || spooled.networkBytes!=2 || output.size()!=0) return 10;
    nativeSink.releaseStagingCredit();
    if(spooled.copied!=100 || spooled.networkBytes!=2 || !nativeSink.rewindUnpublishedAttempt()) return 11;
    nativeSink.creditStagedBytes(6);
    if(nativeSink.write("abc",3)!=3 || spooled.copied!=106 || spooled.networkBytes!=8) return 12;
    if(nativeSink.write("def",3)!=3) return 13;
    nativeSink.releaseStagingCredit();
    if(spooled.copied!=106 || spooled.networkBytes!=8 || !output.flush() || !output.seek(0) || output.readAll()!="abcdef") return 14;
    ContentTransfer interrupted;
    QTemporaryFile canceledSpool;
    if(!canceledSpool.open()) return 15;
    ContentDownload::Sink interruptedSink(canceledSpool,interrupted,6,true);
    interruptedSink.creditStagedBytes(4);
    interrupted.cancel();
    if(interruptedSink.write("abc",3)!=-1) return 16;
    interruptedSink.releaseStagingCredit();
    if(interrupted.copied!=0 || interrupted.networkBytes!=4 || canceledSpool.size()!=0) return 17;

    puts("PASS: clean restart, byte counters, bounded output, prior contents, cancellation and staging accounting");
}
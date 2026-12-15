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
    puts("PASS: clean restart, byte counters, bounded output, prior contents and cancellation");
}
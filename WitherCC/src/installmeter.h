#pragma once
#include "contenttransfer.h"
#include <QVariantMap>
#include <QtGlobal>

namespace InstallMeter {
class NetworkRate {
    bool sampling_=false;
    qint64 previous_=0, last_=0, rate_=0;
public:
    void reset() { sampling_=false; previous_=last_=rate_=0; }
    void sample(bool active,qint64 bytes,qint64 ms) {
        if(!active) { reset(); return; }
        if(!sampling_ || ms<last_ || bytes<previous_) {
            reset(); sampling_=true; previous_=bytes; last_=ms; return;
        }
        const auto elapsed=ms-last_;
        if(elapsed<600) return;
        rate_=qint64(double(bytes-previous_)*1000./double(elapsed));
        previous_=bytes;
        last_=ms;
    }
    qint64 bytesPerSecond() const { return rate_; }
};
inline double fraction(const ContentTransfer &meter) {
    const auto total=meter.expected.load();
    if(total<=0 || meter.verifying.load() || meter.phase.load()!=ContentTransfer::Copying) return -1;
    return qBound(0.,double(meter.copied.load())/double(total),1.);
}
inline QVariantMap row(const QString &key,const QString &title,const QString &phase,double progress=-1,bool active=true) {
    return {{"key",key},{"title",title},{"phase",phase},{"fraction",progress},{"active",active}};
}
}

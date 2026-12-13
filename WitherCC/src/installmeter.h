#pragma once
#include "contenttransfer.h"
#include <QVariantMap>
#include <QtGlobal>

namespace InstallMeter {
inline double fraction(const ContentTransfer &meter) {
    const auto total=meter.expected.load();
    if(total<=0 || meter.verifying.load() || meter.phase.load()!=ContentTransfer::Copying) return -1;
    return qBound(0.,double(meter.copied.load())/double(total),1.);
}
inline QVariantMap row(const QString &key,const QString &title,const QString &phase,double progress=-1,bool active=true) {
    return {{"key",key},{"title",title},{"phase",phase},{"fraction",progress},{"active",active}};
}
}

#pragma once
#include <QDateTime>
#include <QLocale>
#include <QTimeZone>
#include <QtGlobal>
#include <algorithm>
#include <array>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_MACOS)
#include <mach/mach_time.h>
#elif defined(Q_OS_LINUX)
#include <time.h>
#endif

namespace SeasonalClock {
// 31 January 2027, 23:59:59 UTC+07:00. This upper limit is part of every
// release that exposes this season. Never accept a later limit from a server.
inline constexpr qint64 cutoffUtcMs = 1801414799000LL;
inline constexpr qint64 leaseMs = 75000;
inline constexpr qint64 requestBudgetMs = 5000;

inline qint64 monotonicMs() {
#ifdef Q_OS_WIN
    return qint64(GetTickCount64());
#elif defined(Q_OS_MACOS)
    static const auto base=[] { mach_timebase_info_data_t result{}; mach_timebase_info(&result); return result; }();
    if (!base.denom) return -1;
    return qint64(static_cast<long double>(mach_continuous_time()) * base.numer / base.denom / 1000000);
#elif defined(Q_OS_LINUX)
    struct timespec value{};
    if (clock_gettime(CLOCK_BOOTTIME, &value) != 0) return -1;
    return qint64(value.tv_sec) * 1000 + value.tv_nsec / 1000000;
#else
    return -1; // No known suspend-aware clock: do not unlock.
#endif
}

inline qint64 headerUtcMs(const QByteArray &date, const QByteArray &age,
                          const QByteArray &cacheControl, bool cached) {
    if (cached || (!age.isEmpty() && age.trimmed() != "0")) return -1;
    bool noStore=false;
    for (const auto &part : cacheControl.toLower().split(','))
        noStore |= part.trimmed() == "no-store";
    if (!noStore || date.size() != 29 || !date.endsWith(" GMT")) return -1;
    const auto calendar=QLocale::c();
    const auto day=calendar.toDate(QString::fromLatin1(date.mid(5,11)),QStringLiteral("dd MMM yyyy"));
    const auto time=QTime::fromString(QString::fromLatin1(date.mid(17,8)),QStringLiteral("HH:mm:ss"));
    if (!day.isValid() || !time.isValid() || day.year() < 2026 || day.year() > 2100 ||
        date != calendar.toString(day,QStringLiteral("ddd, dd MMM yyyy")).toLatin1() + ' ' +
                    time.toString(QStringLiteral("HH:mm:ss")).toLatin1() + " GMT") return -1;
    return QDateTime(day,time,QTimeZone::utc()).toMSecsSinceEpoch();
}

struct Period {
    const char *id;
    const char *key;
    qint64 begins;
    qint64 ends; // Exclusive.
};

inline qint64 localMidnight(int year,int month,int day=1) {
    return QDateTime(QDate(year,month,day),QTime(0,0),QTimeZone::fromSecondsAheadOfUtc(7*3600)).toMSecsSinceEpoch();
}

inline const std::array<Period,4> &calendar() {
    // This release only authorizes the listed events; a future year's dates
    // must not implicitly unlock a theme in a client carrying this calendar.
    static const std::array<Period,4> events{{
        {"winter","winter-2026",localMidnight(2026,12),cutoffUtcMs},
        {"spring","spring-2027",localMidnight(2027,3),localMidnight(2027,6)},
        {"summer","summer-2027",localMidnight(2027,6),localMidnight(2027,9)},
        {"autumn","autumn-2027",localMidnight(2027,9),localMidnight(2027,12)}
    }};
    return events;
}

class Lease {
    qint64 observed_=-1, lower_=-1, upper_=-1, validUntil_=-1;
    bool valid(qint64 now) const { return observed_>=0 && now>=observed_ && now<validUntil_; }
public:
    const Period *current(qint64 now) const {
        if (!valid(now)) return nullptr;
        const auto elapsed=now-observed_;
        for (const auto &period : calendar())
            if (lower_+elapsed>=period.begins && upper_+elapsed<period.ends)
                return &period;
        return nullptr;
    }

    qint64 nextChange(qint64 now) const {
        if (!valid(now)) return 0;
        const auto elapsed=now-observed_;
        const auto remaining=validUntil_-now;
        if (const auto *period=current(now))
            return std::min(remaining,period->ends-upper_-elapsed);
        for (const auto &period : calendar())
            if (lower_+elapsed<period.begins)
                return std::min(remaining,period.begins-lower_-elapsed);
        return remaining;
    }

    bool observe(qint64 server, qint64 sent, qint64 received) {
        if (server<0 || sent<0 || received<sent || received-sent>requestBudgetMs ||
                (observed_>=0 && sent<observed_)) return false;
        // The reply Date is rounded down to seconds. At receipt, the server
        // is at least at Date and at most Date + 999 ms + request round trip.
        // Project both bounds on the suspend-aware clock. A later stale
        // response must never move a boundary backwards or reopen an event.
        const auto elapsed=observed_<0 ? 0 : received-observed_;
        const auto latest=server+999+(received-sent);
        if (observed_>=0 && latest<lower_+elapsed) return false;
        lower_=std::max(server,lower_+elapsed);
        upper_=std::max(latest,upper_+elapsed);
        observed_=received;
        validUntil_=received+leaseMs;
        return true;
    }
};
}

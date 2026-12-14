#pragma once
#include <QtGlobal>
#include <algorithm>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <sys/types.h>
#include <sys/sysctl.h>
#elif defined(Q_OS_LINUX)
#include <unistd.h>
#endif

namespace LauncherMemory {
inline constexpr int MaximumMiB=32768;
inline constexpr int MinimumMiB=512;
inline constexpr quint64 MiB=1024ull*1024;
inline constexpr int safeLimitForBytes(quint64 bytes) {
    // Conservative fallback if the OS cannot report memory.
    if(!bytes) return 4096;
    const auto physical=int(std::clamp<quint64>(bytes/MiB,MinimumMiB,65536));
    const auto reserved=std::clamp(physical/4,1024,4096);
    return std::clamp((physical-reserved)/512*512,MinimumMiB,MaximumMiB);
}
static_assert(safeLimitForBytes(0)==4096);
static_assert(safeLimitForBytes(2ull*1024*MiB)==1024);
static_assert(safeLimitForBytes(8ull*1024*MiB)==6144);
static_assert(safeLimitForBytes(16ull*1024*MiB)==12288);
static_assert(safeLimitForBytes(32ull*1024*MiB)==28672);
static_assert(safeLimitForBytes(64ull*1024*MiB)==MaximumMiB);
inline quint64 physicalBytes() {
#ifdef Q_OS_WIN
    MEMORYSTATUSEX state{}; state.dwLength=sizeof(state);
    if(GlobalMemoryStatusEx(&state)) return state.ullTotalPhys;
#elif defined(Q_OS_MACOS)
    quint64 bytes=0;
    size_t size=sizeof(bytes);
    if(sysctlbyname("hw.memsize",&bytes,&size,nullptr,0)==0 && size==sizeof(bytes)) return bytes;
#elif defined(Q_OS_LINUX)
    const auto pages=sysconf(_SC_PHYS_PAGES), pageSize=sysconf(_SC_PAGESIZE);
    if(pages>0 && pageSize>0) return quint64(pages)*quint64(pageSize);
#endif
    return 0;
}
inline int safeLimitMiB() {
    static const int limit=safeLimitForBytes(physicalBytes());
    return limit;
}
inline int forClientLaunch(int configured, int limit=safeLimitMiB()) {
    return std::clamp(configured,MinimumMiB,limit);
}
}

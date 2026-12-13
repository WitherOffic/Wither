#pragma once
#include <QHostAddress>
namespace PackPeerAddress {
inline bool localV4(const QHostAddress &host) {
    if(host.protocol()!=QAbstractSocket::IPv4Protocol) return false;
    const auto ip=host.toIPv4Address();
    return (ip>>24)==10 || (ip>>20)==0xac1 || (ip>>16)==0xc0a8;
}
inline bool publicIp(const QHostAddress &host) {
    if(!host.scopeId().isEmpty()) return false;
    if(host.protocol()==QAbstractSocket::IPv6Protocol) {
        const auto b=host.toIPv6Address();
        return (b[0]&0xe0)==0x20 &&
            !(b[0]==0x20 && b[1]==0x01 && (b[2]<2 || (b[2]==0x0d && b[3]==0xb8))) &&
            !(b[0]==0x20 && b[1]==0x02) && !(b[0]==0x3f && b[1]==0xff && (b[2]&0xf0)==0);
    }
    if(host.protocol()!=QAbstractSocket::IPv4Protocol || localV4(host)) return false;
    const auto ip=host.toIPv4Address();
    const auto a=ip>>24,b=(ip>>16)&255,c=(ip>>8)&255;
    return a>0 && a<224 && a!=127 && !(a==100 && b>=64 && b<=127) && !(a==169 && b==254) &&
        !(a==192 && ((b==0 && (c==0 || c==2)) || (b==88 && c==99))) &&
        !(a==198 && (b==18 || b==19 || (b==51 && c==100))) && !(a==203 && b==0 && c==113);
}
}

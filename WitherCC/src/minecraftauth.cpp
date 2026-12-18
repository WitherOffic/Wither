#include "minecraftauth.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QImageReader>
#include <cstring>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QSet>
#include <QtEndian>

QUrl MinecraftAuth::skinTextureUrl(const QString &raw) {
    // Official content-addressed asset, with no port, userinfo, escapes, query or fragment.
    static const QRegularExpression texture(QStringLiteral(R"(\Ahttps://textures\.minecraft\.net/texture/[0-9a-f]{32,64}\z)"));
    return raw.size()<=128 && texture.match(raw).hasMatch() ? QUrl(raw,QUrl::StrictMode) : QUrl{};
}

std::optional<MinecraftAuth::Skin> MinecraftAuth::activeSkin(const QJsonObject &profile) {
    const auto value=profile.value("skins");
    if(!value.isArray()) return {};
    const auto rows=value.toArray();
    if(rows.size()>32) return {};
    std::optional<Skin> result;
    for(const auto &row:rows) {
        const auto skin=row.toObject();
        if(skin.value("state").toString()!="ACTIVE") continue;
        if(result) return {}; // Ambiguous ACTIVE skin is not safe to pick.
        const auto url=skinTextureUrl(skin.value("url").toString());
        const auto variant=skin.value("variant").toString();
        if(url.isEmpty() || (variant!="CLASSIC" && variant!="SLIM")) return {};
        result=Skin{url,variant=="SLIM"};
    }
    return result;
}

namespace {
constexpr qsizetype maxSkinPng=64*1024;
QByteArray sanitizedSkinPng(const QByteArray &encoded,bool slim) {
    if(encoded.isEmpty() || encoded.size()>4*((maxSkinPng+2)/3)) return {};
    const auto decoded=QByteArray::fromBase64Encoding(encoded,QByteArray::AbortOnBase64DecodingErrors);
    if(!decoded || decoded.decoded.size()>maxSkinPng || !decoded.decoded.startsWith("\x89PNG\r\n\x1a\n")) return {};
    const auto &raw=decoded.decoded;
    QByteArray png=raw.left(8);
    bool began=false, ended=false, pixels=false;
    int count=0;
    for(qsizetype offset=8;offset<raw.size();) {
        if(++count>256 || raw.size()-offset<12) return {};
        const auto length=qFromBigEndian<quint32>(raw.constData()+offset);
        if(qsizetype(length)>raw.size()-offset-12) return {};
        const auto type=raw.mid(offset+4,4);
        const qsizetype span=qsizetype(length)+12;
        if(!began) {
            if(type!="IHDR" || length!=13) return {};
            const auto width=qFromBigEndian<quint32>(raw.constData()+offset+8);
            const auto height=qFromBigEndian<quint32>(raw.constData()+offset+12);
            if(width!=64 || (height!=32 && height!=64) || (slim && height!=64)) return {};
            began=true;
            png.append(raw.constData()+offset,span);
        } else if(type=="PLTE" || type=="tRNS" || type=="IDAT" || type=="IEND") {
            if(type=="IDAT") pixels=true;
            if(type=="IEND") {
                if(length!=0 || offset+span!=raw.size()) return {};
                ended=true;
            }
            png.append(raw.constData()+offset,span);
        } else if((type.at(0)&0x20)==0) return {}; // Never discard an unknown critical chunk.
        offset+=span;
    }
    if(!pixels || !ended) return {};
    QBuffer input(&png);
    input.open(QIODevice::ReadOnly);
    QImageReader reader(&input,"png");
    const auto size=reader.size();
    if(size!=QSize(64,64) && (slim || size!=QSize(64,32))) return {};
    const auto image=reader.read().convertToFormat(QImage::Format_RGBA8888);
    if(image.isNull() || image.size()!=size) return {};
    QImage pixelsOnly(size,QImage::Format_RGBA8888);
    if(pixelsOnly.isNull()) return {};
    for(int y=0;y<size.height();++y)
        std::memcpy(pixelsOnly.scanLine(y),image.constScanLine(y),64*4);
    QByteArray output;
    QBuffer buffer(&output); buffer.open(QIODevice::WriteOnly);
    return pixelsOnly.save(&buffer,"PNG") && output.size()<=maxSkinPng ? output : QByteArray{};
}

QString uploadError(int code) {
    if(code==401 || code==403) return QStringLiteral("Minecraft не подтвердил доступ к профилю. Войди снова.");
    if(code==400) return QStringLiteral("Minecraft не принял PNG или модель скина.");
    if(code==429) return QStringLiteral("Minecraft ограничил число запросов. Попробуй позже.");
    if(code<100 || code>599) return QStringLiteral("Не удалось подтвердить смену скина. Проверь профиль Minecraft перед повтором.");
    return QStringLiteral("Minecraft Services: HTTP %1.").arg(code);
}
constexpr auto scope="XboxLive.signin XboxLive.offline_access";
bool credential(const QByteArray &value) {
    if(value.isEmpty() || value.size()>16384) return false;
    for(const auto ch:value) if(ch<=32 || ch>=127) return false;
    return true;
}
bool stateEqual(const QByteArray &expected,const QByteArray &actual) {
    if(expected.size()!=43 || expected.size()!=actual.size()) return false;
    unsigned char diff=0;
    for(qsizetype i=0;i<expected.size();++i) diff|=static_cast<unsigned char>(expected[i]^actual[i]);
    return diff==0;
}
QByteArray encode(const QList<QPair<QString,QString>> &values) {
    QByteArray output;
    for(const auto &[key,value]:values) {
        if(!output.isEmpty()) output+='&';
        output+=QUrl::toPercentEncoding(key)+'='+QUrl::toPercentEncoding(value);
    }
    return output;
}
bool localRedirect(const QString &s) {
    const QUrl u(s,QUrl::StrictMode);
    return u.isValid() && u.scheme()=="http" && u.host()=="localhost" && u.port()>0 && u.path()=="/" &&
        !u.authority().contains('@') && !u.hasQuery() && !u.hasFragment();
}
QByteArray json(const QJsonObject &o) {return QJsonDocument(o).toJson(QJsonDocument::Compact);}
}
QString MinecraftAuth::appId() {return QStringLiteral("14c2586c-4d1a-49b4-9845-5808945321ee");}
QByteArray MinecraftAuth::random() {
    QByteArray data(32,Qt::Uninitialized);
    for(qsizetype i=0;i<data.size();i+=4) qToLittleEndian(QRandomGenerator::system()->generate(),data.data()+i);
    return data.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);
}
QByteArray MinecraftAuth::challenge(const QByteArray &verifier) {
    return QCryptographicHash::hash(verifier,QCryptographicHash::Sha256)
        .toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);
}
QUrl MinecraftAuth::authorize(const QString &redirect,const QByteArray &state,const QByteArray &verifier) {
    if(!localRedirect(redirect) || state.size()!=43 || verifier.size()!=43) return {};
    return QUrl::fromEncoded("https://login.microsoftonline.com/consumers/oauth2/v2.0/authorize?"+
        encode({{"client_id",appId()},{"redirect_uri",redirect},{"response_type","code"},{"response_mode","query"},
                {"scope",scope},{"state",QString::fromLatin1(state)},{"code_challenge",QString::fromLatin1(challenge(verifier))},
                {"code_challenge_method","S256"},{"prompt","select_account"}}));
}
MinecraftAuth::Callback MinecraftAuth::callback(const QByteArray &target,const QByteArray &state) {
    using Kind=Callback::Kind;
    if(!target.startsWith("/?") || target.size()>8192) return {};
    const auto url=QUrl::fromEncoded(target,QUrl::StrictMode);
    if(!url.isValid() || url.hasFragment() || url.path()!="/") return {};
    QByteArray st,code,error;
    QSet<QString> seen;
    for(const auto &[key,value]:QUrlQuery(url).queryItems(QUrl::FullyDecoded)){
        if(key!="state" && key!="code" && key!="error") continue;
        if(seen.contains(key)) return {};
        seen.insert(key);
        if(key=="state") st=value.toUtf8();
        if(key=="code") code=value.toUtf8();
        if(key=="error") error=value.toUtf8();
    }
    if(!stateEqual(state,st) || (seen.contains("code") && seen.contains("error"))) return {};
    if(error=="access_denied" || error=="user_cancelled") return {Kind::Cancelled,{}};
    if(seen.contains("error")) return {Kind::Rejected,{}};
    if(!credential(code) || code.size()>4096) return {};
    return {Kind::Code,code};
}
namespace {
MinecraftAuth::Outcome verify(WitherHttp::Result microsoft,const QString &expectedId,const QByteArray &previous,
                              const MinecraftAuth::Request &request,ContentTransfer &task) {
    using Route=WitherHttp::MinecraftRoute;
    using namespace MinecraftAuth;
    const auto fail=[](const QString &m){return Outcome{{},m,{}};};
    const auto invalid=[](const QString &stage,int http){
        return QStringLiteral("Не удалось подтвердить вход: %1%2.").arg(stage,http?QStringLiteral(" (HTTP %1)").arg(http):QString{});
    };
    if(task.cancelled()) return fail(QStringLiteral("Вход отменён."));
    auto rotated=microsoft.body["refresh_token"].toString().toUtf8();
    if(rotated.isEmpty()) rotated=previous;
    if(!rotated.isEmpty() && !credential(rotated)) return fail(QStringLiteral("Некорректный ответ Microsoft."));
    const auto msToken=microsoft.body["access_token"].toString().toUtf8();
    const auto granted=microsoft.body["scope"].toString().split(' ',Qt::SkipEmptyParts);
    if(!microsoft.ok || !credential(msToken) ||
       (microsoft.body.contains("scope") && !granted.contains("XboxLive.signin",Qt::CaseInsensitive)))
        return fail(invalid("Microsoft",microsoft.status));
    microsoft={};
    const auto xbox=request(Route::Xbox,json({{"Properties",QJsonObject{{"AuthMethod","RPS"},
        {"SiteName","user.auth.xboxlive.com"},{"RpsTicket",QString::fromLatin1("d="+msToken)}}},
        {"RelyingParty","http://auth.xboxlive.com"},{"TokenType","JWT"}}),{},task);
    const auto xboxToken=xbox.body["Token"].toString().toUtf8();
    if(!xbox.ok || !credential(xboxToken)) return fail(invalid("Xbox Live",xbox.status));
    const auto xsts=request(Route::Xsts,json({{"Properties",QJsonObject{{"SandboxId","RETAIL"},
        {"UserTokens",QJsonArray{QString::fromLatin1(xboxToken)}}}},
        {"RelyingParty","rp://api.minecraftservices.com/"},{"TokenType","JWT"}}),{},task);
    const auto claims=xsts.body["DisplayClaims"].toObject()["xui"].toArray();
    const auto uhs=claims.size()==1?claims.first().toObject()["uhs"].toString():QString{};
    const auto xt=xsts.body["Token"].toString().toUtf8();
    static const QRegularExpression userHash(QStringLiteral(R"(\A[0-9]{1,32}\z)"));
    if(!xsts.ok || !credential(xt) || !userHash.match(uhs).hasMatch()) return fail(invalid("Xbox XSTS",xsts.status));
    const auto now=QDateTime::currentDateTimeUtc();
    const auto mc=request(Route::MinecraftLogin,json({{"identityToken","XBL3.0 x="+uhs+";"+QString::fromLatin1(xt)}}),{},task);
    const auto access=mc.body["access_token"].toString().toUtf8();
    const auto seconds=mc.body["expires_in"].toInteger(-1);
    if(!mc.ok || !credential(access) || seconds<1) return fail(invalid("Minecraft Services",mc.status));
    const auto expires=now.addSecs(qMin<qint64>(seconds,86400));
    const auto rights=request(Route::Entitlements,{},access,task);
    if(!rights.ok || !rights.body["items"].isArray()) return fail(invalid("проверка лицензии Minecraft",rights.status));
    bool entitled=false;
    for(const auto &item:rights.body["items"].toArray()) {
        const auto name=item.toObject()["name"].toString();
        if(name=="game_minecraft" || name=="product_minecraft") entitled=true;
    }
    if(!entitled) return fail(QStringLiteral("У этого аккаунта не подтверждена Minecraft: Java Edition."));
    const auto profile=request(Route::Profile,{},access,task);
    static const QRegularExpression uuid(QStringLiteral(R"(\A[0-9a-fA-F]{32}\z)"));
    static const QRegularExpression nick(QStringLiteral(R"(\A[A-Za-z0-9_]{3,16}\z)"));
    const auto id=profile.body["id"].toString(), name=profile.body["name"].toString();
    if(!profile.ok || !nick.match(name).hasMatch() || !uuid.match(id).hasMatch() ||
       id==QString(32,'0')) return fail(invalid("профиль Minecraft Java",profile.status));
    if(!expectedId.isEmpty() && id.compare(expectedId,Qt::CaseInsensitive)!=0)
        return fail(QStringLiteral("Microsoft вернула другой профиль. Войди снова."));
    if(task.cancelled()) return fail(QStringLiteral("Вход отменён."));
    if(expires<=QDateTime::currentDateTimeUtc()) return fail(QStringLiteral("Срок сеанса истёк. Войди снова."));
    const auto xuid=claims.first().toObject()["xid"].toString();
    return {Identity{name,id.toLower(),userHash.match(xuid).hasMatch()?xuid:QString{},access,expires,MinecraftAuth::activeSkin(profile.body),profile.body.contains("skins")},
            expectedId.isEmpty()?QStringLiteral("Вход Microsoft подтверждён."):QStringLiteral("Сеанс Microsoft восстановлен."),rotated};
}
}
MinecraftAuth::Outcome MinecraftAuth::exchange(const QByteArray &code,const QString &redirect,const QByteArray &verifier,
                                                 const Request &request,ContentTransfer &task) {
    if(task.cancelled()) return {{},QStringLiteral("Вход отменён."),{}};
    if(!credential(code) || code.size()>4096 || verifier.size()!=43 || !localRedirect(redirect) || !request)
        return {{},QStringLiteral("Не удалось подтвердить запрос входа Microsoft."),{}};
    const auto form=encode({{"client_id",appId()},{"grant_type","authorization_code"},{"code",QString::fromLatin1(code)},
        {"redirect_uri",redirect},{"code_verifier",QString::fromLatin1(verifier)},{"scope",scope}});
    return verify(request(WitherHttp::MinecraftRoute::MicrosoftToken,form,{},task),{}, {},request,task);
}
MinecraftAuth::Outcome MinecraftAuth::refresh(const QString &expectedId,const QByteArray &token,
    const Request &request,ContentTransfer &task) {
    if(task.cancelled()) return {{},QStringLiteral("Обновление отменено."),{}};
    static const QRegularExpression uuid(QStringLiteral(R"(\A[0-9a-f]{32}\z)"));
    if(!uuid.match(expectedId).hasMatch() || !credential(token) || !request)
        return {{},QStringLiteral("Сохранённый сеанс Microsoft некорректен."),{}};
    const auto form=encode({{"client_id",appId()},{"grant_type","refresh_token"},
        {"refresh_token",QString::fromLatin1(token)},{"scope",scope}});
    return verify(request(WitherHttp::MinecraftRoute::MicrosoftToken,form,{},task),expectedId,token,request,task);
}

MinecraftAuth::SkinUploadOutcome MinecraftAuth::uploadSkin(const Identity &identity,const QByteArray &encodedPng,
        bool slim,const Request &request,ContentTransfer &task) {
    static const QRegularExpression uuid(QStringLiteral(R"(\A[0-9a-f]{32}\z)"));
    const auto invalid=[](const QString &text){return SkinUploadOutcome{false,{},text};};
    const auto cancelled=QStringLiteral("Смена скина отменена.");
    const auto mismatch=QStringLiteral("Minecraft вернул другой профиль. Проверь аккаунт.");
    const auto current=[&]{
        return identity.expires>QDateTime::currentDateTimeUtc() && !identity.minecraftBearer.isEmpty() &&
            uuid.match(identity.id).hasMatch() && identity.id!=QString(32,'0');
    };
    if(task.cancelled()) return invalid(cancelled);
    if(!request || !current()) return invalid(QStringLiteral("Сессия Minecraft Java истекла. Войди снова."));
    const auto png=sanitizedSkinPng(encodedPng,slim);
    if(png.isEmpty()) return invalid(slim ? QStringLiteral("Для узких рук нужен PNG 64 × 64 до 64 КБ.") :
        QStringLiteral("Нужен PNG 64 × 64 или 64 × 32 до 64 КБ."));
    using Route=WitherHttp::MinecraftRoute;
    if(task.cancelled()) return invalid(cancelled);
    const auto probe=request(Route::Profile,{},identity.minecraftBearer,task);
    if(task.cancelled()) return invalid(cancelled);
    if(!probe.ok) return invalid(uploadError(probe.status));
    if(probe.body["id"].toString().compare(identity.id,Qt::CaseInsensitive)!=0) return invalid(mismatch);
    if(!current()) return invalid(QStringLiteral("Сессия Minecraft Java истекла. Войди снова."));
    const auto result=request(slim?Route::SkinSlim:Route::SkinClassic,png,identity.minecraftBearer,task);
    if(task.cancelled()) return invalid(cancelled);
    if(!result.ok) return invalid(uploadError(result.status));
    if(result.body["id"].toString().compare(identity.id,Qt::CaseInsensitive)!=0) return invalid(mismatch);
    return {true,activeSkin(result.body),QStringLiteral("Скин Minecraft Java обновлён.")};
}

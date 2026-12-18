#include "../src/minecraftauthcontroller.h"
#include "minecraftauthfixture.h"
#include <QCoreApplication>
#include <QBuffer>
#include <QImage>
#include <QDir>
#include <QElapsedTimer>
#include <QThread>
#include <QTemporaryDir>
#include <QFile>
#include <QProcess>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using namespace MinecraftAuthFixture;
    using Kind=MinecraftAuth::Callback::Kind;
#ifdef Q_OS_WIN
    const auto argvList=app.arguments();
    if(argvList.size()==3 && argvList.at(1).startsWith("--store-")) {
        const auto mode=argvList.at(1);
        const auto root=argvList.at(2);
        const QString owner="1234567890ab4def8123456789ab0123";
        MinecraftSessionStore store(root);
        if(mode=="--store-create") return store.save({owner,"fake-refresh"})?0:30;
        if(mode=="--store-clear") return store.clear()?0:31;
        std::atomic_int calls{0};
        bool browserOpened=false;
        MinecraftAuthController ctl(nullptr,[&](const QUrl &){browserOpened=true;return false;},
            [&](Route route,const QByteArray &b,const QByteArray &t,ContentTransfer &work){
                return next(route,b,t,work,calls);
            },root);
        QObject::connect(&ctl,&MinecraftAuthController::changed,&app,[&]{
            if(ctl.busy()) return;
            QString error;
            app.exit(!browserOpened && calls==6 && ctl.nickname()=="FixturePlayer" &&
                     store.load(error)==MinecraftSessionStore::Account{owner,"fake-rotated"} ? 0 : 32);
        });
        QTimer::singleShot(0,&ctl,&MinecraftAuthController::restore);
        QTimer::singleShot(4000,&app,[&]{app.exit(33);});
        return app.exec();
    }
#endif
    const auto state=MinecraftAuth::random(), verifier=MinecraftAuth::random();
    const QString redir="http://localhost:42123/";
    const auto url=MinecraftAuth::authorize(redir,state,verifier);
    const QUrlQuery q(url);
    if(url.host()!="login.microsoftonline.com" || q.queryItemValue("code_challenge").toLatin1()!=MinecraftAuth::challenge(verifier) ||
       q.queryItemValue("code_challenge_method")!="S256" || url.toEncoded().contains(verifier)) return 1;
    if(MinecraftAuth::callback("/?state="+state+"&code=example",state).kind!=Kind::Code ||
       MinecraftAuth::callback("/?state="+state+"&code=example&code=second",state).kind!=Kind::Invalid ||
       MinecraftAuth::callback("/?state="+state+"&state="+state+"&code=example",state).kind!=Kind::Invalid ||
       MinecraftAuth::callback("/?state="+state+"&error=access_denied",state).kind!=Kind::Cancelled ||
       MinecraftAuth::callback("/?state="+state+"&code=foo%0d%0aBar",state).kind!=Kind::Invalid ||
       MinecraftAuth::callback("/?state="+QByteArray(43,'q')+"&code=example",state).kind!=Kind::Invalid) return 2;
    std::atomic_int called{0};
    ContentTransfer mock;
    auto requester=[&](Route route,const QByteArray &b,const QByteArray &t,ContentTransfer &work){
        return next(route,b,t,work,called);
    };
    const auto good=MinecraftAuth::exchange("example",redir,verifier,requester,mock);
    if(!good.identity || good.identity->name!="FixturePlayer" || called!=6 || good.identity->minecraftBearer!="fake-minecraft") return 3;
    called=0;
    const auto bad=MinecraftAuth::exchange("example",redir,verifier,[&](Route route,const QByteArray &b,const QByteArray &t,ContentTransfer &work){
        return next(route,b,t,work,called,true);
    },mock);
    if(bad.identity || called!=5) return 4;
    called=0;
    const auto expired=MinecraftAuth::exchange("example",redir,verifier,[&](Route route,const QByteArray &b,const QByteArray &t,ContentTransfer &work){
        auto r=next(route,b,t,work,called);
        if(route==Route::MinecraftLogin) r.body["expires_in"]=0;
        return r;
    },mock);
    if(expired.identity || called!=4) return 5;
    QUrl captured;
    MinecraftAuthController controller(nullptr,[&](const QUrl &u){captured=u;return true;},requester);
    auto wait=[](const std::function<bool()> &predicate) {
        QElapsedTimer time;time.start();
        while(!predicate() && time.elapsed()<4000) {QCoreApplication::processEvents();QThread::msleep(3);}
        return predicate();
    };
    called=0;
    if(!controller.begin() || captured.isEmpty() || !controller.busy()) return 6;
    QByteArray response;
    callback(&app,captured,true,false,[&](auto v){response=v;});
    if(!wait([&]{return !response.isEmpty();}) || !response.startsWith("HTTP/1.1 400") ||
       response.contains("code=example") || !controller.busy() || called!=0) return 7;
    response.clear();
    callback(&app,captured,false,false,[&](auto v){response=v;});
    if(!wait([&]{return !controller.busy() && !response.isEmpty();}) || !response.startsWith("HTTP/1.1 200") ||
       !response.contains("Referrer-Policy: no-referrer") || response.contains("code=example") ||
       controller.nickname()!="FixturePlayer" || called!=6) return 8;
    if(!controller.begin()) return 9;
    callback(&app,captured,false,true);
    if(!wait([&]{return !controller.busy();}) || controller.nickname()!="FixturePlayer" || called!=6) return 10;
    if(!controller.signOut() || !controller.nickname().isEmpty()) return 11;

    const QString textureA="https://textures.minecraft.net/texture/"+QString(64,'a');
    const QString textureB="https://textures.minecraft.net/texture/"+QString(64,'b');
    const auto skinRow=[](const QString &url,const QString &state="ACTIVE",const QString &variant="SLIM"){
        return QJsonObject{{"state",state},{"url",url},{"variant",variant}};
    };
    const auto chooseSkin=[](QJsonArray rows){return MinecraftAuth::activeSkin({{"skins",rows}});};
    const auto selected=chooseSkin({skinRow(textureA,"INACTIVE"),skinRow(textureB)});
    if(!selected || !selected->slim || selected->texture!=QUrl(textureB) ||
       chooseSkin({skinRow(textureA),skinRow(textureB)}) || chooseSkin({skinRow(textureA,"INACTIVE")}) ||
       chooseSkin({skinRow(textureA,"ACTIVE","UNKNOWN")})) return 25;
    for(const auto &candidate:{QString(textureA).replace("https://","http://"),
            QString(textureA).replace("textures.minecraft.net","textures.minecraft.net.example.invalid"),
            QString(textureA).replace("textures.minecraft.net","user@textures.minecraft.net"),
            QString(textureA).replace("/texture/","/texture/%61"),
            QString(textureA).replace("/texture/",":443/texture/"),
            textureA+"?x=1",textureA+"#x"})
        if(chooseSkin({skinRow(candidate)})) return 26;
    for(const bool active:{true,false}) {
        QUrl skinLogin;
        std::atomic_int calls{0}, official{0}, fallback{0};
        MinecraftAuthController controller(nullptr,[&](const QUrl &u){skinLogin=u;return true;},
            [&](Route route,const QByteArray &b,const QByteArray &t,ContentTransfer &work){
                auto r=next(route,b,t,work,calls);
                if(route==Route::Profile) r.body["skins"]=active ? QJsonArray{skinRow(textureA)} : QJsonArray{};
                return r;
            },{},[&](const QUrl &,bool,ContentTransfer &)->QVariantMap {
                ++official; return {};
            },[&](const QString &,const QString &,ContentTransfer &)->QVariantMap {
                ++fallback; return {{"face","stale-session-skin"}};
            });
        if(!controller.begin()) return 90;
        callback(&app,skinLogin,false,false);
        if(!wait([&]{return !controller.nickname().isEmpty();})) return 91;
        if(active && !wait([&]{return official.load()==1;})) return 91;
        QElapsedTimer settle; settle.start();
        while(settle.elapsed()<200) {app.processEvents(); QThread::msleep(3);}
        if(fallback.load()!=0 || !controller.profileSkin().isEmpty()) return 92;
    }
    {
        struct SkinLifecycle {
            std::atomic_int account{0};
            std::atomic_bool secondStarted{false}, secondReleased{false}, secondCancelled{false};
        };
        auto state=std::make_shared<SkinLifecycle>();
        QUrl skinLogin;
        std::atomic_int skinAuthCalls{0};
        MinecraftAuthController withSkin(nullptr,[&](const QUrl &u){skinLogin=u;return true;},
            [&](Route route,const QByteArray &b,const QByteArray &t,ContentTransfer &work){
                auto r=next(route,b,t,work,skinAuthCalls);
                if(route==Route::Profile) {
                    const bool second=state->account.load()==1;
                    if(second) {
                        r.body["id"]="2234567890ab4def8123456789ab0123";
                        r.body["name"]="NextFixture";
                    }
                    r.body["skins"]=QJsonArray{skinRow(second?textureB:textureA)};
                }
                return r;
            },{},[state,textureA,textureB](const QUrl &url,bool slim,ContentTransfer &work)->QVariantMap {
                if(!slim) return {};
                if(url==QUrl(textureA)) return {{"face","fixture-first"}};
                if(url!=QUrl(textureB)) return {};
                state->secondStarted=true;
                QElapsedTimer timer; timer.start();
                while(!state->secondReleased && timer.elapsed()<4000) QThread::msleep(3);
                state->secondCancelled=work.cancelled();
                // Force a late result to prove the controller discards it anyway.
                return {{"face","fixture-second"}};
            });
        if(!withSkin.begin()) return 27;
        callback(&app,skinLogin,false,false);
        if(!wait([&]{return withSkin.profileSkin().value("face")=="fixture-first";})) return 27;
        state->account=1;
        if(!withSkin.begin()) return 28;
        callback(&app,skinLogin,false,false);
        if(!wait([&]{return state->secondStarted.load();}) || withSkin.nickname()!="NextFixture" ||
           !withSkin.profileSkin().isEmpty()) return 28;
        if(!withSkin.signOut()) return 29;
        state->secondReleased=true;
        if(!wait([&]{return state->secondCancelled.load();}) || !withSkin.profileSkin().isEmpty()) return 29;
    }

    {
        const auto png=[](int height){
            QImage image(64,height,QImage::Format_ARGB32);
            image.fill(QColor("#946B4A"));
            QByteArray bytes;
            QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);
            return image.save(&buffer,"PNG") ? bytes.toBase64() : QByteArray{};
        };
        struct UploadCase {
            int calls=0, posts=0;
            bool wrongBefore=false,wrongAfter=false,cancelBefore=false,rejectUpload=false;
        };
        const auto verify=[&](UploadCase &path,bool slim,int height,ContentTransfer &transfer) {
            const auto body=png(height);
            return MinecraftAuth::uploadSkin(*good.identity,body,slim,
                [&](Route route,const QByteArray &b,const QByteArray &bearer,ContentTransfer &task)->Result {
                    ++path.calls;
                    if(bearer!="fake-minecraft") return {};
                    if(route==Route::Profile) {
                        if(!b.isEmpty()) return {};
                        if(path.cancelBefore) task.cancel();
                        return {200,QJsonObject{{"id",path.wrongBefore?"2234567890ab4def8123456789ab0123":"1234567890ab4def8123456789ab0123"}},true};
                    }
                    ++path.posts;
                    if(route!=(slim?Route::SkinSlim:Route::SkinClassic) || b.isEmpty() || b.size()>64*1024) return {};
                    if(path.rejectUpload) return {429,{},false};
                    return {200,QJsonObject{{"id",path.wrongAfter?"2234567890ab4def8123456789ab0123":"1234567890ab4def8123456789ab0123"},
                        {"skins",QJsonArray{skinRow(textureA,"ACTIVE",slim?"SLIM":"CLASSIC")}}},true};
                },transfer);
        };
        UploadCase normal; ContentTransfer normalTransfer;
        const auto changed=verify(normal,true,64,normalTransfer);
        if(!changed.ok || !changed.skin || changed.skin->texture!=QUrl(textureA) || !changed.skin->slim ||
           normal.calls!=2 || normal.posts!=1) return 34;
        UploadCase legacy; ContentTransfer legacyTransfer;
        if(!verify(legacy,false,32,legacyTransfer).ok || legacy.posts!=1) return 35;
        UploadCase invalid; ContentTransfer invalidTransfer;
        if(verify(invalid,true,32,invalidTransfer).ok || invalid.calls!=0 ||
           verify(invalid,false,128,invalidTransfer).ok || invalid.calls!=0) return 36;
        UploadCase wrongBefore;wrongBefore.wrongBefore=true; ContentTransfer wrongBeforeTransfer;
        if(verify(wrongBefore,true,64,wrongBeforeTransfer).ok || wrongBefore.calls!=1 || wrongBefore.posts!=0) return 37;
        UploadCase wrongAfter;wrongAfter.wrongAfter=true; ContentTransfer wrongAfterTransfer;
        if(verify(wrongAfter,true,64,wrongAfterTransfer).ok || wrongAfter.calls!=2 || wrongAfter.posts!=1) return 38;
        UploadCase cancelled;cancelled.cancelBefore=true; ContentTransfer stoppedTransfer;
        if(verify(cancelled,true,64,stoppedTransfer).ok || cancelled.calls!=1 || cancelled.posts!=0) return 39;
        UploadCase limited;limited.rejectUpload=true; ContentTransfer limitedTransfer;
        if(verify(limited,true,64,limitedTransfer).ok || limited.posts!=1) return 40;
    }
    const QString owner="1234567890ab4def8123456789ab0123";
    const auto refreshed=MinecraftAuth::refresh(owner,"fake-refresh",requester,mock);
    if(!refreshed.identity || refreshed.identity->id!=owner || refreshed.refresh!="fake-rotated" || called!=12) return 12;
    const auto mismatch=MinecraftAuth::refresh("2234567890ab4def8123456789ab0123","fake-refresh",requester,mock);
    if(mismatch.identity || !mismatch.refresh.isEmpty() || called!=18) return 13;
#ifdef Q_OS_WIN
    QTemporaryDir root;
    if(!root.isValid()) return 14;
    MinecraftSessionStore store(root.path());
    MinecraftSessionStore::Account old{owner,"fake-refresh"}, newer{owner,"fake-rotated"};
    const auto original=store.save(old);
    QFile file(root.filePath("microsoft-session.bin"));
    if(!original || !file.open(QIODevice::ReadOnly)) return 15;
    auto sealed=file.readAll();file.close();
    if(sealed.isEmpty() || sealed.contains("fake-refresh") || sealed.contains(owner.toLatin1())) return 16;
    QString error;
    if(store.load(error)!=old || !error.isEmpty()) return 17;
    bool openedBrowser=false;
    MinecraftAuthController resumed(nullptr,[&](const QUrl &){openedBrowser=true;return false;},requester,root.path());
    resumed.restore();
    if(!wait([&]{return !resumed.busy();}) || resumed.nickname()!="FixturePlayer" ||
       openedBrowser || store.load(error)!=newer || !error.isEmpty()) return 18;
    if(store.save(old,&old) || store.load(error)!=newer) return 19;
    if(!resumed.signOut() || store.load(error) || !error.isEmpty() || store.save(newer,&newer)) return 20;
    if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return 21;
    sealed[sealed.size()/2]=sealed[sealed.size()/2] ^ 0x55;
    if(file.write(sealed)!=sealed.size()) return 22;
    file.close();
    if(store.load(error) || error.isEmpty() || !store.clear()) return 23;
    const auto run=[&](const QString &mode){
        QProcess child;
        child.start(app.applicationFilePath(),{mode,root.path()});
        return child.waitForFinished(6500) && child.exitStatus()==QProcess::NormalExit && child.exitCode()==0;
    };
    if(!run("--store-create") || !run("--store-restore") || !run("--store-clear") ||
       store.load(error) || !error.isEmpty()) return 24;
#endif
    return 0;
}

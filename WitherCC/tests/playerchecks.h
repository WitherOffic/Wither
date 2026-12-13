#pragma once
// Shared test executable provides writeFile/readFile, waitFor and the disposable Java home.
namespace PlayerChecks {
inline int child() {
    auto info=[](const QByteArray &line){
        std::printf("[12:13:14] [Server thread/INFO]: %s\n",line.constData());
        std::fflush(stdout);
    };
    info("Done (0.9s)! For help, type \"help\"");
    char buffer[128];
    while(std::fgets(buffer,sizeof(buffer),stdin)) {
        const auto cmd=QByteArray(buffer).trimmed();
        QFile received("received.txt");
        if(!received.open(QIODevice::WriteOnly|QIODevice::Append) || received.write(cmd+'\n')!=cmd.size()+1) return 7;
        received.close();
        if(cmd=="stop") return 0;
        const auto scenario=readFile("commands.fixture");
        if(cmd=="save-all") {
            if(scenario=="partial") {
                std::printf("moment!)\n");
                info("Saved the game");
            } else info("Saving the game (this may take a moment!)");
            info("<Alex_1> Saved the game");
            std::fprintf(stderr,"[12:13:14] [Server thread/INFO]: Saved the world\n");
            std::fflush(stderr);
            if(scenario=="failed") {
                std::printf("[12:13:14] [Server thread/ERROR]: Failed to save level\n");
                info("Saved the game");
            } else if(scenario=="success") info("Saved the game");
            else if(scenario=="partial") {
                std::printf("[12:13:14] [Server thread/WARN]: Couldn't save chunk\n");
                std::fflush(stdout);
            }
            continue;
        }
        if(cmd.startsWith("gamemode ")) {
            const auto parts=cmd.split(' ');
            if(parts.size()!=3 || parts.last()!="Alex_1") return 11;
            auto mode=parts.at(1);
            if(mode.isEmpty()) return 12;
            mode[0]=mode.left(1).toUpper().at(0);
            const auto reply="Set Alex_1's game mode to "+mode+" Mode";
            info("<Steve> "+reply);
            std::fprintf(stderr,"[12:13:14] [Server thread/INFO]: %s\n",reply.constData());
            std::fflush(stderr);
            if(scenario=="wrong") {
                info("Set Steve's game mode to Survival Mode");
                info("Set Alex_1's game mode to Adventure Mode");
            } else {
                if(scenario=="disconnect") info("Alex_1 left the game");
                info(reply);
            }
            continue;
        }
        const QByteArray record=R"([{"uuid":"e7b5ca1b-cba1-49ae-80ca-6837fba72f3c","name":"Alex_1"}])";
        if(cmd=="list") {
            std::fprintf(stderr,"[12:13:14] [Server thread/INFO]: There are 1 of a max of 20 players online: Fake\n");
            std::fflush(stderr);
            info("<Alex_1> There are 1 of a max of 20 players online: Fake");
            info("There are 2 of a max of 20 players online: Fake");
            info("There are 2 of a max of 20 players online: Fake, fake");
            info("There are 1 of a max of 20 players online: @a");
            const auto response=readFile("roster.fixture");
            if(!response.isEmpty()) info(response);
            if(scenario=="partial") {
                std::printf("[12:13:14] [Server thread/INFO]: Saving the game (this may take a ");
                std::fflush(stdout);
            }
        } else if(cmd=="op Silent") {
            info("Made Silent a server operator");
        } else if(cmd=="kick Steve") {
            info("Kicked Steve: Kicked by an operator");
            info("<Alex_1> Steve left the game");
            std::fprintf(stderr,"[12:13:14] [Server thread/INFO]: Steve left the game\n");
            std::fflush(stderr);
        } else if(cmd=="kick Alex_1") {
            info("<Other> Alex_1 left the game");
            info("Kicked Alex_1: Kicked by an operator");
            info("Alex_1 left the game");
        } else if(cmd=="whitelist on" || cmd=="whitelist off") {
            if(!writeFile("server.properties",QByteArray("server-ip=127.0.0.1\nenable-status=false\nwhite-list=")+
                          (cmd.endsWith(" on")?"true\n":"false\n"))) return 8;
        } else {
            const QMap<QByteArray,QString> paths{
                {"whitelist add Alex_1","whitelist.json"},{"whitelist remove Alex_1","whitelist.json"},
                {"op Alex_1","ops.json"},{"deop Alex_1","ops.json"},
                {"ban Alex_1","banned-players.json"},{"pardon Alex_1","banned-players.json"}
            };
            const bool add=cmd=="op Alex_1" || cmd=="ban Alex_1" || cmd=="whitelist add Alex_1";
            if(!paths.contains(cmd) || !writeFile(paths.value(cmd),add?record:QByteArray("[]"))) return 9;
        }
    }
    return 10;
}
#define PLAYER_CHECK(test) do { if(!(test)){qWarning()<<"players failed at"<<__LINE__<<#test; return 1;} } while(false)
inline int run(const QTemporaryDir &tmp,const QString &home,bool commands=false) {
    const QString first="local-vanilla-server",second="local-server-5d1ccb88-c884-4ecd-98aa-70a53c4b7863";
    const QString old="local-server-1b9b75a6-2a91-47a3-b7d7-b796bf381eed";
    const QByteArray props="server-ip=127.0.0.1\nenable-status=false\nwhite-list=false\n";
    const QByteArray jar="player fixture";
    const QByteArray roster="There are 2 of a max of 20 players online: Steve, Alex_1";
    auto create=[&](QString id,QString version,int java){
        const auto root=tmp.filePath(id)+"/";
        const auto sha=QString::fromLatin1(QCryptographicHash::hash(jar,QCryptographicHash::Sha1).toHex());
        const auto meta=QJsonDocument(QJsonObject{{"id",version},{"javaVersion",QJsonObject{{"majorVersion",java}}},
            {"downloads",QJsonObject{{"server",QJsonObject{{"size",jar.size()},{"sha1",sha}}}}}}).toJson();
        return QDir().mkpath(root) && writeFile(root+"version.json",meta) && writeFile(root+"server.jar",jar) &&
            writeFile(root+"eula.txt","eula=true\n") && writeFile(root+"server.properties",props) &&
            writeFile(root+"roster.fixture",roster) && writeFile(root+"ops.json","[]") &&
            writeFile(root+"whitelist.json","[]") && writeFile(root+"banned-players.json","[]");
    };
    PLAYER_CHECK(create(first,"1.20.1",17) && create(second,"1.21.1",21) && create(old,"1.17.1",17));
    VanillaServerControl ctl(tmp.path(),nullptr,{},{}); // No HTTP or socket transport.
    ServerPlayers model(*ctl.console(),nullptr,false);
    QObject::connect(&ctl,&VanillaServerControl::playerAccessChanged,&model,[&]{model.setDirectory(ctl.playerAccess());});
    auto state=[&]{return ctl.playerAccess();};
    auto session=[&]{return state().value("run").toString();};
    auto rev=[&]{return state().value("revision").toString();};
    auto operation=[&]{return state().value("operation").toMap();};
    auto start=[&]{return ctl.start(false) && waitFor([&]{return ctl.ready();}) && !session().isEmpty();};
    auto stop=[&]{return ctl.stop() && waitFor([&]{return !ctl.running();});};
    auto result=[&](QString expected){
        return waitFor([&]{return !state().value("busy").toBool();}) && operation().value("state")==expected;
    };
    auto action=[&](QString key,QString name="Alex_1"){
        return ctl.playerAction(ctl.selectedProfile(),session(),rev(),key,name);
    };
    auto apply=[&](QString key,QString name="Alex_1"){
        return action(key,name).value("state")=="sent" && result("confirmed") && operation()["action"]==key;
    };
    auto refresh=[&]{
        return ctl.refreshPlayers(ctl.selectedProfile(),session())["state"]=="sent" && result("confirmed");
    };
    const auto dir=tmp.filePath(first)+"/";
    if(commands) {
        auto save=[&]{return ctl.saveRunningWorld(ctl.selectedProfile(),session());};
        auto mode=[&](QString value,QString name="Alex_1"){
            return ctl.setPlayerGameMode(ctl.selectedProfile(),session(),rev(),name,value);
        };
        auto scenario=[&](QByteArray data){return writeFile(dir+"commands.fixture",data);};
        PLAYER_CHECK(save()["code"]=="run" && start() && state()["canSaveWorld"].toBool());
        const auto run=session();
        PLAYER_CHECK(ctl.saveRunningWorld(second,run)["code"]=="profile" && scenario("success"));
        QVariantMap submitted;
        PLAYER_CHECK(QMetaObject::invokeMethod(&ctl,"saveRunningWorld",Qt::DirectConnection,Q_RETURN_ARG(QVariantMap,submitted),
                                              Q_ARG(QString,first),Q_ARG(QString,run)));
        PLAYER_CHECK(submitted["state"]=="sent" && !state()["canSaveWorld"].toBool() && save()["code"]=="busy" &&
                     result("confirmed") && operation()["code"]=="saved" && !state().contains("online"));
        PLAYER_CHECK(mode("creative")["code"]=="not-online" && refresh());
        const auto initial=rev();
        PLAYER_CHECK(mode("0")["code"]=="invalid-mode" && mode("creative\nstop")["code"]=="invalid-mode" &&
                     mode("creative","@a")["code"]=="invalid-name" && mode("survival","Alex_1\n")["code"]=="invalid-name" &&
                     mode("creative","alex_1")["code"]=="not-online" && action("save-all","")["code"]=="invalid-action");
        const QStringList modes{"survival","creative","adventure","spectator"};
        PLAYER_CHECK(state()["gameModes"].toStringList()==modes);
        for(const auto &value:modes) {
            const auto sent=mode(value);
            PLAYER_CHECK(sent["state"]=="sent" && sent["mode"]==value && save()["code"]=="busy" &&
                         result("confirmed") && operation()["code"]=="mode-reply" && operation()["id"]==sent["id"]);
        }
        PLAYER_CHECK(ctl.setPlayerGameMode(first,run,initial,"Alex_1","creative")["code"]=="stale");
        PLAYER_CHECK(readFile(dir+"received.txt")=="save-all\nlist\ngamemode survival Alex_1\ngamemode creative Alex_1\n"
                                                    "gamemode adventure Alex_1\ngamemode spectator Alex_1\n");
        PLAYER_CHECK(scenario("wrong") && mode("survival")["state"]=="sent" && result("unconfirmed") &&
                     operation()["code"]=="timeout");
        PLAYER_CHECK(scenario("disconnect") && mode("creative")["state"]=="sent" && result("unconfirmed") &&
                     operation()["code"]=="player-changed" && mode("creative")["code"]=="not-online");
        PLAYER_CHECK(scenario("failed") && save()["state"]=="sent" && result("failed") && operation()["code"]=="save-error");
        PLAYER_CHECK(scenario("partial") && refresh());
        // The beginning of this reply was already queued before save-all.
        QThread::msleep(40);
        QCoreApplication::processEvents();
        PLAYER_CHECK(save()["state"]=="sent" && result("failed") && operation()["code"]=="save-error");
        PLAYER_CHECK(scenario("no-ack") && save()["state"]=="sent" &&
                     waitFor([&]{return !state()["busy"].toBool();},10000) &&
                     operation()["state"]=="unconfirmed" && operation()["code"]=="timeout");
        PLAYER_CHECK(save()["state"]=="sent" && stop() && operation()["code"]=="interrupted");
        PLAYER_CHECK(start() && session()!=run && ctl.saveRunningWorld(first,run)["code"]=="run" &&
                     ctl.setPlayerGameMode(first,run,rev(),"Alex_1","survival")["code"]=="run" && stop());
        PLAYER_CHECK(ctl.selectProfile(old) && start() && save()["code"]=="unsupported" &&
                     mode("creative")["code"]=="unsupported" && stop());
        PLAYER_CHECK(writeFile(home+"/release","JAVA_VERSION=\"21.0.2\"\n") &&
                     writeFile(tmp.filePath(second+"/commands.fixture"),"success") &&
                     ctl.selectProfile(second) && start() && refresh() && mode("spectator")["state"]=="sent" &&
                     result("confirmed") && save()["state"]=="sent" && result("confirmed") && stop());
        PLAYER_CHECK(readFile(tmp.filePath(second+"/received.txt"))=="list\ngamemode spectator Alex_1\nsave-all\nstop\n" &&
                     readFile(dir+"server.properties")==props);
        return 0;
    }
    PLAYER_CHECK(!model.known() && ctl.refreshPlayers(first,"")["code"]=="run" && start());
    const auto run1=session();
    PLAYER_CHECK(!ctl.selectProfile(second) && !state().contains("online") && !QFileInfo::exists(dir+"received.txt"));
    PLAYER_CHECK(ctl.refreshPlayers(second,run1)["code"]=="profile" && refresh());
    PLAYER_CHECK(model.known() && model.count()==2 && model.data(model.index(0),Qt::DisplayRole)=="Alex_1");
    model.setQuery("STE");PLAYER_CHECK(model.count()==1);
    model.setTab(1);PLAYER_CHECK(model.known() && model.count()==0 && state()["whitelistEnabled"]==false);
    const auto initial=rev();
    for(const auto &bad:QStringList{"","Alex_1\nstop","Alex_1\n","Alex_1\r","@a","A B","a;b","/stop","Игрок",
                                   "12345678901234567",QString("Alex")+QChar(0)+"_1"}) {
        PLAYER_CHECK(action("op",bad)["code"]=="invalid-name");
    }
    PLAYER_CHECK(action("whitelistOn")["code"]=="invalid-name" && action("kick","Unknown")["code"]=="not-online" &&
        action("op\nstop")["code"]=="invalid-action" && action("stop")["code"]=="invalid-action" &&
        ctl.playerAction(second,run1,initial,"op","Alex_1")["code"]=="profile");
    PLAYER_CHECK(readFile(dir+"received.txt")=="list\n");
    PLAYER_CHECK(action("whitelistAdd")["state"]=="sent" && action("op")["code"]=="busy" && result("confirmed"));
    PLAYER_CHECK(model.count()==1 && ctl.playerAction(first,run1,initial,"op","Alex_1")["code"]=="stale");
    PLAYER_CHECK(action("whitelistAdd","alex_1")["code"]=="unchanged" && apply("whitelistRemove"));
    PLAYER_CHECK(apply("whitelistOn","") && state()["whitelistEnabled"]==true && apply("whitelistOff",""));
    model.setTab(2);
    PLAYER_CHECK(apply("op") && model.count()==1 && apply("deop") && model.count()==0);
    model.setTab(3);
    PLAYER_CHECK(apply("ban") && model.count()==1 && apply("pardon") && model.count()==0);
    model.setTab(0);
    PLAYER_CHECK(apply("kick") && operation()["code"]=="kick-left" && model.count()==1 &&
                 action("kick")["code"]=="not-online");
    PLAYER_CHECK(readFile(dir+"received.txt")=="list\nwhitelist add Alex_1\nwhitelist remove Alex_1\nwhitelist on\n"
                 "whitelist off\nop Alex_1\ndeop Alex_1\nban Alex_1\npardon Alex_1\nkick Alex_1\n");
    PLAYER_CHECK(action("kick","Steve")["state"]=="sent" && result("unconfirmed") &&
                 operation()["code"]=="timeout" && !model.known());
    PLAYER_CHECK(writeFile(dir+"ops.json","[ ]") && action("op")["code"]=="stale");
    PLAYER_CHECK(writeFile(dir+"whitelist.json",R"([{"name":"Steve","uuid":"wrong"}])") &&
                 writeFile(dir+"ops.json","[") && writeFile(dir+"roster.fixture","There are 0 of a max of 20 players online: ") &&
                 refresh() && model.known() && model.count()==0 && !state().contains("whitelist") &&
                 !state().contains("operators") && state().contains("bans"));
    model.setTab(1);
    PLAYER_CHECK(!model.known() && action("whitelistAdd")["code"]=="unknown" &&
                 state()["errors"].toMap()["whitelist"]=="invalid");
    const QByteArray duplicate=R"([{"name":"Sam","uuid":"e7b5ca1b-cba1-49ae-80ca-6837fba72f3c"},
                                  {"name":"Fred","uuid":"e7b5ca1bcba149ae80ca6837fba72f3c"}])";
    PLAYER_CHECK(writeFile(dir+"ops.json",duplicate) && writeFile(dir+"whitelist.json","[]") &&
                 writeFile(dir+"white-list.txt","Steve") && QFile::remove(dir+"banned-players.json") &&
                 writeFile(dir+"server.properties","server-ip=127.0.0.1\nenable-status=false\n") && refresh());
    const auto errors=state()["errors"].toMap();
    PLAYER_CHECK(errors["operators"]=="ambiguous" && errors["whitelist"]=="migration" &&
                 errors["bans"]=="unavailable" && errors["whitelistEnabled"]=="missing-key" &&
                 action("whitelistOn","")["code"]=="unknown" && action("op")["code"]=="unknown");
    PLAYER_CHECK(writeFile(dir+"ops.json","[]") && QFile::remove(dir+"white-list.txt") &&
                 writeFile(dir+"banned-players.json","[]") && writeFile(dir+"server.properties",props) &&
                 refresh() && state()["errors"].toMap().isEmpty());
    PLAYER_CHECK(action("op","Silent")["state"]=="sent" && result("unconfirmed") &&
                 operation()["code"]=="timeout" && state()["operators"].toStringList().isEmpty());
    PLAYER_CHECK(writeFile(dir+"roster.fixture","") && ctl.refreshPlayers(first,run1)["state"]=="sent" &&
                 result("unconfirmed") && !state().contains("online") && state().contains("operators"));
    PLAYER_CHECK(action("op","Silent")["state"]=="sent" && stop() && operation()["code"]=="interrupted" && !model.known());
    PLAYER_CHECK(start() && session()!=run1 && ctl.refreshPlayers(first,run1)["code"]=="run" &&
                 ctl.playerAction(first,run1,initial,"op","Alex_1")["code"]=="run" && stop());
    PLAYER_CHECK(ctl.selectProfile(old) && start() && !state()["supported"].toBool() &&
        ctl.refreshPlayers(old,session())["code"]=="unsupported" && action("op")["code"]=="unsupported" && stop() &&
        readFile(tmp.filePath(old+"/received.txt"))=="stop\n");
    PLAYER_CHECK(writeFile(home+"/release","JAVA_VERSION=\"21.0.2\"\n") && ctl.selectProfile(second) && start() &&
                 ctl.refreshPlayers(first,session())["code"]=="profile" && refresh() && apply("whitelistAdd") && stop());
    PLAYER_CHECK(readFile(tmp.filePath(second+"/received.txt"))=="list\nwhitelist add Alex_1\nstop\n" &&
                 readFile(dir+"whitelist.json")=="[]" && readFile(dir+"server.properties")==props);
    return 0;
}
#undef PLAYER_CHECK
}

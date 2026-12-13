#include "vanillaservercontrol.h"
#include "serverworld.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

namespace {
using PlayerAdmin::Command;
using enum PlayerAdmin::Command;
const QMap<QString,Command> modes{
    {"survival",Survival},{"creative",Creative},{"adventure",Adventure},{"spectator",Spectator}
};
const QMap<QString,Command> actions{
    {"whitelistAdd",Allow},{"whitelistRemove",Disallow},{"whitelistOn",Enable},{"whitelistOff",Disable},
    {"op",Op},{"deop",Deop},{"ban",Ban},{"pardon",Pardon},{"kick",Kick}
};
struct File {QString key,leaf,legacy;};
const File files[]{
    {"whitelist","whitelist.json","white-list.txt"},{"operators","ops.json","ops.txt"},
    {"bans","banned-players.json","banned-players.txt"},{"whitelistEnabled","server.properties",{}}
};
const File &target(Command cmd) {
    switch(cmd) {
    case Op: case Deop: return files[1];
    case Ban: case Pardon: return files[2];
    case Enable: case Disable: return files[3];
    default: return files[0];
    }
}
bool adding(Command cmd) {return cmd==Allow || cmd==Enable || cmd==Op || cmd==Ban;}
QString revision() {return QUuid::createUuid().toString(QUuid::WithoutBraces);}
QVariantMap reject(const QString &code,const QString &message) {
    return {{"state","rejected"},{"code",code},{"message",message}};
}
struct Snapshot {
    QVariant value;
    QByteArray hash;
    QMap<QString,QUuid> ids;
    QString error="invalid";
};
Snapshot readAccess(const QString &dir,const File &spec) {
    const QDir root(dir);
    if(!PackFiles::plainDirectoryTree(dir)) return {.error="unavailable"};
    if(!spec.legacy.isEmpty()) {
        const QFileInfo old(root.filePath(spec.legacy));
        if(old.exists() || PackFiles::redirected(old)) return {.error="migration"};
    }
    const QFileInfo path(root.filePath(spec.leaf));
    const auto limit=spec.legacy.isEmpty()?65536:4*1024*1024;
    QFile file(path.absoluteFilePath());
    if(!path.isFile() || PackFiles::redirected(path) || path.size()>limit || !file.open(QIODevice::ReadOnly))
        return {.error="unavailable"};
    const auto bytes=file.read(limit+1);
    if(bytes.isEmpty() || bytes.size()!=path.size() || !file.atEnd() || file.error()!=QFile::NoError) return {};
    Snapshot result;
    result.hash=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
    if(spec.legacy.isEmpty()) {
        const auto doc=ServerWorld::parse(bytes,true);
        if(!doc.ok) return {};
        for(const auto &line:doc.lines) if(line.key=="white-list") {
            const auto v=line.value.trimmed().toLower();
            if(v!="true" && v!="false") return {};
            result.value=(v=="true");
            return result;
        }
        return {.error="missing-key"};
    }
    const auto doc=QJsonDocument::fromJson(bytes);
    if(!doc.isArray() || doc.array().size()>32768) return {};
    static const QRegularExpression uuid(R"(\A(?:[a-fA-F0-9]{32}|[a-fA-F0-9]{8}(?:-[a-fA-F0-9]{4}){3}-[a-fA-F0-9]{12})\z)");
    QSet<QUuid> used;
    QStringList names;
    for(const auto &row:doc.array()) {
        const auto o=row.toObject();
        const auto name=o["name"].toString(),raw=o["uuid"].toString();
        if(!PlayerAdmin::validName(name) || !uuid.match(raw).hasMatch()) return {};
        auto formatted=raw;
        if(raw.size()==32) for(auto i:{20,16,12,8}) formatted.insert(i,'-');
        const QUuid id(formatted);
        if(id.isNull()) return {};
        if(used.contains(id) || result.ids.contains(name.toLower())) return {.error="ambiguous"};
        used.insert(id);result.ids.insert(name.toLower(),id);names.append(name);
    }
    names.sort(Qt::CaseInsensitive);
    result.value=names;
    return result;
}
void store(PlayerAdmin::State &state,const File &file,const Snapshot &data) {
    if(data.value.isValid()) {
        state.errors.remove(file.key);
        state.files[file.key]=data.value;
        state.hashes[file.key]=data.hash;
    } else {
        state.errors[file.key]=data.error;
        state.files.remove(file.key);
        state.hashes.remove(file.key);
    }
}
bool includes(const Snapshot &snapshot,Command cmd,const QString &name) {
    return PlayerAdmin::takesName(cmd)?snapshot.ids.contains(name.toLower()):snapshot.value.toBool();
}
std::optional<QStringList> roster(const QString &message) {
    static const QRegularExpression pattern(R"(\AThere are ([0-9]{1,5}) of a max of [0-9]{1,10} players online: ?(.*)\z)");
    const auto m=pattern.match(message);
    if(!m.hasMatch()) return std::nullopt;
    QStringList names;
    if(!m.captured(2).isEmpty()) names=m.captured(2).split(", ");
    if(m.captured(1).toInt()!=names.size()) return std::nullopt;
    QSet<QString> seen;
    for(const auto &name:names) {
        if(!PlayerAdmin::validName(name) || seen.contains(name.toLower())) return std::nullopt;
        seen.insert(name.toLower());
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}
}

bool VanillaServerControl::supportsPlayers() const {
    const auto version=version_.value("id").toString();
    return loader()=="Vanilla" && (version=="1.20.1" || version=="1.21.1");
}
QVariantMap VanillaServerControl::playerAccess() const {
    const auto run=runtime_.playerRun();
    const bool active=supportsPlayers() && !run.isEmpty();
    QVariantMap out{{"profile",selected_},{"run",run},{"supported",supportsPlayers()},{"available",active},
                    {"operation",players_.operation},{"busy",players_.poll.isActive() || bool(backup_.task)}};
    if(active) {
        out["gameModes"]=QStringList{"survival","creative","adventure","spectator"};
        out["canSaveWorld"]=!players_.poll.isActive() && !backup_.task;
    }
    if(active && players_.profile==selected_ && players_.run==run) {
        out.insert(players_.files);
        out["errors"]=players_.errors;
        out["revision"]=players_.revision;
        if(players_.listed) out["online"]=players_.online;
    }
    return out;
}
void VanillaServerControl::setupPlayers() {
    players_.expiry.setSingleShot(true);
    connect(&players_.expiry,&QTimer::timeout,this,[this]{
        players_.listed=false;
        players_.online.clear();
        players_.revision=revision();
        emit playerAccessChanged();
    });
    connect(&players_.poll,&QTimer::timeout,this,&VanillaServerControl::checkPlayers);
    connect(&runtime_,&ServerRuntime::playerLine,this,&VanillaServerControl::playerOutput);
    connect(&runtime_,&ServerRuntime::readyChanged,this,&VanillaServerControl::resetPlayers);
    connect(&runtime_,&ServerRuntime::finished,this,&VanillaServerControl::resetPlayers);
}
void VanillaServerControl::resetPlayers() {
    const bool interrupted=players_.poll.isActive();
    players_.expiry.stop();
    players_.poll.stop();
    players_.listed=false;
    players_.online.clear();
    players_.files.clear();
    players_.errors.clear();
    players_.hashes.clear();
    players_.revision.clear();
    players_.profile.clear();
    players_.run.clear();
    if(interrupted) {
        players_.operation["state"]="unconfirmed";
        players_.operation["code"]="interrupted";
        players_.operation["message"]=tr("Сервер остановлен до подтверждения.");
    } else if(!runtime_.playerRun().isEmpty() || players_.operation.value("profile")!=selected_)
        players_.operation.clear();
    emit playerAccessChanged();
}
QVariantMap VanillaServerControl::refreshPlayers(const QString &profile,const QString &run) {
    return dispatchPlayer(profile,run,{},List,"list",{});
}
QVariantMap VanillaServerControl::setPlayerGameMode(const QString &profile,const QString &run,const QString &rev,
                                                   const QString &name,const QString &mode) {
    const auto it=modes.constFind(mode);
    if(it==modes.cend()) return reject("invalid-mode",tr("Выбери один из доступных режимов игры."));
    return dispatchPlayer(profile,run,rev,it.value(),"gameMode",name);
}
QVariantMap VanillaServerControl::saveRunningWorld(const QString &profile,const QString &run) {
    return dispatchPlayer(profile,run,{},SaveWorld,"saveWorld",{});
}
QVariantMap VanillaServerControl::playerAction(const QString &profile,const QString &run,const QString &rev,
                                               const QString &action,const QString &name) {
    const auto it=actions.constFind(action);
    if(it==actions.cend()) return reject("invalid-action",tr("Неизвестное действие с игроком."));
    return dispatchPlayer(profile,run,rev,it.value(),action,name);
}
QVariantMap VanillaServerControl::dispatchPlayer(const QString &profile,const QString &run,const QString &rev,
                                                 Command cmd,const QString &action,const QString &name) {
    auto &s=players_;
    if(profile.isEmpty() || profile!=selected_) return reject("profile",tr("Выбери сервер заново."));
    if(!supportsPlayers()) return reject("unsupported",tr("Команды для этого загрузчика или версии не подтверждены."));
    if(run.isEmpty() || run!=runtime_.playerRun()) return reject("run",tr("Сервер ещё не готов или запуск изменился."));
    if(s.poll.isActive() || backup_.task) return reject("busy",tr("Дождись результата предыдущей команды."));
    if(PlayerAdmin::takesName(cmd)?!PlayerAdmin::validName(name):!name.isEmpty())
        return reject("invalid-name",tr("Проверь имя игрока Java Edition."));
    if(cmd!=List && cmd!=SaveWorld && (rev.isEmpty() || rev!=s.revision || profile!=s.profile || run!=s.run))
        return reject("stale",tr("Список изменился. Выбери игрока заново."));
    QUuid removing;
    if(cmd==Kick || PlayerAdmin::gameMode(cmd)) {
        if(!s.listed || !s.expiry.isActive() || !s.online.contains(name))
            return reject("not-online",tr("Обнови список игроков в сети."));
    } else if(cmd!=List && cmd!=SaveWorld) {
        const auto &file=target(cmd);
        const auto current=readAccess(dir_,file);
        if(!current.value.isValid() || current.hash!=s.hashes.value(file.key)) {
            store(s,file,current);
            s.revision=revision();
            emit playerAccessChanged();
            return current.value.isValid()?reject("stale",tr("Список изменился. Проверь данные и повтори действие.")):
                reject("unknown",tr("Не удалось проверить список или настройки доступа."));
        }
        if(!adding(cmd)) removing=current.ids.value(name.toLower());
        if(includes(current,cmd,name)==adding(cmd))
            return reject("unchanged",tr("Запрошенное состояние уже установлено."));
    }
    if(profile!=selected_ || !runtime_.writePlayerCommand(run,dir_,cmd,name))
        return reject("write",tr("Не удалось передать команду текущему процессу сервера."));
    s.profile=profile;s.run=run;s.pending=cmd;s.removing=removing;
    s.kicked=s.left=s.saving=false;
    s.since.start();
    if(cmd==List) {
        s.listed=false;s.online.clear();s.expiry.stop();
        for(const auto &file:files) store(s,file,readAccess(dir_,file));
    }
    s.revision=revision();
    s.operation={{"state","sent"},{"code","pending"},{"message",tr("Команда передана процессу. Ожидаю подтверждения.")},
                 {"action",action},{"name",name},{"profile",profile},{"run",run},{"id",revision()}};
    if(PlayerAdmin::gameMode(cmd)) s.operation["mode"]=modes.key(cmd);
    const auto result=s.operation;
    s.poll.start(150);
    emit playerAccessChanged();
    return result;
}
void VanillaServerControl::finishPlayers(const QString &state,const QString &code) {
    auto &s=players_;
    s.poll.stop();
    s.operation["state"]=state;
    s.operation["code"]=code;
    if(code=="save-error") s.operation["message"]=tr("Minecraft сообщил об ошибке сохранения мира.");
    else if(code=="saved") s.operation["message"]=tr("Сервер подтвердил сохранение мира.");
    else if(code=="mode-reply") s.operation["message"]=tr("Сервер подтвердил смену режима игры для %1.").arg(s.operation.value("name").toString());
    else if(code=="player-changed") s.operation["message"]=tr("Игрок вышел или подключился заново. Смена режима не подтверждена.");
    else if(state!="confirmed") s.operation["message"]=tr("Сервер не подтвердил результат. Обнови данные перед повтором.");
    else if(code=="roster") s.operation["message"]=s.errors.isEmpty()?tr("Получен список игроков в сети."):
        tr("Получен список игроков в сети. Часть данных доступа недоступна.");
    else s.operation["message"]=code=="file"?tr("Состояние доступа подтверждено в файле сервера."):
        tr("Сервер подтвердил отключение игрока.");
    s.revision=revision();
    emit playerAccessChanged();
}
void VanillaServerControl::checkPlayers() {
    auto &s=players_;
    if(!s.poll.isActive()) return;
    if(s.run!=runtime_.playerRun() || selected_!=s.profile) {resetPlayers();return;}
    const bool late=s.since.elapsed()>=PlayerAdmin::timeoutMs(s.pending);
    if(s.pending!=List && s.pending!=Kick && s.pending!=SaveWorld && !PlayerAdmin::gameMode(s.pending)) {
        const auto &file=target(s.pending);
        const auto snapshot=readAccess(dir_,file);
        const auto name=s.operation.value("name").toString();
        const bool changed=snapshot.hash!=s.hashes.value(file.key);
        const bool applied=snapshot.value.isValid() && includes(snapshot,s.pending,name)==adding(s.pending) &&
            (s.removing.isNull() || !snapshot.ids.values().contains(s.removing));
        if(applied || late) store(s,file,snapshot);
        if(applied && changed) {
            if(!late && s.since.elapsed()<PlayerAdmin::timeoutMs(s.pending)) {finishPlayers("confirmed","file");return;}
            finishPlayers("unconfirmed","timeout");return;
        }
    }
    if(late) {
        if(s.pending==Kick) {s.listed=false;s.online.clear();s.expiry.stop();}
        finishPlayers("unconfirmed","timeout");
    }
}
void VanillaServerControl::playerOutput(const QString &line,bool afterWrite) {
    auto &s=players_;
    if(s.run.isEmpty() || s.run!=runtime_.playerRun() || s.profile!=selected_) return;
    static const QRegularExpression frame(R"(\A\[[0-9]{2}:[0-9]{2}:[0-9]{2}\] \[Server thread/(INFO|WARN|ERROR)\]: (.*)\z)");
    const auto match=frame.match(line);
    if(!match.hasMatch()) return;
    const auto message=match.captured(2);
    const bool info=match.captured(1)=="INFO";
    const bool pending=afterWrite && s.poll.isActive() && s.since.elapsed()<PlayerAdmin::timeoutMs(s.pending);
    if(pending && s.pending==SaveWorld) {
        if(message.startsWith("Failed to save",Qt::CaseInsensitive) || message.startsWith("Couldn't save",Qt::CaseInsensitive)) {
            finishPlayers("failed","save-error");return;
        }
        if(info && message=="Saving the game (this may take a moment!)") s.saving=true;
        if(info && s.saving && (message=="Saved the game" || message=="Saved the world")) {
            finishPlayers("confirmed","saved");return;
        }
    }
    if(!info) return;
    if(pending && s.pending==List) {
        if(const auto names=roster(message)) {
            s.online=*names;s.listed=true;s.expiry.start(30000);
            finishPlayers("confirmed","roster");
        }
        return;
    }
    const auto name=s.operation.value("name").toString();
    const bool modePending=s.poll.isActive() && PlayerAdmin::gameMode(s.pending);
    if(pending && modePending && s.listed && s.online.contains(name)) {
        auto label=s.operation.value("mode").toString();
        label[0]=label.at(0).toUpper();
        if(message=="Set "+name+"'s game mode to "+label+" Mode") {
            finishPlayers("confirmed","mode-reply");return;
        }
    }
    const bool kick=pending && s.pending==Kick;
    if(kick && message=="Kicked "+name+": Kicked by an operator") s.kicked=true;
    static const QRegularExpression event(R"(\A([A-Za-z0-9_]{1,16}) (joined|left) the game\z)");
    const auto change=event.match(message);
    if(change.hasMatch()) {
        const auto player=change.captured(1);
        const bool joined=change.captured(2)=="joined";
        if(kick && player==name) {
            if(joined) {
                s.listed=false;s.online.clear();s.expiry.stop();
                finishPlayers("unconfirmed","rejoined");return;
            }
            s.left=true;
        }
        if(s.listed) {
            if(joined && !s.online.contains(player,Qt::CaseInsensitive)) {
                s.online.append(player);s.online.sort(Qt::CaseInsensitive);
            } else if(joined || !s.online.removeOne(player)) {
                s.online.clear();s.listed=false;s.expiry.stop();
            }
            s.revision=revision();
        }
        if(modePending && player==name) {finishPlayers("unconfirmed","player-changed");return;}
    }
    if(kick && s.left && s.kicked) {finishPlayers("confirmed","kick-left");return;}
    if(change.hasMatch()) emit playerAccessChanged();
}

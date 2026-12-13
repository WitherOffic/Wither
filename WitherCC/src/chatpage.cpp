#include "chatpage.h"
#include "relaycode.h"
#include <QDateTime>
#include <QJsonArray>
#include <QTimeZone>
#include <QVariantMap>

std::optional<ChatPage> parseChatPage(const QJsonObject &body,qint64 before) {
    if(before<0 || !body["messages"].isArray() || !body["has_older"].isBool()) return {};
    const auto messages=body["messages"].toArray();
    const auto older=body["has_older"].toBool();
    if(messages.size()>20 || (older && messages.isEmpty())) return {};
    ChatPage page;
    page.hasOlder=older;
    qint64 last=0;
    for(const auto &value:messages) {
        if(!value.isObject()) return {};
        const auto msg=value.toObject();
        const auto seq=msg["seq"].toInteger(-1), sent=msg["sent"].toInteger(-1);
        const auto text=msg["text"].toString();
        if(seq<=last || (before && seq>=before) || sent<0 || sent>253402300799 ||
           !msg["mine"].isBool() || text.isEmpty() || text.size()>1000) return {};
        if(!page.first) page.first=seq;
        if(!msg["mine"].toBool()) page.latestIncoming=seq;
        const auto date=QDateTime::fromSecsSinceEpoch(sent,QTimeZone::UTC).toLocalTime();
        const auto stamp=date.toString("dd.MM HH:mm");
        const auto mine=msg["mine"].toBool(), shared=msg["shared_pack"].toBool() || msg["share_code"].isString();
        const auto key=QString::number(seq);
        auto row=QVariantMap{{"text",text},{"time",stamp},{"mine",mine},{"sharedPack",shared},{"read",msg["read"].toBool()}};
        if(shared) {
            const auto raw=msg["share_code"].toString();
            if(const auto code=RelayCode::parse(raw)) {
                row.insert("attachment",code->preview);
                if((!mine && !code->screenshot) || (code->screenshot && code->bytes<=RelayCode::screenshotLimit)) {
                    page.attachments.insert(key,raw); // Tickets and keys never enter QML.
                    row.insert("attachmentId",key);
                }
            }
        }
        page.lines.append(row);
        page.ordered.insert(seq,CachedChatLine{row,sent});
        last=seq;
    }
    page.last=last;
    return page;
}

bool mergeChatLines(ChatLineCache &cache,QHash<QString,QString> &attachments,const ChatPage &page,qint64 cutoff) {
    for(auto line=cache.begin();line!=cache.end();) {
        if(cutoff>0 && line->sent<=cutoff && !page.ordered.contains(line.key())) {
            attachments.remove(QString::number(line.key()));
            line=cache.erase(line);
        } else ++line;
    }
    for(auto line=page.ordered.cbegin();line!=page.ordered.cend();++line) {
        cache.insert(line.key(),line.value());
        const auto key=QString::number(line.key());
        if(page.attachments.contains(key)) attachments.insert(key,page.attachments.value(key));
        else attachments.remove(key);
    }
    const bool trimmed=cache.size()>=1000;
    while(cache.size()>1000) {
        attachments.remove(QString::number(cache.firstKey()));
        cache.erase(cache.begin());
    }
    return trimmed;
}

QVariantList chatLineRows(const ChatLineCache &cache) {
    QVariantList rows;
    rows.reserve(cache.size());
    for(const auto &line:cache) rows.append(line.row);
    return rows;
}

#pragma once
#include <QJsonObject>
#include <QVariantList>
#include <QHash>
#include <QMap>
#include <optional>

struct CachedChatLine { QVariant row; qint64 sent=0; };
using ChatLineCache=QMap<qint64,CachedChatLine>;
struct ChatPage {
    ChatLineCache ordered;
    QVariantList lines;
    QHash<QString,QString> attachments;
    qint64 first=0,last=0,latestIncoming=0;
    bool hasOlder=false;
};
std::optional<ChatPage> parseChatPage(const QJsonObject &body,qint64 before);
bool mergeChatLines(ChatLineCache &cache,QHash<QString,QString> &attachments,const ChatPage &page,qint64 cutoff);
QVariantList chatLineRows(const ChatLineCache &cache);

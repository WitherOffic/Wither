#pragma once
#include "packmodaudit.h"
#include <QDateTime>

namespace PackModAuditReport {
inline QString render(const QVariantMap &result,const QString &loader,const QDateTime &stamp,bool includeFiles) {
    if(!result.contains("checked") || result.contains("notice")) return {};
    const auto number=[&](const QString &field){return qMax(0,result.value(field).toInt());};
    QStringList lines{
        QStringLiteral("Wither — проверка модов"),
        QStringLiteral("Снимок: %1").arg(stamp.toUTC().toString(Qt::ISODate)),
        QStringLiteral("Имена файлов: %1").arg(includeFiles?QStringLiteral("показаны"):QStringLiteral("скрыты"))
    };
    const auto kind=loader.toLower();
    if(QStringList{"fabric","quilt","forge","neoforge"}.contains(kind)) lines.append(QStringLiteral("Загрузчик: ")+kind);
    lines.append(QStringLiteral("Проверено JAR: %1; отключено: %2; не распознано: %3.")
        .arg(number("checked")).arg(number("disabled")).arg(number("unknown")));
    lines.append(QStringLiteral("Дубликаты ID: %1; зависимости не найдены в проверенных активных JAR: %2; из них найдены в отключённых: %3.")
        .arg(number("groups")).arg(number("missingCount")).arg(number("disabledMatches")));
    const auto files=[&](const QVariantMap &row,const QString &field) {
        QStringList names;
        if(includeFiles) for(const auto &name:row.value(field).toStringList()) {
            if(!PackContentFiles::validLeaf(name)) continue;
            bool readable=true;
            for(const auto &letter:name)
                if(letter.category()==QChar::Other_Control || letter.category()==QChar::Other_Format ||
                   letter.category()==QChar::Separator_Line || letter.category()==QChar::Separator_Paragraph) {
                    readable=false;break;
                }
            if(readable) names.append(name);
        }
        return names.join(QStringLiteral(", "));
    };
    for(const auto &value:result.value("duplicates").toList()) {
        const auto row=value.toMap();
        const auto id=row.value("id").toString();
        if(!PackModAudit::modId(id)) continue;
        const auto members=files(row,"files");
        lines.append(QStringLiteral("Дубликат %1 (%2)%3").arg(id).arg(row.value("count").toInt())
            .arg(members.isEmpty()?QString{}:QStringLiteral(": ")+members));
    }
    for(const auto &value:result.value("missingDependencies").toList()) {
        const auto row=value.toMap();
        const auto id=row.value("id").toString();
        if(!PackModAudit::modId(id)) continue;
        const auto consumers=files(row,"files"), disabled=files(row,"disabledFiles");
        lines.append(QStringLiteral("Не найден %1; требуется JAR: %2; отключённых совпадений: %3.")
            .arg(id).arg(row.value("count").toInt()).arg(row.value("disabledCount").toInt()));
        if(!consumers.isEmpty()) lines.append(QStringLiteral("  Требуют: ")+consumers);
        if(!disabled.isEmpty()) lines.append(QStringLiteral("  Отключены: ")+disabled);
    }
    const auto unknown=files(result,"unknownFiles");
    if(!unknown.isEmpty()) lines.append(QStringLiteral("Нераспознанные JAR: ")+unknown);
    if(number("skippedRequirements")) lines.append(QStringLiteral("Не проверены сложные или некорректные требования: %1.").arg(number("skippedRequirements")));
    if(result.value("limited").toBool() || result.value("dependencyLimited").toBool() || result.value("disabledLimited").toBool() ||
       number("groups")>50 || number("missingCount")>50)
        lines.append(QStringLiteral("Достигнут лимит. Показаны не все результаты."));
    const auto note=QStringLiteral("Локальная проверка ID. Версии и вложенные JAR не проверялись. Файлы не изменялись.\n");
    QString report;
    qsizetype bytes=0;
    for(const auto &line:lines) {
        bytes+=line.toUtf8().size()+1;
        if(bytes>96*1024) {report+=QStringLiteral("Достигнут лимит текста отчёта.\n");break;}
        report+=line+'\n';
    }
    return report+'\n'+note;
}
}

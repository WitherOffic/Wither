#pragma once
#include "packpending.h"

namespace PackCurseList {
struct Entry { int project,file; };
struct Rows { bool valid=false; QVector<Entry> required; };
inline Rows load(const QString &instance) {
    if(!PackFiles::plainDirectoryTree(instance)) return {};
    const auto doc=PackPending::json(QDir(instance).filePath("import-pending.json"),2*1024*1024);
    if(doc["Format"].toInt()!=1 || doc["Provider"].toString()!="CurseForge" || !doc["Required"].isArray()) return {};
    const auto list=doc["Required"].toArray();
    if(list.size()>15000) return {};
    QSet<quint64> seen;
    Rows result{true,{}};
    for(const auto &item:list) {
        const auto row=item.toObject();
        const auto project=row["Project"].toInteger(-1), file=row["File"].toInteger(-1);
        if(project<=0 || project>2147483647 || file<=0 || file>2147483647) return {};
        const auto key=(quint64(project)<<32)|quint64(file);
        if(seen.contains(key)) return {};
        seen.insert(key);
        result.required.append({int(project),int(file)});
    }
    return result;
}
inline QUrl projectUrl(int project) {
    return project>0?QUrl(QStringLiteral("https://www.curseforge.com/projects/%1").arg(project)):QUrl{};
}
inline QString label(const Entry &entry) {
    return QStringLiteral("Project ID: %1 · File ID: %2").arg(entry.project).arg(entry.file);
}
inline QVariantMap display(const QString &instance) {
    const auto all=load(instance);
    if(!all.valid) return {{"available",false}};
    QVariantList list;
    list.reserve(all.required.size());
    for(const auto &row:all.required) {
        list.append(QVariantMap{{"project",row.project},{"file",row.file},{"label",label(row)},
            {"url",projectUrl(row.project).toString()}});
    }
    return {{"available",true},{"rows",list}};
}
inline QString plainText(const Rows &all) {
    if(!all.valid || all.required.isEmpty()) return {};
    QString result=QStringLiteral("CurseForge — обязательные файлы\n");
    for(const auto &row:all.required) result+=label(row)+QStringLiteral(" — ")+projectUrl(row.project).toString()+'\n';
    return result;
}
}

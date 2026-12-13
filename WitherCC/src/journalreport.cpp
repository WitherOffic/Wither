#include "journalreport.h"
#include "logprivacy.h"
#include "packfiles.h"
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSaveFile>

QString JournalReport::clean(const QString &source) const {
    // Mirrors the Windows report format for the bundled synthetic diagnostics.
    // These are not real logs; the launcher never scans user directories here.
    static const QRegularExpression fields(
        QStringLiteral(R"mask(\b(https?://[^\s]+|(?:access[_-]?token|password|api[_-]?key|authorization)\s*[:=]\s*[^\r\n]+|(?:\d{1,3}\.){3}\d{1,3}(?::\d+)?|[A-Z]:[\\/][^\r\n]+)|\[(?<ipv6>[A-F0-9:]*:[A-F0-9:]+)\](?::\d+)?)mask"),
        QRegularExpression::CaseInsensitiveOption);
    const auto text=LogPrivacy::redact(source.left(256*1024),QStringLiteral("[скрыто]"));
    QString result;
    result.reserve(text.size());
    auto matches=fields.globalMatch(text);
    qsizetype start=0;
    while(matches.hasNext()) {
        const auto match=matches.next();
        result+=QStringView{text}.mid(start,match.capturedStart()-start);
        const auto candidate=match.captured(QStringLiteral("ipv6"));
        if (!candidate.isEmpty() && QHostAddress(candidate).protocol()!=QAbstractSocket::IPv6Protocol)
            result+=match.captured();
        else result+=QStringLiteral("[скрыто]");
        start=match.capturedEnd();
    }
    result+=QStringView{text}.mid(start);
    return result;
}
bool JournalReport::copyReport(const QString &source) const {
    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard || source.trimmed().isEmpty()) return false;
    clipboard->setText(clean(source),QClipboard::Clipboard);
    return true;
}
bool JournalReport::saveReport(const QUrl &file, const QString &source) const {
    const auto path=PackFiles::localSelection(file);
    if(path.isEmpty() || source.trimmed().isEmpty()) return false;
    const QFileInfo target(path);
    if(target.suffix().compare(QStringLiteral("txt"),Qt::CaseInsensitive)!=0 ||
       !PackFiles::portableName(target.fileName()) || !PackFiles::plainDirectoryTree(target.absolutePath()) ||
       PackFiles::redirected(target) || (target.exists() && !target.isFile())) return false;
    QSaveFile out(path);
    out.setDirectWriteFallback(false);
    const auto data=clean(source).toUtf8();
    return out.open(QIODevice::WriteOnly) && out.write(data)==data.size() && out.commit();
}

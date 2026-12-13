#pragma once
#include <QRegularExpression>
#include <QString>

namespace LogPrivacy {
// Input is a complete line, or a bounded multi-line report. Never join separate
// lines when consuming a field, including in JSON or command-line diagnostics.
inline QString redact(QString text,const QString &marker=QStringLiteral("[REDACTED]")) {
    static const QRegularExpression credential(QStringLiteral(
        "\\b(?:(?:(?:access|refresh|id)[_-]?token|password|api[_-]?key|authorization|client[_-]?secret|"
        "(?:set-)?cookie)[\"']?[ \\t]*[:=][ \\t]*|(?:access|refresh|id)[_-]?token[ \\t]+|bearer[ \\t]+)[^\\r\\n]+"),
        QRegularExpression::CaseInsensitiveOption);
    return text.replace(credential,marker);
}
}

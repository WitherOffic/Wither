#pragma once
#include <QByteArray>
#include <QString>
#include <functional>

namespace LauncherRollbackLab {
// Journal engine, currently compiled only into isolated Windows tools.
enum class Result { NotStarted, Promoted, Committed, RolledBack, Conflict, Busy, Error };
enum class Failure { EarlyExit, TimedOut, Cancelled, UntrustedReady };
enum class Edge {
    BeforeIntent, AfterIntent, BeforeOldMove, AfterOldMove, BeforeNewMove, AfterNewMove,
    AfterAwaiting, AfterRollbackDecision, BeforeQuarantine, AfterQuarantine, BeforeRestore,
    AfterRestore, AfterCommitDecision, AfterApprovalReceipt
};
using Hook=std::function<void(Edge)>;
struct Plan;
using CommitCheck=std::function<bool(const Plan &)>;
using RootCheck=std::function<bool(const QString &,const QString &)>;
struct Plan {
    QString version;
    QString nonce;
    QByteArray oldDigest;
    QByteArray newDigest;
};
struct Readiness {
    QString version;
    QString nonce;
};
bool ownsRoot(const QString &path,const QString &owner);
QByteArray treeDigest(const QString &path);
Result beginChecked(const QString &root,const QString &owner,const Plan &plan,const Hook &hook,const RootCheck &check,quint32 generation=1);
Result recoverChecked(const QString &root,const QString &owner,const QByteArray &baseline,const RootCheck &check,const CommitCheck &commit={},quint32 generation=1);
Result confirmChecked(const QString &root,const QString &owner,const Plan &plan,
                      const RootCheck &check,const CommitCheck &commit,const Hook &hook={},quint32 generation=1);
Result begin(const QString &root,const QString &owner,const Plan &plan,const Hook &hook={});
Result confirm(const QString &root,const QString &owner,const Readiness &ready,const Hook &hook={});
Result fail(const QString &root,const QString &owner,Failure reason,const Hook &hook={});
Result recover(const QString &root,const QString &owner,const Hook &hook={});
}

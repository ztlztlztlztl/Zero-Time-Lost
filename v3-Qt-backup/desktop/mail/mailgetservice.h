#pragma once
#include "mailaccountmanager.h"
#include "datatype.h"
#include "processworker.h"
#include <QObject>
#include <QJsonObject>
#include <functional>
class MailGetService : public QObject {
    Q_OBJECT
public:
    explicit MailGetService(QObject *parent=nullptr);
    void mailPolling(bool force=true);
    void mailHistory();
    void mailBody(const MailAccount &account,const QString &id);
    void restoreMail(const QString &address,const QString &id);
    void stop(){++generation;worker.stop();busy=false;restoring.clear();}
signals:
    void pollingOver(bool haveNew);
    void newMailBody(const QString &address,const QString &id,const QString &body);
    void getBodyOver(const QString &address,const QString &id);
    void bodyFailed(const QString &address,const QString &id,const QString &message);
    void status(const QString &message);
    void restoreFinished(const QString &address,const QString &id,bool success);
private:
    void run(const QJsonObject &request,std::function<void(const QJsonObject &,const QString &)> callback);
    void nextAccount();
    void markPendingSeen(const MailAccount &account);
    void importCloudMail(qint64 after,qint64 snapshot,const QString &before,const QString &server);
    ProcessWorker worker;
    QList<MailAccount> accounts;
    int index=0,drainBatches=0;
    bool busy=false,found=false,historyMode=false;
    QStringList errors;
    QSet<QString> restoring;
    quint64 generation=0;
    bool forceCloudPoll=false;
    bool serverMailImportStarted=false;
    QString serverMailImportError;
    QStringList serverMailAccounts;
};

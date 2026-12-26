#pragma once
#include "advancedfilter.h"
#include "datatype.h"
#include "helpsqliteioengine.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
class MailManager : public QObject {
    Q_OBJECT
  public:
    static MailManager *getInstance();
    bool initialize();
    bool ready() const {return initialized;}
    QList<MailBrief> query(const QString &text, const QString &account, int state, int limit, int offset = 0);
    QList<MailBrief> queryFiltered(const AdvancedFilter &filter, int state, int limit, int offset = 0);
    qint64 unreadCount() const;
    bool checkMail(QString address, QString uid);
    bool isReadOnly(const QString &address, const QString &uid) const;
    bool addMail(const MailBrief &mail);
    bool deleteMail(const QString &address, const QString &uid);
    bool restoreMail(const QString &address, const QString &uid, const QJsonObject &message);
    bool isDeleted(const QString &address, const QString &uid) const;
    bool setStar(const QString &address, const QString &uid, bool starred);
    QString getMailBody(const QString &address, const QString &uid);
    bool updateMailBody(const QString &address, const QString &uid, const QString &body);
    bool bodyLoaded(const QString &address, const QString &uid);
    void pinBody(const QString &address = {}, const QString &uid = {});
    bool pruneBodies();
    QString error() const;
    bool querySucceeded() const { return lastQueryOk; }
    QJsonObject syncState(const QString &address);
    QJsonObject pollStatus(const QString &address);
    bool setPollStatus(const QString &address, const QJsonObject &state);
    bool saveBatch(const QString &address, const QJsonObject &data, bool updateSync = true);
    bool importServerMessages(const QJsonArray &messages);
    QStringList pendingSeen(const QString &address);
    bool acknowledgeSeen(const QString &address, const QStringList &ids);
    qint64 oldestUid(const QString &address, const QString &validity);
    qint64 cloudSnapshot(const QString &server, const QStringList &accounts);
    bool saveCloudSnapshot(const QString &server, const QStringList &accounts, qint64 snapshot);
    void clearUp();
    QJsonArray cloudFlags(bool *ok = nullptr) const;
    QJsonObject cloudFlag(const QString &address, const QString &uid, bool *ok = nullptr) const;
    bool applyCloudFlags(const QJsonObject &flags, bool notify = true);
    void setMutedPatterns(const QStringList &patterns);
    QStringList mutedPatterns() const { return m_mutedPatterns; }
    QString matchingMutePattern(const QString &sender) const;
    bool isMutedSender(const QString &sender) const;
  signals:
    void changed();
    void pollStatusChanged();
    void flagsChanged(const QString &address, const QString &uid);
    void storageError(const QString &message);

  private:
    explicit MailManager(QObject *parent = nullptr) : QObject(parent) {}
    HelpSQLiteIOEngine *m_mailEngine = nullptr;
    bool initializing=false,initialized=false;
    QString initializationError;
    QString pinnedAddress, pinnedUid;
    QStringList m_mutedPatterns;
    bool lastQueryOk = true;
};

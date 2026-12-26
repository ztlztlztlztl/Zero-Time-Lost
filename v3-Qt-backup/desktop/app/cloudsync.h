#pragma once
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <functional>
class TaskRepository;
class DDLDepartment;
class NoteDepartment;
class CloudSync : public QObject {
    Q_OBJECT
  public:
    CloudSync(TaskRepository *tasks, DDLDepartment *ddl, NoteDepartment *notes, QObject *parent = nullptr);
    void sync();
    void capture();
    void showConflicts();
    bool prepareReconnect();
    bool flush();
    bool recover();
    QJsonObject snapshot() const;
    void acknowledgeDesktopReminder(const QString &eventKey);
    void migrateV2ToCloud(const QString &masterPassword, std::function<void(bool, const QString &)> callback);
  signals:
    void status(const QString &message);
    void syncStarted();
    void synced();
    void sharedSettingsUploaded();
    void desktopReminder(const QJsonObject &event);

  private:
    friend class CloudTests;
    friend class OptimizeTests;
    bool save();
    bool replay();
    bool apply(const QJsonObject &record);
    bool resolveConflict(const QString &key, bool keepLocal);
    void next();
    void pull();
    void pullDesktopReminders();
    void syncVault();
    void pushVault();
    void finish(const QString &error = {});
    bool resolving = false;
    TaskRepository *tasks;
    DDLDepartment *ddl;
    NoteDepartment *notes;
    QJsonObject state;
    QTimer debounce, periodic;
    QString path;
    bool busy = false, applying = false, healthy = true;
    bool pullingDesktopReminders = false;
    bool stateCorrupt = false;
    bool stateReadFailed = false;
    mutable bool readable = true;
    mutable QJsonObject snapshotCache;
    mutable QMap<QString, QSet<QString>> snapshotKeys;
    mutable QSet<QString> publicNoteIds, captureKeys;
    bool fullCapture = true;
    qsizetype lastCaptureCount = 0;
    mutable quint64 taskRevision = 0, noteRevision = 0;
    mutable QSet<QString> invalidKinds{"calendar", "note", "order", "mailflag", "settings"};
    QJsonObject dirtyObjects;
    mutable QMap<QString, QPair<QString, QString>> dirtyMail;
    void markDirty(const QString &kind, const QString &id = "*");
};

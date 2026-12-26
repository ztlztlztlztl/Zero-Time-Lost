#pragma once
#include "noterepository.h"
#include "vaultrepository.h"
#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <functional>
class NoteDepartment : public QObject {
    Q_OBJECT
  public:
    QJsonArray cloudEntries() const;
    quint64 cloudRevision() const { return publicRepo.revision(); }
    QStringList cloudChangesSince(quint64 since) const { return publicRepo.changesSince(since); }
    QJsonObject cloudEntry(const QString &id) const {
        const auto e = publicRepo.find(id);
        if (e["kind"] == 2 || (e["kind"] == 1 && e["targetType"] == "website"))
            return e;
        if (e["kind"] == 1 && (e["targetType"] == "file" || e["targetType"] == "folder")) {
            auto copy = e;
            copy["desktopOnly"] = true;
            return copy;
        }
        return {};
    }
    bool cloudReady() const { return publicRepo.ready(); }
    bool applyCloudEntry(const QString &id, const QJsonObject &entry, bool deleted);
    bool applyCloudOrder(int kind, const QStringList &ids);
    explicit NoteDepartment(VaultRepository *repository, QObject *parent = nullptr);
    ~NoteDepartment() override;
    bool exists() const;
    bool unlocked() const { return !key.isEmpty() && !sessionPaused; }
    bool hasSecretSession() const { return !key.isEmpty() && singleItemSession; }
    bool unlockSecretSession(const QString &password);
    bool openSecret(const QString &id);
    void closeSecret();
    using CipherFetcher = std::function<bool(const QString &, QJsonObject *, QString *)>;
    void setCipherFetcher(CipherFetcher fetcher) { cipherFetcher = std::move(fetcher); }
    bool unlock(const QString &password);
    bool create(const QString &password);
    void lock(bool clearClipboard = true);
    QJsonArray entries() const { return unlocked() ? items : QJsonArray(); }
    QJsonArray catalog() const;
    bool creationReady() const;
    QJsonObject entry(const QString &id) const;
    bool needsMigration() const { return exists() && !creationReady() && !publicRepo.indexed(); }
    bool save(QJsonObject entry);
    bool remove(const QString &id);
    QStringList order(int kind) const { return publicRepo.order(kind); }
    bool reorder(int kind, const QStringList &ids);
    bool preserveDraft(const QJsonObject &entry);
    QJsonObject recoveryDraft(const QString &id);
    QString migrationNotice() const { return migrationMessage; }
    bool backup(const QString &path);
    bool restore(const QString &path, const QString &password);
    bool changePassword(const QString &password);
    bool flush() { return flushDrafts(); }
    QString error() const { return message; }
    void copySecret(const QString &text);
    QJsonObject cloudVaultState() const;
    bool applyRemoteVault(const QJsonObject &remoteVault);
    bool resolveVaultConflict(const QString &id, bool keepLocal, QString *archivePath = nullptr);
    void markCloudVaultMetaSynced(int rev, const QJsonObject &sentState = {});
    void markCloudVaultItemSynced(const QString &id, int rev, bool deleted, const QJsonObject &sentItem = {});
    void clearCloudVaultDirty();
    bool exportVaultForMigration(const QString &password, QJsonObject *vaultMeta, QJsonArray *vaultItems);
  signals:
    void aboutToLock();
    void changed();
    void cloudVaultChanged();
    void locked();

  private:
    bool migrateLegacy(const QJsonObject &envelope, const QString &password);
    bool fetchCloudCipher(const QString &id, QJsonObject *item);
    bool completeCloudCiphertexts();
    bool flushDrafts();
    QJsonObject readCloudVault() const;
    bool writeCloudVault(const QJsonObject &state) const;
    void syncCloudVaultWithMaster(const QByteArray &masterKey, const QByteArray &salt, bool markRekey = false);
    void removeCloudVaultItem(const QString &id);
    VaultRepository *repo;
    NoteRepository publicRepo;
    QByteArray key, privateKey, clipboardFingerprint;
    QJsonArray items;
    mutable QJsonArray cachedCatalog;
    mutable QHash<QString, QJsonObject> catalogIndex;
    mutable quint64 catalogVault = ~quint64(0), catalogPublic = ~quint64(0);
    QHash<QString, QJsonObject> unlockedIndex;
    QJsonObject sessionVault;
    QHash<QString, QJsonObject> pendingDrafts;
    bool locking = false, cryptoBusy = false;
    bool singleItemSession = false, sessionPaused = false;
    CipherFetcher cipherFetcher;
    quint64 cryptoGeneration = 0;
    QString message, migrationMessage;
};

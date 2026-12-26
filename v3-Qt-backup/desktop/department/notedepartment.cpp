#include "notedepartment.h"
#include "bookmarktarget.h"
#include "cryptojob.h"
#include "cryptotool.h"
#include "tagrules.h"
#include "vaultcodec.h"
#include <QApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QSet>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QTimer>
#include <QUuid>
#include <stdexcept>
namespace {
void upsert(QJsonArray &array, const QJsonObject &entry);
QJsonArray withoutId(const QJsonArray &array, const QString &id);
QJsonObject currentNote(QJsonObject entry) {
    entry.remove("category");
    if (entry["kind"].toInt() == 0) {
        QStringList parts;
        if (!entry["account"].toString().isEmpty())
            parts.append("账号：" + entry["account"].toString());
        if (!entry["secret"].toString().isEmpty())
            parts.append("秘密：" + entry["secret"].toString());
        if (!entry["body"].toString().isEmpty())
            parts.append(entry["body"].toString());
        entry["body"] = parts.join("\n");
        entry.remove("account");
        entry.remove("secret");
        entry.remove("tags");
    }
    return entry;
}
QJsonObject migrateNote(QJsonObject e, int index, bool *truncated = nullptr) {
    e = currentNote(e);
    if (e["createdAt"].toString().isEmpty())
        e["createdAt"] = QDateTime::fromMSecsSinceEpoch(946684800000LL + index, QTimeZone::UTC)
                             .toString(Qt::ISODateWithMs);
    if (e["kind"].toInt() != 0) {
        auto tags = e["tags"].toString().split(',', Qt::SkipEmptyParts);
        for (auto &tag : tags)
            tag = tag.trimmed();
        tags.removeAll("");
        tags.removeDuplicates();
        if (tags.size() > 3) {
            if (truncated)
                *truncated = true;
            tags = tags.mid(0, 3);
        }
        e["tags"] = tags.join(',');
        if (e["kind"].toInt() == 1 && !e.contains("targetType")) {
            e["targetType"] = "website";
            e["target"] = e["body"].toString().trimmed();
            e.remove("body");
        }
    }
    return e;
}

} // namespace
NoteDepartment::NoteDepartment(VaultRepository *repository, QObject *parent)
    : QObject(parent), repo(repository), publicRepo(repository->path() + ".notes.json") {
    connect(this, &NoteDepartment::changed, this, [this] {
        unlockedIndex.clear();
        for (auto v : items)
            unlockedIndex[v.toObject()["id"].toString()] = v.toObject();
    });
    if (!publicRepo.ready())
        message = publicRepo.error();
    else {
        QJsonArray migrated;
        bool truncated = false;
        int index = 0;
        for (auto value : publicRepo.entries()) {
            auto e = migrateNote(value.toObject(), index++, &truncated);
            if (e["kind"].toInt() != 0 && e["deleted"].toBool())
                continue;
            if (e["kind"].toInt() == 0)
                e = QJsonObject{{"id", e["id"]},
                                {"kind", 0},
                                {"title", e["title"]},
                                {"createdAt", e["createdAt"]},
                                {"deleted", e["deleted"]}};
            migrated.append(e);
        }
        if (migrated != publicRepo.entries() && !publicRepo.save(migrated, publicRepo.indexed()))
            message = publicRepo.error();
        if (truncated)
            migrationMessage = "旧纸条和书签的标签已保留前 3 个；秘密不再保留标签。";
    }
}

NoteDepartment::~NoteDepartment() { lock(); }
bool NoteDepartment::exists() const { return repo->exists() || !readCloudVault().value("meta").toObject().isEmpty(); }
bool NoteDepartment::creationReady() const { return (repo->exists() && VaultCodec::ready(repo->read())) || !readCloudVault().value("meta").toObject().isEmpty(); }
QJsonArray NoteDepartment::catalog() const {
    const auto vault = repo->exists() ? repo->read() : QJsonObject();
    if (catalogVault == repo->revision() && catalogPublic == publicRepo.revision())
        return cachedCatalog;
    QJsonArray result;
    const auto cloudItems = readCloudVault().value("items").toObject();
    QSet<QString> secretIds;
    for (auto v : publicRepo.entries())
        if (vault["version"] != 2 || v.toObject()["kind"].toInt() != 0)
            result.append(v);
    if (vault["version"] == 2)
        for (auto value : vault["entries"].toArray()) {
            const auto e = value.toObject();
            if (cloudItems.contains(e["id"].toString()))
                continue;
            secretIds.insert(e["id"].toString());
            result.append(QJsonObject{
                {"id", e["id"]}, {"kind", 0}, {"title", e["title"]}, {"createdAt", e["createdAt"]}});
        }
    for (auto it = cloudItems.begin(); it != cloudItems.end(); ++it) {
        const auto item = it.value().toObject();
        if (item["deleted"].toBool() || secretIds.contains(it.key()))
            continue;
        result.append(QJsonObject{{"id", item["id"]}, {"kind", 0}, {"title", item["title"]},
                                  {"createdAt", QDateTime::fromSecsSinceEpoch(item["createdAt"].toInteger(), QTimeZone::UTC).toString(Qt::ISODateWithMs)}});
    }
    cachedCatalog = result;
    catalogIndex.clear();
    for (auto v : result)
        catalogIndex[v.toObject()["id"].toString()] = v.toObject();
    catalogVault = repo->revision();
    catalogPublic = publicRepo.revision();
    return result;
}
bool NoteDepartment::create(const QString &password) {
    if (cryptoBusy) {
        message = "加密操作正在执行";
        return false;
    }
    QScopedValueRollback<bool> work(cryptoBusy, true);
    const auto generation = cryptoGeneration;
    if (exists()) {
        message = "密库已存在，请验证主密码完成升级";
        return false;
    }
    if (password.size() < 10) {
        message = "主密码至少 10 个字符";
        return false;
    }
    if (!publicRepo.ready()) {
        message = publicRepo.error();
        return false;
    }
    QByteArray master, priv;
    try {
        bool cancelled = false;
        const auto vault =
            CryptoJob::run([&] { return VaultCodec::create(password, {}, &master, &priv); }, &cancelled);
        if (cancelled || generation != cryptoGeneration || exists()) {
            CryptoTool::wipe(master);
            CryptoTool::wipe(priv);
            message = "操作已取消或密库已改变，未提交结果";
            return false;
        }
        if (!repo->write(vault)) {
            message = repo->error();
            CryptoTool::wipe(master);
            CryptoTool::wipe(priv);
            return false;
        }
        key = master;
        privateKey = priv;
        sessionVault = vault;
        items = {};
        syncCloudVaultWithMaster(key, QByteArray::fromBase64(vault["salt"].toString().toLatin1()));
        message.clear();
        emit changed();
        return true;
    } catch (...) {
        CryptoTool::wipe(master);
        CryptoTool::wipe(priv);
        message = "无法初始化秘密加密";
        return false;
    }
}
bool NoteDepartment::migrateLegacy(const QJsonObject &env, const QString &password) {
    QByteArray candidate, master, priv, plain;
    try {
        if (env["version"] != 1 || env["kdf"] != "PBKDF2-SHA256-600000") {
            message = "密库格式不兼容";
            return false;
        }
        const auto salt = QByteArray::fromBase64(env["salt"].toString().toLatin1());
        if (salt.size() != 16) {
            message = "密库格式损坏";
            return false;
        }
        candidate = CryptoTool::derive(password, salt);
        bool ok = false;
        plain = CryptoTool::decrypt(env, candidate, &ok);
        CryptoTool::wipe(candidate);
        auto doc = QJsonDocument::fromJson(plain);
        CryptoTool::wipe(plain);
        if (!ok || !doc.isArray()) {
            message = "密码错误或密库损坏";
            return false;
        }
        if (!publicRepo.ready()) {
            message = publicRepo.error();
            return false;
        }
        QJsonArray ordinary, secrets;
        for (auto v : publicRepo.entries())
            if (v.toObject()["kind"].toInt() != 0)
                ordinary.append(v);
        bool split = false, truncated = false;
        int index = 0;
        QSet<QString> ids;
        for (auto v : doc.array()) {
            auto e = migrateNote(v.toObject(), index++, &truncated);
            if (e["deleted"].toBool())
                continue;
            const auto id = e["id"].toString();
            if (id.isEmpty() || ids.contains(id) || e["title"].toString().trimmed().isEmpty()) {
                message = "旧密库条目损坏，未升级";
                return false;
            }
            ids.insert(id);
            if (e["kind"].toInt() == 0)
                secrets.append(e);
            else {
                split = true;
                bool found = false;
                for (auto old : ordinary)
                    if (old.toObject()["id"] == e["id"])
                        found = true;
                if (!found)
                    ordinary.append(e);
            }
        }
        const auto upgraded = VaultCodec::create(password, secrets, &master, &priv);
        // Verify the new representation before replacing the source.
        QJsonArray check;
        QByteArray checkMaster, checkPrivate;
        QString failure;
        if (!VaultCodec::open(upgraded, password, &check, &checkMaster, &checkPrivate, &failure) ||
            check != secrets) {
            CryptoTool::wipe(checkMaster);
            CryptoTool::wipe(checkPrivate);
            throw std::runtime_error("migration verification");
        }
        CryptoTool::wipe(checkMaster);
        CryptoTool::wipe(checkPrivate);
        if (split && !QFile::exists(repo->path() + ".before-split") &&
            !repo->backup(repo->path() + ".before-split")) {
            message = repo->error();
            CryptoTool::wipe(master);
            CryptoTool::wipe(priv);
            return false;
        }
        if (!publicRepo.save(ordinary, true)) {
            message = publicRepo.error();
            CryptoTool::wipe(master);
            CryptoTool::wipe(priv);
            return false;
        }
        if (!repo->write(upgraded)) {
            message = repo->error();
            CryptoTool::wipe(master);
            CryptoTool::wipe(priv);
            return false;
        }
        key = master;
        privateKey = priv;
        items = secrets;
        message.clear();
        if (truncated)
            migrationMessage = "旧纸条和书签的标签已保留前 3 个；秘密不保留标签。";
        return true;
    } catch (...) {
        CryptoTool::wipe(candidate);
        CryptoTool::wipe(plain);
        CryptoTool::wipe(master);
        CryptoTool::wipe(priv);
        message = "旧密库升级失败，原加密文件未替换";
        return false;
    }
}
bool NoteDepartment::fetchCloudCipher(const QString &id, QJsonObject *item) {
    auto state = readCloudVault();
    const auto expected = state["items"].toObject().value(id).toObject();
    if (expected.isEmpty() || expected["deleted"].toBool()) {
        message = "秘密已被删除，请刷新列表";
        return false;
    }
    if (!cipherFetcher || expected["dirty"].toBool()) {
        *item = expected;
        if (!item->value("cipher").isObject()) {
            message = "此秘密尚未缓存，请连接云端后查看";
            return false;
        }
        return true;
    }
    const auto generation = cryptoGeneration;
    QJsonObject received;
    if (!cipherFetcher(id, &received, &message))
        return false;
    state = readCloudVault();
    const auto current = state["items"].toObject().value(id).toObject();
    if (generation != cryptoGeneration || current != expected || received["id"] != id ||
        received["rev"] != expected["rev"] || received["title"] != expected["title"] ||
        !received["cipher"].isObject()) {
        message = "秘密版本已改变或操作已取消，请刷新后重试";
        return false;
    }
    received["dirty"] = false;
    received["deleted"] = false;
    auto cloudItems = state["items"].toObject();
    cloudItems[id] = received;
    state["items"] = cloudItems;
    if (!writeCloudVault(state)) {
        message = "秘密密文缓存写入失败";
        return false;
    }
    *item = received;
    return true;
}

bool NoteDepartment::completeCloudCiphertexts() {
    const auto cloudItems = readCloudVault()["items"].toObject();
    for (auto it = cloudItems.begin(); it != cloudItems.end(); ++it) {
        const auto item = it.value().toObject();
        if (!item["deleted"].toBool() && !item["cipher"].isObject()) {
            QJsonObject fetched;
            if (!fetchCloudCipher(it.key(), &fetched))
                return false;
        }
    }
    return true;
}

bool NoteDepartment::unlockSecretSession(const QString &password) {
    if (hasSecretSession()) {
        sessionPaused = false;
        return true;
    }
    if (cryptoBusy) {
        message = "加密操作正在执行";
        return false;
    }
    const auto vault = repo->exists() ? repo->read() : QJsonObject();
    if (vault["version"] == 1) {
        // Legacy conversion validates the original document before replacing it.
        if (!unlock(password))
            return false;
        items = {};
        singleItemSession = true;
        sessionPaused = false;
        emit changed();
        return true;
    }
    QScopedValueRollback<bool> work(cryptoBusy, true);
    const auto generation = cryptoGeneration;
    const auto cloud = readCloudVault();
    const auto meta = cloud["meta"].toObject();
    QByteArray master, priv;
    QString failure;
    QJsonObject replacement = vault;
    bool cancelled = false, ok = false;
    try {
        ok = CryptoJob::run([&] {
            if (!meta.isEmpty()) {
                const auto salt = QByteArray::fromBase64(meta["salt"].toString().toLatin1());
                if (salt.size() != 16 || meta["kdf"] != "PBKDF2-SHA256-600000")
                    return false;
                master = CryptoTool::derive(password, salt);
                bool verified = false;
                auto plain = CryptoTool::decrypt(meta["verifier"].toObject(), master, &verified);
                const auto info = QJsonDocument::fromJson(plain).object();
                CryptoTool::wipe(plain);
                if (!verified || info["magic"] != "ZTL-VAULT-V3" || info["salt"] != meta["salt"])
                    return false;
                if (!VaultCodec::ready(vault) || vault["salt"] != meta["salt"]) {
                    if (!pendingDrafts.isEmpty() || !vault["drafts"].toArray().isEmpty()) {
                        failure = "本地有恢复草稿，请先备份并处理云端主密码冲突";
                        return false;
                    }
                    const auto cloudItems = cloud["items"].toObject();
                    for (auto value : vault["entries"].toArray()) {
                        const auto local = value.toObject();
                        const auto remote = cloudItems.value(local["id"].toString()).toObject();
                        if (remote.isEmpty() || remote["dirty"].toBool() || remote["rev"].toInt() <= 0) {
                            failure = "云端主密码已改变，本地尚有未同步秘密，请先保留备份并处理同步冲突";
                            return false;
                        }
                    }
                    replacement = VaultCodec::createWithSalt(password, salt, {}, &master, &priv);
                    return true;
                }
            }
            return VaultCodec::unlockIdentity(vault, password, &master, &priv, &failure);
        }, &cancelled);
    } catch (...) {
        ok = false;
    }
    if (cancelled || generation != cryptoGeneration || readCloudVault()["meta"] != meta ||
        (repo->exists() ? repo->read() : QJsonObject()) != vault)
        ok = false;
    if (ok && replacement != vault) {
        if (repo->exists() && !repo->backup(repo->path() + ".before-cloud-rekey"))
            ok = false;
        if (ok)
            ok = repo->write(replacement);
    }
    if (ok) {
        key = master;
        privateKey = priv;
        sessionVault = replacement;
        items = {};
        singleItemSession = true;
        sessionPaused = false;
        message.clear();
        emit changed();
    } else {
        lock();
        message = failure.isEmpty() ? "密码错误、密库已改变或密文损坏，请重新验证" : failure;
    }
    CryptoTool::wipe(master);
    CryptoTool::wipe(priv);
    return ok;
}

bool NoteDepartment::openSecret(const QString &id) {
    if (!hasSecretSession()) {
        message = "请先验证主密码";
        return false;
    }
    items = {};
    unlockedIndex.clear();
    sessionPaused = false;
    const auto generation = cryptoGeneration;
    auto vault = repo->read();
    const auto cloud = readCloudVault()["items"].toObject().value(id).toObject();
    QJsonObject decoded;
    try {
        if (cloud["deleted"].toBool())
            throw std::runtime_error("deleted");
        if (!cloud.isEmpty() && !cloud["deleted"].toBool()) {
            QJsonObject fetched;
            if (!fetchCloudCipher(id, &fetched))
                throw std::runtime_error("fetch");
            if (generation != cryptoGeneration || !hasSecretSession() || repo->read() != vault)
                throw std::runtime_error("cancelled");
            bool ok = false;
            auto plain = CryptoTool::decrypt(fetched["cipher"].toObject(), key, &ok);
            const auto doc = QJsonDocument::fromJson(plain);
            CryptoTool::wipe(plain);
            decoded = doc.object();
            if (!ok || !doc.isObject() || decoded["id"] != id || decoded["kind"] != 0 ||
                decoded["title"] != fetched["title"])
                throw std::runtime_error("cipher");
            auto sealed = vault["entries"].toArray();
            bool replaced = false;
            const auto record = VaultCodec::seal(vault, decoded);
            for (int i = 0; i < sealed.size(); ++i)
                if (sealed[i].toObject()["id"] == id) { sealed[i] = record; replaced = true; break; }
            if (!replaced)
                sealed.append(record);
            vault["entries"] = sealed;
            if (!repo->write(vault))
                throw std::runtime_error("cache");
            sessionVault = vault;
        } else {
            for (auto value : vault["entries"].toArray())
                if (value.toObject()["id"] == id) {
                    decoded = VaultCodec::unseal(vault, value.toObject(), privateKey);
                    break;
                }
        }
        if (generation != cryptoGeneration || !hasSecretSession() || decoded.isEmpty())
            throw std::runtime_error("cancelled");
        items = {decoded};
        message.clear();
        emit changed();
        return true;
    } catch (...) {
        const auto failure = message;
        lock();
        message = failure.isEmpty() ? "秘密解密失败或条目已改变，请刷新后重试" : failure;
        return false;
    }
}

void NoteDepartment::closeSecret() {
    items = {};
    unlockedIndex.clear();
    sessionPaused = true;
    emit changed();
}

bool NoteDepartment::unlock(const QString &password) {
    if (!readCloudVault()["conflicts"].toObject().isEmpty()) {
        message = "请先在设置中处理秘密同步冲突，再执行全库维护";
        return false;
    }
    if (unlocked() && !singleItemSession)
        return true;
    if (cryptoBusy) {
        message = "加密操作正在执行";
        return false;
    }
    if (hasSecretSession())
        lock();
    QScopedValueRollback<bool> work(cryptoBusy, true);
    if (!completeCloudCiphertexts())
        return false;
    const auto generation = cryptoGeneration;
    const auto vault = repo->exists() ? repo->read() : QJsonObject();
    if (vault["version"] == 1) {
        const bool migrated = migrateLegacy(vault, password);
        if (migrated) {
            sessionVault = repo->read();
            syncCloudVaultWithMaster(key, QByteArray::fromBase64(sessionVault["salt"].toString().toLatin1()));
            emit changed();
        }
        return migrated;
    }
    const auto cloud = readCloudVault();
    const auto meta = cloud["meta"].toObject();
    const auto cloudItems = cloud["items"].toObject();
    QJsonObject replacement = vault;
    QJsonArray decoded;
    QByteArray master, priv;
    QString failure;
    bool cancelled = false, ok = false;
    try {
        ok = CryptoJob::run([&] {
            QByteArray salt;
            if (!meta.isEmpty()) {
                salt = QByteArray::fromBase64(meta["salt"].toString().toLatin1());
                if (salt.size() != 16 || meta["kdf"] != "PBKDF2-SHA256-600000")
                    return false;
                master = CryptoTool::derive(password, salt);
                bool verified = false;
                auto plain = CryptoTool::decrypt(meta["verifier"].toObject(), master, &verified);
                const auto info = QJsonDocument::fromJson(plain).object();
                CryptoTool::wipe(plain);
                if (!verified || info["magic"] != "ZTL-VAULT-V3" || info["salt"] != meta["salt"])
                    return false;
            }
            const bool replaceIdentity = vault.isEmpty() || (!meta.isEmpty() && vault["salt"] != meta["salt"]);
            if (replaceIdentity && !vault.isEmpty()) {
                if (!pendingDrafts.isEmpty() || !vault["drafts"].toArray().isEmpty())
                    return false;
                for (auto value : vault["entries"].toArray()) {
                    const auto remote = cloudItems.value(value.toObject()["id"].toString()).toObject();
                    if (remote.isEmpty() || remote["dirty"].toBool() || remote["rev"].toInt() <= 0) {
                        failure = "云端主密码已改变，本地尚有未同步秘密，请保留备份后处理冲突";
                        return false;
                    }
                }
            }
            if (!replaceIdentity && !VaultCodec::open(vault, password, &decoded, &master, &priv, &failure))
                return false;
            if (replaceIdentity && meta.isEmpty())
                return false;
            for (auto it = cloudItems.begin(); it != cloudItems.end(); ++it) {
                const auto item = it.value().toObject();
                if (item["deleted"].toBool()) {
                    decoded = withoutId(decoded, it.key());
                    continue;
                }
                bool valid = false;
                auto plain = CryptoTool::decrypt(item["cipher"].toObject(), master, &valid);
                const auto doc = QJsonDocument::fromJson(plain);
                CryptoTool::wipe(plain);
                const auto entry = doc.object();
                if (!valid || !doc.isObject() || entry["id"] != it.key() || entry["kind"] != 0 ||
                    entry["title"] != item["title"])
                    return false;
                upsert(decoded, entry);
            }
            if (replaceIdentity)
                replacement = VaultCodec::createWithSalt(password, salt, decoded, &master, &priv);
            else {
                auto sealed = vault["entries"].toArray();
                for (auto it = cloudItems.begin(); it != cloudItems.end(); ++it) {
                    sealed = withoutId(sealed, it.key());
                    if (it.value().toObject()["deleted"].toBool())
                        continue;
                    for (auto value : decoded)
                        if (value.toObject()["id"] == it.key()) {
                            sealed.append(VaultCodec::seal(vault, value.toObject()));
                            break;
                        }
                }
                replacement["entries"] = sealed;
            }
            return true;
        }, &cancelled);
    } catch (...) {
        ok = false;
    }
    if (cancelled || generation != cryptoGeneration || readCloudVault() != cloud ||
        (repo->exists() ? repo->read() : QJsonObject()) != vault)
        ok = false;
    if (ok && replacement != vault) {
        if (!vault.isEmpty() && replacement["vaultId"] != vault["vaultId"] &&
            !repo->backup(repo->path() + ".before-cloud-rekey"))
            ok = false;
        if (ok)
            ok = repo->write(replacement);
    }
    if (ok) {
        key = master;
        privateKey = priv;
        items = decoded;
        singleItemSession = false;
        sessionPaused = false;
        sessionVault = replacement;
        syncCloudVaultWithMaster(key, QByteArray::fromBase64(replacement["salt"].toString().toLatin1()));
        message.clear();
        emit changed();
    } else {
        lock();
        message = failure.isEmpty() ? "密码错误、密库已改变或密文损坏，请重新验证" : failure;
    }
    CryptoTool::wipe(master);
    CryptoTool::wipe(priv);
    return ok;
}
void NoteDepartment::lock(bool clearClipboard) {
    ++cryptoGeneration;
    if (locking)
        return;
    QScopedValueRollback<bool> guard(locking, true);
    if (unlocked())
        emit aboutToLock();
    if (!pendingDrafts.isEmpty())
        flushDrafts();
    items = {};
    sessionPaused = false;
    singleItemSession = false;
    CryptoTool::wipe(key);
    CryptoTool::wipe(privateKey);
    auto clipboard = QApplication::clipboard();
    if (clearClipboard && !clipboardFingerprint.isEmpty() &&
        QCryptographicHash::hash(clipboard->text().toUtf8(), QCryptographicHash::Sha256) ==
            clipboardFingerprint)
        clipboard->clear();
    if (clearClipboard)
        clipboardFingerprint.clear();
    emit locked();
    emit changed();
}
namespace {
void upsert(QJsonArray &array, const QJsonObject &entry) {
    for (int i = 0; i < array.size(); ++i)
        if (array[i].toObject()["id"] == entry["id"]) {
            array[i] = entry;
            return;
        }
    array.append(entry);
}
QJsonArray withoutId(const QJsonArray &array, const QString &id) {
    QJsonArray result;
    for (auto value : array)
        if (value.toObject()["id"] != id)
            result.append(value);
    return result;
}
bool sameVault(const QJsonObject &a, const QJsonObject &b) {
    return a["vaultId"] == b["vaultId"] && a["publicKey"] == b["publicKey"] &&
           !a["vaultId"].toString().isEmpty();
}
} // namespace
bool NoteDepartment::flushDrafts() {
    if (pendingDrafts.isEmpty())
        return true;
    auto vault = repo->read();
    if (!VaultCodec::ready(vault)) {
        message = "无法写入密库，恢复草稿仅保留在本次运行的加密内存中，退出后会丢失";
        return false;
    }
    auto drafts = vault["drafts"].toArray();
    for (const auto &pending : pendingDrafts) {
        if (!sameVault(vault, pending)) {
            message = "密库身份发生变化，恢复草稿仅保留在旧密库的加密内存副本中；退出后会丢失，请恢复原密库文"
                      "件后再保存";
            return false;
        }
        upsert(drafts, pending["sealed"].toObject());
    }
    vault["drafts"] = drafts;
    if (!repo->write(vault)) {
        message = "恢复草稿未能写入磁盘，仅保留在本次运行的加密内存中，退出后会丢失";
        return false;
    }
    sessionVault = vault;
    pendingDrafts.clear();
    message.clear();
    return true;
}
bool NoteDepartment::preserveDraft(const QJsonObject &entry) {
    if (!unlocked() || entry["kind"] != 0 || entry["id"].toString().isEmpty()) {
        message = "无法封存秘密草稿";
        return false;
    }
    auto vault = repo->read();
    if (!VaultCodec::ready(vault) || !sameVault(vault, sessionVault))
        vault = sessionVault;
    try {
        if (!VaultCodec::ready(vault) || CryptoTool::rsaPublicKey(privateKey) !=
                                             QByteArray::fromBase64(vault["publicKey"].toString().toLatin1()))
            throw std::runtime_error("vault changed");
        const QJsonObject draft{
            {"id", entry["id"]},
            {"kind", 0},
            {"title", "恢复草稿"},
            {"createdAt", entry["createdAt"]},
            {"purpose", "recovery-draft"},
            {"body", QString::fromUtf8(QJsonDocument(entry).toJson(QJsonDocument::Compact))}};
        pendingDrafts[entry["id"].toString()] = {{"vaultId", vault["vaultId"]},
                                                 {"publicKey", vault["publicKey"]},
                                                 {"sealed", VaultCodec::seal(vault, draft)}};
    } catch (...) {
        message = "秘密草稿加密失败，本轮输入未能封存；上次保存的内容保持不变";
        return false;
    }
    return flushDrafts();
}
QJsonObject NoteDepartment::recoveryDraft(const QString &id) {
    message.clear();
    if (!unlocked())
        return {};
    auto vault = repo->read();
    if (!VaultCodec::ready(vault))
        vault = sessionVault;
    QJsonObject sealed;
    if (pendingDrafts.contains(id)) {
        const auto pending = pendingDrafts.value(id);
        if (!sameVault(vault, pending)) {
            message = "恢复草稿属于其他密库";
            return {};
        }
        sealed = pending["sealed"].toObject();
    } else
        for (auto value : vault["drafts"].toArray())
            if (value.toObject()["id"] == id) {
                sealed = value.toObject();
                break;
            }
    if (sealed.isEmpty())
        return {};
    try {
        const auto draft = VaultCodec::unseal(vault, sealed, privateKey);
        auto plain = draft["body"].toString().toUtf8();
        QJsonParseError error;
        const auto doc = QJsonDocument::fromJson(plain, &error);
        CryptoTool::wipe(plain);
        const auto entry = doc.object();
        if (draft["purpose"] != "recovery-draft" || error.error != QJsonParseError::NoError ||
            !doc.isObject() || entry["id"] != id || entry["kind"] != 0)
            throw std::runtime_error("draft");
        return entry;
    } catch (...) {
        message = "恢复草稿损坏，已保留原文件；正式秘密内容保持不变";
        return {};
    }
}
QJsonObject NoteDepartment::entry(const QString &id) const {
    if (unlocked() && unlockedIndex.contains(id))
        return unlockedIndex.value(id);
    const auto ordinary = publicRepo.find(id);
    if (!ordinary.isEmpty() && ordinary["kind"].toInt() != 0)
        return ordinary;
    catalog();
    return catalogIndex.value(id);
}
bool NoteDepartment::save(QJsonObject e) {
    message.clear();
    e = currentNote(e);
    const int kind = e["kind"].toInt(-1);
    if (kind < 0 || kind > 2) {
        message = "无效条目类型";
        return false;
    }
    if (e["title"].toString().trimmed().isEmpty()) {
        message = "请输入标题";
        return false;
    }
    e["title"] = e["title"].toString().trimmed();
    if (kind != 0) {
        message = TagRules::selectionError(e["tags"].toString());
        if (!message.isEmpty())
            return false;
        auto tags = e["tags"].toString().split(',', Qt::SkipEmptyParts);
        for (auto &tag : tags)
            tag = tag.trimmed();
        tags.removeAll("");
        tags.removeDuplicates();
        if (tags.size() > 3) {
            message = "最多选择三个标签";
            return false;
        }
        e["tags"] = tags.join(',');
        if (kind == 1) {
            if (!e.contains("targetType")) {
                e["targetType"] = "website";
                e["target"] = e["body"].toString().trimmed();
            }
            message = BookmarkTarget::validate(e);
            if (!message.isEmpty())
                return false;
            if (e["targetType"].toString() == "website")
                e.remove("desktopOnly");
            else
                e["desktopOnly"] = true;
            e.remove("body");
        }
    }
    if (e["id"].toString().isEmpty())
        e["id"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto previous = entry(e["id"].toString());
    if (!previous.isEmpty() && previous["kind"] != e["kind"]) {
        message = "请新建其他类别的条目";
        return false;
    }
    if (previous.isEmpty()) {
        auto time = QDateTime::currentMSecsSinceEpoch();
        for (auto v : catalog())
            time = qMax(time, QDateTime::fromString(v.toObject()["createdAt"].toString(), Qt::ISODateWithMs)
                                      .toMSecsSinceEpoch() +
                                  1);
        e["createdAt"] = QDateTime::fromMSecsSinceEpoch(time, QTimeZone::UTC).toString(Qt::ISODateWithMs);
    } else
        e["createdAt"] = previous["createdAt"];
    e.remove("deleted");
    if (kind == 0) {
        if (!creationReady()) {
            message = "请先在设置 → Note 中初始化或升级秘密加密";
            return false;
        }
        if (!previous.isEmpty() && !unlocked()) {
            message = "修改已有秘密前，请验证主密码";
            return false;
        }
        try {
            auto vault = repo->read();
            if (unlocked() && CryptoTool::rsaPublicKey(privateKey) !=
                                  QByteArray::fromBase64(vault["publicKey"].toString().toLatin1())) {
                message = "密库公钥发生变化，请关闭并重新验证";
                return false;
            }
            auto sealed = vault["entries"].toArray();
            upsert(sealed, VaultCodec::seal(vault, e));
            vault["entries"] = sealed;
            vault["drafts"] = withoutId(vault["drafts"].toArray(), e["id"].toString());
            if (!repo->write(vault)) {
                message = repo->error();
                return false;
            }
            pendingDrafts.remove(e["id"].toString());
            sessionVault = vault;
            if (unlocked()) {
                if (singleItemSession)
                    items = {e};
                else
                    upsert(items, e);
                syncCloudVaultWithMaster(key, QByteArray::fromBase64(vault["salt"].toString().toLatin1()));
            }
        } catch (...) {
            message = "秘密加密保存失败，原文件保持不变";
            return false;
        }
    } else {
        e.remove("secret");
        e.remove("account");
        auto next = publicRepo.entries();
        upsert(next, e);
        if (!publicRepo.save(next, publicRepo.indexed())) {
            message = publicRepo.error();
            return false;
        }
    }
    emit changed();
    return true;
}
bool NoteDepartment::remove(const QString &id) {
    const auto e = entry(id);
    if (e.isEmpty()) {
        message = "条目不存在";
        return false;
    }
    if (e["kind"].toInt() == 0) {
        if (!unlocked()) {
            message = "请先验证主密码";
            return false;
        }
        auto vault = repo->read();
        if (!VaultCodec::ready(vault)) {
            message = "密库格式损坏，无法删除";
            return false;
        }
        QJsonArray next;
        for (auto v : vault["entries"].toArray())
            if (v.toObject()["id"] != id)
                next.append(v);
        vault["entries"] = next;
        vault["drafts"] = withoutId(vault["drafts"].toArray(), id);
        if (!repo->write(vault)) {
            message = repo->error();
            return false;
        }
        pendingDrafts.remove(id);
        sessionVault = vault;
        items = withoutId(items, id);
        removeCloudVaultItem(id);
    } else {
        QJsonArray next;
        for (auto v : publicRepo.entries())
            if (v.toObject()["id"] != id)
                next.append(v);
        if (!publicRepo.save(next, publicRepo.indexed())) {
            message = publicRepo.error();
            return false;
        }
    }
    message.clear();
    emit changed();
    return true;
}
bool NoteDepartment::backup(const QString &path) {
    if (singleItemSession || (!unlocked() && !readCloudVault()["items"].toObject().isEmpty())) {
        message = "请先完整验证主密码并下载全部秘密，再备份密库";
        return false;
    }
    if (!flushDrafts())
        return false;
    if (!repo->backup(path)) {
        message = repo->error();
        return false;
    }
    return true;
}
bool NoteDepartment::restore(const QString &path, const QString &password) {
    if (cryptoBusy) {
        message = "加密操作正在执行";
        return false;
    }
    QScopedValueRollback<bool> work(cryptoBusy, true);
    const auto generation = cryptoGeneration;
    const auto baseline = repo->exists() ? repo->read() : QJsonObject();
    const auto cloudBaseline = readCloudVault();
    VaultRepository source(path);
    const auto document = source.read();
    const auto env = document["vault"].isObject() ? document["vault"].toObject() : document;
    QByteArray master, priv;
    const auto wipeKeys = qScopeGuard([&] {
        CryptoTool::wipe(master);
        CryptoTool::wipe(priv);
    });
    QJsonArray records;
    QString failure;
    QJsonObject replacement = env;
    if (env["version"] == 2) {
        bool cancelled = false;
        bool opened = false;
        try {
            opened = CryptoJob::run(
                [&] { return VaultCodec::open(env, password, &records, &master, &priv, &message); },
                &cancelled);
        } catch (...) {
            message = "备份解密计算失败";
        }
        if (!opened || cancelled || generation != cryptoGeneration ||
            (repo->exists() ? repo->read() : QJsonObject()) != baseline) {
            CryptoTool::wipe(master);
            CryptoTool::wipe(priv);
            message = cancelled ? "恢复已取消" : message.isEmpty() ? "密库已改变，未恢复" : message;
            return false;
        }
    } else if (env["version"] == 1) {
        // Use an isolated repository so failed validation/migration cannot replace the live vault.
        QTemporaryDir scratch;
        if (!scratch.isValid()) {
            message = "无法建立备份验证目录";
            return false;
        }
        VaultRepository candidate(scratch.filePath("vault"));
        if (!candidate.write(env)) {
            message = candidate.error();
            return false;
        }
        NoteDepartment validator(&candidate);
        if (!validator.unlock(password)) {
            message = validator.error();
            return false;
        }
        replacement = candidate.read();
        if (!VaultCodec::open(replacement, password, &records, &master, &priv, &message))
            return false;
        auto ordinary = publicRepo.entries();
        for (auto v : validator.catalog())
            if (v.toObject()["kind"].toInt() != 0)
                upsert(ordinary, v.toObject());
        if (!publicRepo.save(ordinary, publicRepo.indexed())) {
            CryptoTool::wipe(master);
            CryptoTool::wipe(priv);
            message = publicRepo.error();
            return false;
        }
    } else {
        message = "备份格式不兼容";
        return false;
    }
    if (readCloudVault() != cloudBaseline || !cloudBaseline["conflicts"].toObject().isEmpty()) {
        message = "云端密库已改变或存在冲突，请处理后重新恢复";
        return false;
    }
    const bool rekey = !cloudBaseline["meta"].toObject().isEmpty() &&
        cloudBaseline["meta"].toObject()["salt"] != replacement["salt"];
    if (rekey) {
        QSet<QString> restoredIds;
        for (auto value : records)
            restoredIds.insert(value.toObject()["id"].toString());
        const auto cloudItems = cloudBaseline["items"].toObject();
        for (auto it = cloudItems.begin(); it != cloudItems.end(); ++it) {
            if (!it.value().toObject()["deleted"].toBool() && !restoredIds.contains(it.key())) {
                message = "备份主密码与当前密库不同，且缺少云端条目，请在独立密库中恢复以保留双方数据";
                return false;
            }
        }
    }
    lock();
    if (!flushDrafts())
        return false;
    if (repo->exists() && !repo->backup(repo->path() + ".before-restore")) {
        message = repo->error();
        return false;
    }
    if (!repo->write(replacement)) {
        message = repo->error();
        return false;
    }
    pendingDrafts.clear();
    key = master;
    privateKey = priv;
    items = records;
    sessionVault = replacement;
    singleItemSession = false;
    sessionPaused = false;
    syncCloudVaultWithMaster(key, QByteArray::fromBase64(replacement["salt"].toString().toLatin1()), rekey);
    message.clear();
    emit changed();
    return true;
}
bool NoteDepartment::changePassword(const QString &password) {
    if (cryptoBusy) {
        message = "加密操作正在执行";
        return false;
    }
    QScopedValueRollback<bool> work(cryptoBusy, true);
    const auto generation = cryptoGeneration;
    if (!unlocked() || singleItemSession || password.size() < 10) {
        message = "先验证主密码，新密码至少 10 个字符";
        return false;
    }
    if (!flushDrafts())
        return false;
    QByteArray master;
    try {
        const auto baseline = repo->read();
        const auto secret = privateKey;
        bool cancelled = false;
        auto vault = CryptoJob::run([&] { return VaultCodec::rekey(baseline, password, secret, &master); },
                                    &cancelled);
        if (cancelled || generation != cryptoGeneration || repo->read() != baseline) {
            CryptoTool::wipe(master);
            message = "操作已取消或密库已改变，密码未修改";
            return false;
        }
        if (!repo->write(vault)) {
            CryptoTool::wipe(master);
            message = repo->error();
            return false;
        }
        CryptoTool::wipe(key);
        key = master;
        sessionVault = vault;
        syncCloudVaultWithMaster(key, QByteArray::fromBase64(vault["salt"].toString().toLatin1()), true);
        message.clear();
        return true;
    } catch (...) {
        CryptoTool::wipe(master);
        message = "密码修改失败";
        return false;
    }
}
void NoteDepartment::copySecret(const QString &text) {
    if (!unlocked())
        return;
    QApplication::clipboard()->setText(text);
    clipboardFingerprint = QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256);
    const auto expected = clipboardFingerprint;
    QTimer::singleShot(30000, this, [this, expected] {
        auto cb = QApplication::clipboard();
        if (clipboardFingerprint == expected &&
            QCryptographicHash::hash(cb->text().toUtf8(), QCryptographicHash::Sha256) == expected)
            cb->clear();
        if (clipboardFingerprint == expected)
            clipboardFingerprint.clear();
    });
}

bool NoteDepartment::reorder(int kind, const QStringList &ids) {
    QSet<QString> allowed, seen;
    for (auto v : catalog()) {
        auto e = v.toObject();
        if (e["kind"].toInt() == kind)
            allowed.insert(e["id"].toString());
    }
    for (const auto &id : ids) {
        if (!allowed.contains(id) || seen.contains(id)) {
            message = "排序包含无效或重复条目";
            return false;
        }
        seen.insert(id);
    }
    if (!publicRepo.saveOrder(kind, ids)) {
        message = publicRepo.error();
        return false;
    }
    message.clear();
    emit changed();
    return true;
}

QJsonArray NoteDepartment::cloudEntries() const {
    QJsonArray result;
    for (auto value : publicRepo.entries()) {
        auto e = value.toObject();
        if (e["kind"] == 2 || (e["kind"] == 1 && e["targetType"] == "website"))
            result.append(e);
        else if (e["kind"] == 1 && (e["targetType"] == "file" || e["targetType"] == "folder")) {
            e["desktopOnly"] = true;
            result.append(e);
        }
    }
    return result;
}
bool NoteDepartment::applyCloudOrder(int kind, const QStringList &ids) {
    if (kind != 1 && kind != 2)
        return false;
    QStringList merged = ids;
    merged.removeDuplicates();
    if (!publicRepo.saveOrder(kind, merged)) {
        message = publicRepo.error();
        return false;
    }
    emit changed();
    return true;
}
bool NoteDepartment::applyCloudEntry(const QString &id, const QJsonObject &entry, bool deleted) {
    const auto old = this->entry(id);
    const bool validOld = old["kind"] == 2 ||
                          (old["kind"] == 1 && (old["targetType"] == "website" || old["desktopOnly"].toBool()));
    if (!old.isEmpty() && !validOld) {
        message = "同步 ID 与本地秘密冲突";
        return false;
    }
    const bool validEntry =
        entry["kind"] == 2 ||
        (entry["kind"] == 1 &&
         (entry["targetType"] == "website" ||
          ((entry["targetType"] == "file" || entry["targetType"] == "folder") && entry["desktopOnly"].toBool())));
    if (!deleted && (entry["id"] != id || !validEntry)) {
        message = "云端纸条类型无效";
        return false;
    }
    if (!deleted) {
        if (entry["title"].toString().trimmed().isEmpty() || !entry["title"].isString() ||
            !TagRules::selectionError(entry["tags"].toString()).isEmpty())
            return false;
        if (entry["kind"] == 1 && !BookmarkTarget::validate(entry).isEmpty())
            return false;
        if (entry["kind"] == 2 && entry.contains("body") && !entry["body"].isString())
            return false;
    }
    auto next = withoutId(publicRepo.entries(), id);
    if (!deleted)
        next.append(entry);
    if (!publicRepo.save(next, publicRepo.indexed())) {
        message = publicRepo.error();
        return false;
    }
    emit changed();
    return true;
}

QJsonObject NoteDepartment::readCloudVault() const {
    QFile f(repo->path() + ".cloud.json");
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QJsonParseError err;
    const auto doc = QJsonDocument::fromJson(f.readAll(), &err);
    return err.error == QJsonParseError::NoError && doc.isObject() ? doc.object() : QJsonObject();
}

bool NoteDepartment::writeCloudVault(const QJsonObject &state) const {
    QSaveFile f(repo->path() + ".cloud.json");
    const auto bytes = QJsonDocument(state).toJson(QJsonDocument::Compact);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
}

void NoteDepartment::syncCloudVaultWithMaster(const QByteArray &masterKey, const QByteArray &salt, bool markRekey) {
    if (masterKey.size() != 32 || salt.size() != 16)
        return;
    auto state = readCloudVault();
    auto meta = state.value("meta").toObject();
    const auto saltB64 = QString::fromLatin1(salt.toBase64());
    if (meta.isEmpty() || meta["salt"].toString() != saltB64 || markRekey) {
        const auto verifierPlain =
            QJsonDocument(QJsonObject{{"magic", "ZTL-VAULT-V3"}, {"salt", saltB64}}).toJson(QJsonDocument::Compact);
        meta["kdf"] = "PBKDF2-SHA256-600000";
        meta["salt"] = saltB64;
        meta["verifier"] = CryptoTool::encrypt(verifierPlain, masterKey);
        meta["rev"] = meta.value("rev").toInt(0);
        meta["dirty"] = true;
        if (markRekey)
            meta["rekey"] = true;
    }
    auto cloudItems = state.value("items").toObject();
    QSet<QString> localIds;
    bool localVaultDirty = false;
    auto localVault = repo->exists() ? repo->read() : QJsonObject();
    auto localSealed = localVault["entries"].toArray();
    for (const auto &v : items) {
        const auto e = v.toObject();
        const auto id = e["id"].toString();
        localIds.insert(id);
        const auto existing = cloudItems.value(id).toObject();
        const bool sameTitle = existing["title"].toString() == e["title"].toString();
        bool bodyMatches = false;
        if (!existing.isEmpty() && !existing["deleted"].toBool() && sameTitle && !markRekey) {
            bool ok = false;
            auto plain = CryptoTool::decrypt(existing["cipher"].toObject(), masterKey, &ok);
            const auto dec = QJsonDocument::fromJson(plain).object();
            CryptoTool::wipe(plain);
            if (ok && dec["body"].toString() == e["body"].toString())
                bodyMatches = true;
        }
        if (!bodyMatches) {
            auto plain = QJsonDocument(QJsonObject{{"id", id},
                                                   {"kind", 0},
                                                   {"title", e["title"]},
                                                   {"body", e["body"]},
                                                   {"createdAt", e["createdAt"]}})
                             .toJson(QJsonDocument::Compact);
            QJsonObject item{
                {"id", id},
                {"title", e["title"]},
                {"cipher", CryptoTool::encrypt(plain, masterKey)},
                {"createdAt", QDateTime::fromString(e["createdAt"].toString(), Qt::ISODateWithMs).toSecsSinceEpoch()},
                {"rev", existing.value("rev").toInt(0)},
                {"dirty", true},
                {"deleted", false}};
            CryptoTool::wipe(plain);
            cloudItems[id] = item;
        }
    }
    for (auto it = cloudItems.begin(); it != cloudItems.end(); ++it) {
        const auto item = it.value().toObject();
        if (singleItemSession || item["deleted"].toBool() || localIds.contains(it.key()))
            continue;
        bool ok = false;
        auto plain = CryptoTool::decrypt(item["cipher"].toObject(), masterKey, &ok);
        const auto dec = QJsonDocument::fromJson(plain).object();
        CryptoTool::wipe(plain);
        if (ok && !dec.isEmpty() && VaultCodec::ready(localVault)) {
            upsert(items, dec);
            upsert(localSealed, VaultCodec::seal(localVault, dec));
            localVaultDirty = true;
        }
    }
    if (localVaultDirty) {
        localVault["entries"] = localSealed;
        if (repo->write(localVault))
            sessionVault = localVault;
    }
    state["meta"] = meta;
    state["items"] = cloudItems;
    if (writeCloudVault(state))
        emit cloudVaultChanged();
}

void NoteDepartment::removeCloudVaultItem(const QString &id) {
    auto state = readCloudVault();
    auto cloudItems = state.value("items").toObject();
    if (!cloudItems.contains(id))
        return;
    auto item = cloudItems.value(id).toObject();
    if (item.value("rev").toInt(0) == 0)
        cloudItems.remove(id);
    else {
        item["deleted"] = true;
        item["dirty"] = true;
        cloudItems[id] = item;
    }
    state["items"] = cloudItems;
    if (writeCloudVault(state))
        emit cloudVaultChanged();
}

QJsonObject NoteDepartment::cloudVaultState() const { return readCloudVault(); }

bool NoteDepartment::applyRemoteVault(const QJsonObject &remoteVault) {
    auto state = readCloudVault();
    if (unlocked() || hasSecretSession()) {
        const auto currentMeta = state["meta"].toObject();
        bool changedMeta = !currentMeta["dirty"].toBool() &&
            currentMeta["salt"] != remoteVault["meta"].toObject()["salt"];
        const auto before = state["items"].toObject();
        QJsonObject incoming;
        for (auto value : remoteVault["items"].toArray()) {
            const auto item = value.toObject();
            incoming[item["id"].toString()] = item;
        }
        for (auto value : items) {
            const auto id = value.toObject()["id"].toString();
            changedMeta = changedMeta || (!before[id].toObject()["dirty"].toBool() &&
                before[id].toObject()["rev"] != incoming[id].toObject()["rev"]);
        }
        if (changedMeta) {
            lock();
            state = readCloudVault();
        }
    }
    auto localMeta = state.value("meta").toObject();
    const auto remoteMeta = remoteVault.value("meta").toObject();
    auto conflicts = state["conflicts"].toObject();
    bool dirtyItems = false;
    for (auto value : state["items"].toObject())
        dirtyItems = dirtyItems || value.toObject()["dirty"].toBool();
    const bool identityConflict = !localMeta.isEmpty() && !remoteMeta.isEmpty() &&
        localMeta["salt"] != remoteMeta["salt"] &&
        ((localMeta["dirty"].toBool() && localMeta["rev"] != remoteMeta["rev"]) ||
         (!localMeta["dirty"].toBool() && dirtyItems));
    if (identityConflict) {
        conflicts["$meta"] = QJsonObject{{"catalog", remoteVault}};
        state["conflicts"] = conflicts;
        return writeCloudVault(state);
    }
    if (localMeta["dirty"].toBool() && remoteMeta["rev"].toInt() != localMeta["rev"].toInt())
        conflicts["$meta"] = QJsonObject{{"catalog", remoteVault}};
    if (!remoteMeta.isEmpty() && !localMeta.value("dirty").toBool()) {
        localMeta = remoteMeta;
        localMeta["dirty"] = false;
        localMeta["rekey"] = false;
        state["meta"] = localMeta;
    }
    auto localItems = state.value("items").toObject();
    QSet<QString> remoteIds;
    for (const auto &v : remoteVault.value("items").toArray()) {
        const auto r = v.toObject();
        const auto id = r["id"].toString();
        remoteIds.insert(id);
        const auto cur = localItems.value(id).toObject();
        if (cur.value("dirty").toBool()) {
            if (cur["rev"].toInt() != r["rev"].toInt())
                conflicts[id] = QJsonObject{{"remote", r}};
            continue;
        }
        QJsonObject merged = r;
        if (!r.contains("cipher") && cur["rev"] == r["rev"] && cur.contains("cipher"))
            merged["cipher"] = cur["cipher"];
        merged["dirty"] = false;
        merged["deleted"] = false;
        localItems[id] = merged;
    }
    QSet<QString> removedIds;
    for (auto it = localItems.begin(); it != localItems.end();) {
        const auto cur = it.value().toObject();
        if (cur["dirty"].toBool() && !cur["deleted"].toBool() &&
            cur["rev"].toInt() > 0 && !remoteIds.contains(it.key()))
            conflicts[it.key()] = QJsonObject{{"remote", QJsonObject{{"id", it.key()}, {"deleted", true}, {"rev", 0}}}};
        if (!cur.value("dirty").toBool() && !remoteIds.contains(it.key()) && cur.value("rev").toInt(0) > 0) {
            removedIds.insert(it.key());
            it = localItems.erase(it);
        } else
            ++it;
    }
    state["items"] = localItems;
    state["conflicts"] = conflicts;
    if (!removedIds.isEmpty() && repo->exists()) {
        auto vault = repo->read();
        auto sealed = vault["entries"].toArray();
        for (const auto &id : removedIds)
            sealed = withoutId(sealed, id);
        vault["entries"] = sealed;
        if (!repo->write(vault)) {
            message = repo->error();
            return false;
        }
        for (const auto &id : removedIds)
            items = withoutId(items, id);
    }
    const bool saved = writeCloudVault(state);
    if (saved) {
        catalogVault = ~quint64(0);
        emit changed();
    }
    return saved;
}

bool NoteDepartment::resolveVaultConflict(const QString &id, bool keepLocal, QString *archivePath) {
    auto state = readCloudVault();
    auto conflicts = state["conflicts"].toObject();
    if (!conflicts.contains(id) || (id == "$meta" && keepLocal)) {
        message = "请先同步目录，主密码冲突需保留备份后采用云端版本";
        return false;
    }
    if (!flushDrafts())
        return false;
    if (keepLocal) {
        auto conflict = conflicts[id].toObject();
        auto remote = conflict["remote"].toObject();
        if (!remote["deleted"].toBool() && !remote["cipher"].isObject()) {
            QJsonObject fetched;
            if (!cipherFetcher || !cipherFetcher(id, &fetched, &message) ||
                fetched["id"] != id || fetched["rev"] != remote["rev"] ||
                fetched["title"] != remote["title"] || !fetched["cipher"].isObject() ||
                readCloudVault() != state) {
                message = "无法备份当前云端密文，请同步目录后重新处理冲突";
                return false;
            }
            conflict["remote"] = fetched;
            conflicts[id] = conflict;
            state["conflicts"] = conflicts;
        }
    }
    const auto archive = repo->path() + ".conflict-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSaveFile file(archive);
    const auto bytes = QJsonDocument(QJsonObject{{"vault", repo->read()}, {"cloud", state}}).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        message = "冲突备份保存失败，双方版本均已保留";
        return false;
    }
    if (archivePath)
        *archivePath = archive;
    lock();
    auto localItems = state["items"].toObject();
    if (id == "$meta") {
        const auto catalog = conflicts[id].toObject()["catalog"].toObject();
        if (!repo->write(QJsonObject())) {
            message = repo->error();
            return false;
        }
        state["meta"] = catalog["meta"];
        localItems = {};
        for (auto value : catalog["items"].toArray()) {
            const auto item = value.toObject();
            localItems[item["id"].toString()] = item;
        }
        conflicts = {};
    } else {
        const auto remote = conflicts[id].toObject()["remote"].toObject();
        if (keepLocal) {
            auto local = localItems[id].toObject();
            local["rev"] = remote["rev"].toInt();
            local["dirty"] = true;
            localItems[id] = local;
        } else {
            auto vault = repo->read();
            vault["entries"] = withoutId(vault["entries"].toArray(), id);
            vault["drafts"] = withoutId(vault["drafts"].toArray(), id);
            if (!repo->write(vault)) {
                message = repo->error();
                return false;
            }
            if (remote["deleted"].toBool())
                localItems.remove(id);
            else {
                auto clean = remote;
                clean["dirty"] = false;
                localItems[id] = clean;
            }
        }
        conflicts.remove(id);
    }
    state["items"] = localItems;
    state["conflicts"] = conflicts;
    if (!writeCloudVault(state)) {
        message = "冲突状态保存失败，请保留备份文件并重新处理";
        return false;
    }
    catalogVault = ~quint64(0);
    emit changed();
    emit cloudVaultChanged();
    return true;
}

void NoteDepartment::markCloudVaultMetaSynced(int rev, const QJsonObject &sentState) {
    auto state = readCloudVault();
    auto meta = state.value("meta").toObject();
    const auto sentMeta = sentState.value("meta").toObject();
    const bool matchesSentMeta = sentMeta.isEmpty() || meta == sentMeta;
    const bool wasRekey = sentMeta.isEmpty() ? meta.value("rekey").toBool()
                                             : sentMeta.value("rekey").toBool();
    meta["rev"] = rev;
    if (matchesSentMeta) {
        meta["dirty"] = false;
        meta["rekey"] = false;
    }
    state["meta"] = meta;
    if (wasRekey) {
        auto cloudItems = state.value("items").toObject();
        const auto sentItems = sentState.value("items").toObject();
        if (sentItems.isEmpty()) {
            for (auto it = cloudItems.begin(); it != cloudItems.end(); ++it) {
                auto item = it.value().toObject();
                if (!item.value("deleted").toBool() && item.value("rev").toInt(0) > 0) {
                    item["rev"] = rev;
                    item["dirty"] = false;
                    it.value() = item;
                }
            }
        } else {
            for (auto sentIt = sentItems.begin(); sentIt != sentItems.end(); ++sentIt) {
                const auto sentItem = sentIt.value().toObject();
                if (sentItem.value("deleted").toBool() || sentItem.value("rev").toInt(0) <= 0)
                    continue;
                auto item = cloudItems.value(sentIt.key()).toObject();
                if (item.isEmpty())
                    continue;
                const bool unchanged = item == sentItem;
                item["rev"] = rev;
                if (unchanged)
                    item["dirty"] = false;
                cloudItems[sentIt.key()] = item;
            }
        }
        state["items"] = cloudItems;
    }
    writeCloudVault(state);
}

void NoteDepartment::clearCloudVaultDirty() {
    auto state = readCloudVault();
    auto meta = state.value("meta").toObject();
    if (!meta.isEmpty()) {
        meta["dirty"] = false;
        meta["rekey"] = false;
        state["meta"] = meta;
    }
    auto cloudItems = state.value("items").toObject();
    for (auto it = cloudItems.begin(); it != cloudItems.end(); ++it) {
        auto item = it.value().toObject();
        if (!item.value("deleted").toBool()) {
            item["dirty"] = false;
            it.value() = item;
        }
    }
    state["items"] = cloudItems;
    writeCloudVault(state);
}

void NoteDepartment::markCloudVaultItemSynced(const QString &id, int rev, bool deleted, const QJsonObject &sentItem) {
    auto state = readCloudVault();
    auto cloudItems = state.value("items").toObject();
    if (!cloudItems.contains(id))
        return;
    const auto current = cloudItems.value(id).toObject();
    const bool unchanged = sentItem.isEmpty() || current == sentItem;
    if (deleted) {
        if (unchanged) {
            cloudItems.remove(id);
        } else {
            auto item = current;
            item["rev"] = 0;
            item["dirty"] = true;
            item["deleted"] = false;
            cloudItems[id] = item;
        }
    } else {
        auto item = current;
        item["rev"] = rev;
        if (unchanged)
            item["dirty"] = false;
        cloudItems[id] = item;
    }
    state["items"] = cloudItems;
    writeCloudVault(state);
}

bool NoteDepartment::exportVaultForMigration(const QString &password, QJsonObject *vaultMeta, QJsonArray *vaultItems) {
    if (!unlock(password))
        return false;
    const auto state = readCloudVault();
    *vaultMeta = state.value("meta").toObject();
    vaultMeta->remove("dirty");
    vaultMeta->remove("rekey");
    QJsonArray exported;
    const auto cloudItems = state.value("items").toObject();
    for (auto it = cloudItems.begin(); it != cloudItems.end(); ++it) {
        auto item = it.value().toObject();
        if (item["deleted"].toBool())
            continue;
        item.remove("dirty");
        item.remove("deleted");
        exported.append(item);
    }
    *vaultItems = exported;
    lock(false);
    return true;
}

#include <QtTest>
#include <QtWidgets>
#include "notedepartment.h"
#include "cryptotool.h"
#include "vaultcodec.h"
class VaultTests:public QObject {
    Q_OBJECT
private slots:
    void delayedAcknowledgementPreservesNewerEditAndRecreation() {
        QTemporaryDir dir;
        VaultRepository repo(dir.filePath("vault"));
        NoteDepartment notes(&repo);
        QVERIFY(notes.create("inflight-password"));
        QVERIFY(notes.save({{"id", "one"}, {"kind", 0}, {"title", "One"}, {"body", "sent body"}}));
        notes.markCloudVaultMetaSynced(1);
        notes.markCloudVaultItemSynced("one", 2, false);
        const auto sent = notes.cloudVaultState()["items"].toObject()["one"].toObject();
        auto edited = notes.entry("one");
        edited["body"] = "newer edit";
        QVERIFY(notes.save(edited));
        notes.markCloudVaultItemSynced("one", 3, false, sent);
        auto current = notes.cloudVaultState()["items"].toObject()["one"].toObject();
        QCOMPARE(current["rev"].toInt(), 3);
        QVERIFY(current["dirty"].toBool());
        QCOMPARE(notes.entry("one")["body"].toString(), QString("newer edit"));
        QVERIFY(notes.remove("one"));
        const auto deletion = notes.cloudVaultState()["items"].toObject()["one"].toObject();
        QVERIFY(notes.save(edited));
        notes.markCloudVaultItemSynced("one", 0, true, deletion);
        current = notes.cloudVaultState()["items"].toObject()["one"].toObject();
        QVERIFY(!current.isEmpty());
        QCOMPARE(current["rev"].toInt(), 0);
        QVERIFY(current["dirty"].toBool());
    }
    void rekeyAcknowledgementPreservesEditMadeDuringUpload() {
        QTemporaryDir dir;
        VaultRepository repo(dir.filePath("vault"));
        NoteDepartment notes(&repo);
        QVERIFY(notes.create("before-rekey-password"));
        QVERIFY(notes.save({{"id", "one"}, {"kind", 0}, {"title", "One"}, {"body", "sent body"}}));
        notes.markCloudVaultMetaSynced(1);
        notes.markCloudVaultItemSynced("one", 2, false);
        QVERIFY(notes.changePassword("after-rekey-password"));
        const auto sent = notes.cloudVaultState();
        auto edited = notes.entry("one");
        edited["body"] = "edit during rekey";
        QVERIFY(notes.save(edited));
        notes.markCloudVaultMetaSynced(3, sent);
        const auto state = notes.cloudVaultState();
        QVERIFY(!state["meta"].toObject()["dirty"].toBool());
        const auto current = state["items"].toObject()["one"].toObject();
        QCOMPARE(current["rev"].toInt(), 3);
        QVERIFY(current["dirty"].toBool());
        QCOMPARE(notes.entry("one")["body"].toString(), QString("edit during rekey"));
    }
    void conflictArchiveCanBeRestoredWithoutLosingOriginal() {
        QTemporaryDir dir;
        VaultRepository source(dir.filePath("source"));
        NoteDepartment original(&source);
        QVERIFY(original.create("archive-password"));
        QVERIFY(original.save({{"id", "saved"}, {"kind", 0}, {"title", "Saved"}, {"body", "recoverable"}}));
        const auto archive = dir.filePath("conflict-archive");
        QFile file(archive);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(QJsonObject{{"vault", source.read()}, {"cloud", original.cloudVaultState()}}).toJson());
        file.close();
        VaultRepository target(dir.filePath("target"));
        NoteDepartment restored(&target);
        QVERIFY(restored.create("existing-password"));
        const auto before = target.read();
        QVERIFY(!restored.restore(archive, "wrong-password"));
        QCOMPARE(target.read(), before);
        QVERIFY2(restored.restore(archive, "archive-password"), qPrintable(restored.error()));
        QCOMPARE(restored.entry("saved")["body"].toString(), QString("recoverable"));
        QVERIFY(QFile::exists(target.path() + ".before-restore"));
    }
    void conflictingCloudEditPreservesBothVersions() {
        QTemporaryDir dir;
        VaultRepository repo(dir.filePath("vault"));
        NoteDepartment notes(&repo);
        QVERIFY(notes.create("conflict-password"));
        QVERIFY(notes.save({{"id", "one"}, {"kind", 0}, {"title", "Local"}, {"body", "local body"}}));
        notes.markCloudVaultMetaSynced(1);
        notes.markCloudVaultItemSynced("one", 2, false);
        auto item = notes.entry("one");
        item["body"] = "unsynced local edit";
        QVERIFY(notes.save(item));
        auto remote = notes.cloudVaultState()["items"].toObject()["one"].toObject();
        remote["rev"] = 3;
        const QJsonValue remoteCipher = remote.value("cipher");
        remote.remove("cipher");
        notes.setCipherFetcher([&](const QString &, QJsonObject *fetched, QString *) {
            *fetched = remote;
            (*fetched)["cipher"] = remoteCipher;
            return true;
        });
        QVERIFY(notes.applyRemoteVault({{"meta", notes.cloudVaultState()["meta"]}, {"items", QJsonArray{remote}}}));
        const auto state = notes.cloudVaultState();
        QCOMPARE(state["items"].toObject()["one"].toObject()["rev"].toInt(), 2);
        QCOMPARE(state["conflicts"].toObject()["one"].toObject()["remote"].toObject()["rev"].toInt(), 3);
        QCOMPARE(notes.entry("one")["body"].toString(), QString("unsynced local edit"));
        QString archive;
        QVERIFY2(notes.resolveVaultConflict("one", true, &archive), qPrintable(notes.error()));
        QVERIFY(QFile::exists(archive));
        auto resolved = notes.cloudVaultState()["items"].toObject()["one"].toObject();
        QCOMPARE(resolved["rev"].toInt(), 3);
        QVERIFY(resolved["dirty"].toBool());
        QVERIFY(notes.cloudVaultState()["conflicts"].toObject().isEmpty());
        remote["rev"] = 4;
        QVERIFY(notes.applyRemoteVault({{"meta", notes.cloudVaultState()["meta"]}, {"items", QJsonArray{remote}}}));
        QVERIFY(notes.resolveVaultConflict("one", false, &archive));
        resolved = notes.cloudVaultState()["items"].toObject()["one"].toObject();
        QCOMPARE(resolved["rev"].toInt(), 4);
        QVERIFY(!resolved["dirty"].toBool());
        QVERIFY(repo.read()["entries"].toArray().isEmpty());
        QFile saved(archive);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const auto bytes = saved.readAll();
        QVERIFY(!bytes.contains("unsynced local edit"));
        QVERIFY(QJsonDocument::fromJson(bytes).object()["vault"].isObject());
    }
    void partialSessionCannotRunWholeVaultMaintenance() {
        QTemporaryDir dir;
        VaultRepository repo(dir.filePath("vault"));
        NoteDepartment notes(&repo);
        QVERIFY(notes.create("maintenance-password"));
        QVERIFY(notes.save({{"id", "one"}, {"kind", 0}, {"title", "One"}, {"body", "first"}}));
        QVERIFY(notes.save({{"id", "two"}, {"kind", 0}, {"title", "Two"}, {"body", "second"}}));
        notes.lock();
        QVERIFY(notes.unlockSecretSession("maintenance-password"));
        QVERIFY(notes.openSecret("one"));
        const auto before = repo.read();
        QVERIFY(!notes.backup(dir.filePath("partial-backup")));
        QVERIFY(!QFile::exists(dir.filePath("partial-backup")));
        QVERIFY(!notes.changePassword("replacement-password"));
        QCOMPARE(repo.read(), before);
        notes.closeSecret();
        QVERIFY(notes.unlock("maintenance-password"));
        QCOMPARE(notes.entries().size(), 2);
        QVERIFY(notes.backup(dir.filePath("complete-backup")));
        QVERIFY(notes.changePassword("replacement-password"));
        notes.lock();
        QVERIFY(notes.unlock("replacement-password"));
        QCOMPARE(notes.entries().size(), 2);
    }
    void remoteRekeyPreservesUnsentRecoveryDraft() {
        QTemporaryDir dir;
        VaultRepository repo(dir.filePath("vault"));
        NoteDepartment notes(&repo);
        QVERIFY(notes.create("original-password"));
        QVERIFY(notes.save({{"id", "one"}, {"kind", 0}, {"title", "One"}, {"body", "first"}}));
        notes.markCloudVaultMetaSynced(1);
        notes.markCloudVaultItemSynced("one", 2, false);
        auto draft = notes.entry("one");
        draft["body"] = "unsent recovery text";
        QVERIFY(notes.preserveDraft(draft));
        notes.lock();
        const auto before = repo.read();

        VaultRepository otherRepo(dir.filePath("other"));
        NoteDepartment other(&otherRepo);
        QVERIFY(other.create("remote-new-password"));
        QVERIFY(other.save({{"id", "one"}, {"kind", 0}, {"title", "One"}, {"body", "remote"}}));
        auto remote = other.cloudVaultState();
        auto meta = remote["meta"].toObject();
        meta["rev"] = 3;
        auto item = remote["items"].toObject()["one"].toObject();
        item["rev"] = 3;
        QVERIFY(notes.applyRemoteVault({{"meta", meta}, {"items", QJsonArray{item}}}));
        QVERIFY(!notes.unlockSecretSession("remote-new-password"));
        QCOMPARE(repo.read(), before);
    }
    void selectedCloudSecretUsesOnlyOneCipherAndRejectsLateResult(){
        QTemporaryDir dir;
        VaultRepository sourceRepo(dir.filePath("source"));NoteDepartment source(&sourceRepo);
        QVERIFY(source.create("single-master-password"));
        for(int i=0;i<100;++i)
            QVERIFY(source.save({{"id",QString::number(i)},{"kind",0},{"title",QString("Title %1").arg(i)},{"body",QString("private-%1").arg(i)}}));
        auto state=source.cloudVaultState();auto metadata=state["meta"].toObject();metadata["rev"]=1;
        const auto originals=state["items"].toObject();QJsonArray catalog;
        for(auto it=originals.begin();it!=originals.end();++it){auto item=it.value().toObject();item.remove("cipher");item.remove("dirty");item["rev"]=1;catalog.append(item);}
        VaultRepository repo(dir.filePath("fresh"));NoteDepartment notes(&repo);
        QVERIFY(notes.applyRemoteVault({{"meta",metadata},{"items",catalog}}));
        int fetched=0;bool cancel=false;
        notes.setCipherFetcher([&](const QString &id,QJsonObject *item,QString *){
            ++fetched;*item=originals[id].toObject();(*item)["rev"]=1;
            if(cancel)notes.lock();
            return true;
        });
        QVERIFY(!notes.unlockSecretSession("wrong-password"));QCOMPARE(fetched,0);
        QVERIFY(notes.unlockSecretSession("single-master-password"));QCOMPARE(fetched,0);QVERIFY(notes.entries().isEmpty());
        QVERIFY(notes.openSecret("0"));QCOMPARE(fetched,1);QCOMPARE(notes.entries().size(),1);
        QCOMPARE(notes.entry("0")["body"].toString(),QString("private-0"));QVERIFY(!notes.entry("1").contains("body"));
        notes.closeSecret();QVERIFY(notes.hasSecretSession());QVERIFY(notes.entries().isEmpty());QVERIFY(!notes.entry("0").contains("body"));
        QVERIFY(notes.openSecret("1"));QCOMPARE(fetched,2);QCOMPARE(notes.entries().size(),1);QVERIFY(!notes.entry("0").contains("body"));
        const auto before=repo.read();cancel=true;
        QVERIFY(!notes.openSecret("2"));QCOMPARE(repo.read(),before);QVERIFY(!notes.hasSecretSession());QVERIFY(notes.entries().isEmpty());
        const auto cached=notes.cloudVaultState()["items"].toObject();int cipherCount=0;
        for(auto value:cached)if(value.toObject().contains("cipher"))++cipherCount;
        QCOMPARE(cipherCount,2);
    }
    void authoritativeCloudUpdatesSurviveMaintenanceAndDeletion(){
        QTemporaryDir dir;VaultRepository sourceRepo(dir.filePath("source"));NoteDepartment source(&sourceRepo);
        QVERIFY(source.create("cloud-master-password"));
        QVERIFY(source.save({{"id","one"},{"kind",0},{"title","Original"},{"body","old"}}));
        auto original=source.cloudVaultState();auto meta=original["meta"].toObject();meta["rev"]=1;
        auto item=original["items"].toObject()["one"].toObject();item.remove("dirty");item["rev"]=1;
        VaultRepository repo(dir.filePath("client"));NoteDepartment notes(&repo);
        QVERIFY(notes.applyRemoteVault({{"meta",meta},{"items",QJsonArray{item}}}));
        QVERIFY(notes.unlock("cloud-master-password"));notes.lock();
        auto changed=source.entry("one");changed["title"]="Updated";changed["body"]="new";QVERIFY(source.save(changed));
        item=source.cloudVaultState()["items"].toObject()["one"].toObject();item.remove("dirty");item["rev"]=2;
        QVERIFY(notes.applyRemoteVault({{"meta",meta},{"items",QJsonArray{item}}}));
        QVERIFY(notes.unlockSecretSession("cloud-master-password"));QVERIFY(notes.openSecret("one"));
        QCOMPARE(notes.entry("one")["body"].toString(),QString("new"));notes.closeSecret();
        QVERIFY(notes.unlock("cloud-master-password"));QCOMPARE(notes.entry("one")["title"].toString(),QString("Updated"));
        QVERIFY(notes.backup(dir.filePath("backup")));
        QVERIFY(notes.changePassword("changed-master-password"));notes.lock();
        QVERIFY(notes.unlock("changed-master-password"));QCOMPARE(notes.entry("one")["body"].toString(),QString("new"));notes.lock();
        notes.markCloudVaultMetaSynced(3);
        meta=notes.cloudVaultState()["meta"].toObject();
        QVERIFY(notes.applyRemoteVault({{"meta",meta},{"items",QJsonArray()}}));
        QVERIFY(notes.catalog().isEmpty());QVERIFY(repo.read()["entries"].toArray().isEmpty());
        QVERIFY(notes.unlockSecretSession("changed-master-password"));QVERIFY(!notes.openSecret("one"));QVERIFY(notes.entries().isEmpty());
        VaultRepository backupRepo(dir.filePath("restored"));NoteDepartment restored(&backupRepo);
        QVERIFY(restored.restore(dir.filePath("backup"),"cloud-master-password"));QCOMPARE(restored.entry("one")["body"].toString(),QString("new"));
    }
    void recoveryDraftSurvivesRestartBackupAndRekey(){
        QTemporaryDir dir;VaultRepository repo(dir.filePath("vault"));NoteDepartment notes(&repo);
        QVERIFY(notes.create("draft-master-password"));
        QVERIFY(notes.save({{"id","secret"},{"kind",0},{"title","正式标题"},{"body","上次保存的内容"}}));
        auto draft=notes.entry("secret");draft["title"]="";draft["body"]="unsaved-private-input-314159";
        QVERIFY(!notes.save(draft));QVERIFY2(notes.preserveDraft(draft),qPrintable(notes.error()));
        QCOMPARE(notes.entry("secret")["body"].toString(),QString("上次保存的内容"));
        QFile file(repo.path());QVERIFY(file.open(QIODevice::ReadOnly));QVERIFY(!file.readAll().contains("unsaved-private-input-314159"));file.close();notes.lock();
        NoteDepartment reopened(&repo);QVERIFY(reopened.recoveryDraft("secret").isEmpty());QVERIFY(!reopened.unlock("wrong-password"));
        QVERIFY(reopened.unlock("draft-master-password"));QCOMPARE(reopened.recoveryDraft("secret"),draft);
        const QJsonValue sealedDrafts=repo.read().value("drafts");QVERIFY(reopened.changePassword("new-draft-master-password"));QCOMPARE(repo.read()["drafts"],sealedDrafts);
        reopened.lock();QVERIFY(!reopened.unlock("draft-master-password"));QVERIFY(reopened.unlock("new-draft-master-password"));QCOMPARE(reopened.recoveryDraft("secret"),draft);
        QVERIFY(reopened.backup(dir.filePath("backup")));
        VaultRepository other(dir.filePath("restored"));NoteDepartment restored(&other);
        QVERIFY(restored.restore(dir.filePath("backup"),"new-draft-master-password"));QCOMPARE(restored.recoveryDraft("secret"),draft);
        auto fixed=draft;fixed["title"]="修正标题";QVERIFY(restored.save(fixed));QVERIFY(restored.recoveryDraft("secret").isEmpty());QVERIFY(other.read()["drafts"].toArray().isEmpty());
        QVERIFY(restored.preserveDraft(draft));QVERIFY(restored.remove("secret"));QVERIFY(restored.recoveryDraft("secret").isEmpty());QVERIFY(other.read()["drafts"].toArray().isEmpty());
        auto damaged=repo.read();auto drafts=damaged["drafts"].toArray();auto record=drafts[0].toObject();record["id"]="tampered";drafts[0]=record;damaged["drafts"]=drafts;QVERIFY(repo.write(damaged));
        QVERIFY(reopened.recoveryDraft("tampered").isEmpty());QVERIFY(reopened.error().contains("损坏"));QCOMPARE(reopened.entry("secret")["body"].toString(),QString("上次保存的内容"));
    }
    void recoveryDraftFallsBackToEncryptedMemory(){
        QTemporaryDir dir;const auto path=dir.filePath("vault");VaultRepository repo(path);NoteDepartment notes(&repo);
        QVERIFY(notes.create("fallback-master-password"));QVERIFY(notes.save({{"id","secret"},{"kind",0},{"title","正式标题"},{"body","original"}}));
        auto draft=notes.entry("secret");draft["title"]="";draft["body"]="fallback-private-text";
        QVERIFY(QFile::rename(path,path+".saved"));QVERIFY(QDir().mkdir(path));
        QVERIFY(!notes.preserveDraft(draft));QVERIFY(notes.error().contains("加密内存"));notes.lock();
        QVERIFY(!notes.backup(dir.filePath("incomplete-backup")));QVERIFY(!QFile::exists(dir.filePath("incomplete-backup")));
        QVERIFY(QDir().rmdir(path));QVERIFY(QFile::rename(path+".saved",path));
        QVERIFY(notes.unlock("fallback-master-password"));QCOMPARE(notes.recoveryDraft("secret"),draft);
        QVERIFY(notes.backup(dir.filePath("complete-backup")));notes.lock();
        NoteDepartment reopened(&repo);QVERIFY(reopened.unlock("fallback-master-password"));QCOMPARE(reopened.recoveryDraft("secret"),draft);
        // An unrelated vault must never receive this instance's fallback ciphertext.
        QVERIFY(QFile::rename(path,path+".saved"));QVERIFY(QDir().mkdir(path));draft["body"]="latest-private-text";QVERIFY(!reopened.preserveDraft(draft));
        QVERIFY(QDir().rmdir(path));VaultRepository foreign(dir.filePath("foreign"));NoteDepartment other(&foreign);QVERIFY(other.create("foreign-master-password"));
        QVERIFY(repo.write(foreign.read()));const auto before=repo.read();QVERIFY(!reopened.backup(dir.filePath("wrong-vault-backup")));QCOMPARE(repo.read(),before);
        QVERIFY(repo.write(VaultRepository(path+".saved").read()));
    }
    void lockedCreationBackupAndRekey(){
        QTemporaryDir dir;VaultRepository repo(dir.filePath("vault"));NoteDepartment notes(&repo);QVERIFY(notes.create("portable-master-password"));notes.lock();QVERIFY(notes.creationReady());
        const QString body=QString(10000,QChar('x'))+"private-value-978";QVERIFY(notes.save({{"id","unopened"},{"kind",0},{"title","标题"},{"body",body}}));QVERIFY(!notes.unlocked());QVERIFY(notes.entries().isEmpty());QVERIFY(!notes.entry("unopened").contains("body"));
        QFile f(repo.path());QVERIFY(f.open(QIODevice::ReadOnly));QVERIFY(!f.readAll().contains("private-value-978"));f.close();QVERIFY(notes.backup(dir.filePath("backup")));
        VaultRepository other(dir.filePath("another-machine/vault"));NoteDepartment restored(&other);QVERIFY2(restored.restore(dir.filePath("backup"),"portable-master-password"),qPrintable(restored.error()));QCOMPARE(restored.entry("unopened")["body"].toString(),body);
        const QJsonValue sealed=other.read().value("entries");QVERIFY(restored.changePassword("replacement-master-password"));QCOMPARE(other.read()["entries"],sealed);restored.lock();QVERIFY(!restored.unlock("portable-master-password"));QVERIFY(restored.unlock("replacement-master-password"));QCOMPARE(restored.entry("unopened")["body"].toString(),body);restored.lock();
        auto original=other.read();
        for(const QString &field:{"private","publicKey","metadata","payload","wrappedKey"}){
            auto modified=original;
            if(field=="publicKey"){auto pub=QByteArray::fromBase64(modified[field].toString().toLatin1());pub[pub.size()-1]^=1;modified[field]=QString::fromLatin1(pub.toBase64());}
            else if(field=="private"){auto data=modified[field].toObject();data["tag"]="broken";modified[field]=data;}
            else{auto records=modified["entries"].toArray();auto e=records[0].toObject();if(field=="metadata")e["id"]="different-id";else if(field=="wrappedKey")e[field]="broken";else{auto payload=e[field].toObject();payload["tag"]="broken";e[field]=payload;}records[0]=e;modified["entries"]=records;}
            QVERIFY(other.write(modified));QVERIFY(!restored.unlock("replacement-master-password"));QVERIFY(!restored.unlocked());QCOMPARE(other.read(),modified);
        }
        QVERIFY(other.write(original));QVERIFY(restored.unlock("replacement-master-password"));restored.lock();
        auto before=repo.read();QVERIFY(!notes.restore(dir.filePath("backup"),"wrong-password"));QCOMPARE(repo.read(),before);
    }
    void legacyUpgradeIsValidated(){
        QTemporaryDir dir;VaultRepository repo(dir.filePath("vault"));const auto salt=CryptoTool::random(16);auto key=CryptoTool::derive("legacy-password",salt);
        const QJsonArray old{QJsonObject{{"id","legacy"},{"kind",0},{"title","旧秘密"},{"body","old-private-content"},{"tags","old tag"}}};auto envelope=CryptoTool::encrypt(QJsonDocument(old).toJson(QJsonDocument::Compact),key);CryptoTool::wipe(key);envelope["version"]=1;envelope["kdf"]="PBKDF2-SHA256-600000";envelope["salt"]=QString::fromLatin1(salt.toBase64());QVERIFY(repo.write(envelope));
        NoteDepartment notes(&repo);QVERIFY(!notes.creationReady());QVERIFY(!notes.save({{"kind",0},{"title","未升级时禁止新增"},{"body","secret"}}));QCOMPARE(repo.read(),envelope);QVERIFY(!notes.unlock("wrong-password"));QCOMPARE(repo.read(),envelope);
        QVERIFY2(notes.unlock("legacy-password"),qPrintable(notes.error()));QCOMPARE(repo.read()["version"].toInt(),2);QCOMPARE(notes.entry("legacy")["body"].toString(),QString("old-private-content"));QVERIFY(!notes.entry("legacy").contains("tags"));notes.lock();QVERIFY(notes.save({{"id","new"},{"kind",0},{"title","新增"},{"body","new-private-content"}}));QVERIFY(notes.unlock("legacy-password"));QCOMPARE(notes.entries().size(),2);
    }
};
QTEST_MAIN(VaultTests)
#include "test_vault.moc"

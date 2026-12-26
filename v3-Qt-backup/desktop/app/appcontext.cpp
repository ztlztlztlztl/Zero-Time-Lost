#include "appcontext.h"
#include "paths.h"
#include "configmanager.h"
#include "cachemanager.h"
#include "mailaccountmanager.h"
#include "mailmanager.h"
#include "cloudconnection.h"
#include <QSettings>
#include <QApplication>
#include <QInputDialog>
#include <QMessageBox>
#include "draftstore.h"
#include "filebatch.h"
AppContext::AppContext(QObject *parent):QObject(parent),clock(this),tasks(Paths::data("database/tasks.db")),
    vault(Paths::data("vault.ztlvault")),ddl(&tasks,this),notes(&vault,this),mail(this),home(this){
    ConfigManager::getInstance()->initialize();CacheManager::getInstance()->initialize();
    MailAccountManager::getInstance()->initialize();
    if(!MailManager::getInstance()->initialize())qWarning()<<"邮件数据库初始化失败："<<MailManager::getInstance()->error();
    cloud=new CloudSync(&tasks,&ddl,&notes,this);
    connect(cloud,&CloudSync::sharedSettingsUploaded,this,[this]{home.refresh(true);});
    connect(CloudConnection::instance(),&CloudConnection::migrateRequested,this,[this]{
        if(!CloudConnection::enabled()){emit CloudConnection::instance()->status("请先启用并连接个人云端");return;}
        QString password;
        if(notes.exists()){
            bool ok=false;
            password=QInputDialog::getText(QApplication::activeWindow(),"一键迁移本机旧数据与密库上云","请输入 Note 主密码以解密并封装密库：",QLineEdit::Password,{},&ok);
            if(!ok){password.fill(QChar(0));return;}
        }
        emit CloudConnection::instance()->status("正在迁移本机数据与密库到云端…");
        cloud->migrateV2ToCloud(password,[](bool ok,const QString &msg){
            emit CloudConnection::instance()->status(msg);
            if(auto w=QApplication::activeWindow())
                (ok?QMessageBox::information(w,"迁移完成",msg):QMessageBox::warning(w,"迁移失败",msg));
        });
        password.fill(QChar(0));
    });
    connect(cloud,&CloudSync::synced,this,[this]{if(CloudConnection::enabled()&&ConfigManager::getInstance()->getMailBasical().pollingInterval!=-1)mail.mailPolling(false);});
    connect(CloudConnection::instance(),&CloudConnection::settingsChanged,this,[this]{mail.stop();reloadSettings();});
    if(!ddl.purgeExpired(QDateTime::currentDateTime()))qWarning()<<"事务清理失败："<<ddl.error();
    connect(ConfigManager::getInstance(),&ConfigManager::mailBasicalChanged,this,&AppContext::reloadSettings);
    clock.every("reminder-prune",86400,[this]{if(!tasks.pruneReminderReceipts())qWarning()<<"提醒回执清理失败";});
    reloadSettings();
    if(ConfigManager::getInstance()->getMailBasical().pollingInterval!=-1)
        clock.every("mail-start",1,[this]{clock.remove("mail-start");mail.mailPolling(false);},true);
    clock.every("home",300,[this]{home.refresh();},true);
    clock.every("reminders",15,[this]{
        if(!CloudConnection::enabled() && !qApp->property("ztlSetupActive").toBool())
            ddl.checkReminders(BusinessClock::now(),ConfigManager::getInstance()->getDeadlineBasical().advanceMinutesList);
    },true);
}
AppContext::~AppContext(){shutdown();}
void AppContext::reloadSettings(){
    QSettings s;
    const int interval=ConfigManager::getInstance()->getMailBasical().pollingInterval;
    if(qApp->property("ztlSetupActive").toBool()||interval==-1||CloudConnection::enabled()){clock.remove("mail");clock.remove("mail-start");}
    else clock.every("mail",qBound(1,interval,1440)*60,[this]{mail.mailPolling(false);});
    qApp->setProperty("ztlAnimation",s.value("animation",true));
}
QStringList AppContext::flushAll(){
    QStringList errors;
    if(QFile::exists(FileBatch::journal())){if(!FileBatch::recover()){errors.append("共享设置提交日志尚未恢复");return errors;}ConfigManager::getInstance()->reload();MailAccountManager::getInstance()->reload();}
    if(!notes.flush())errors.append("秘密恢复草稿："+notes.error());
    if(!DraftStore::flush())errors.append("编辑恢复草稿");
    for(auto owner:QList<QObject*>{ConfigManager::getInstance(),CacheManager::getInstance(),MailAccountManager::getInstance()})
        for(auto engine:owner->findChildren<HelpJsonIOEngine*>())if(!engine->flush())errors.append(engine->error());
    QSettings settings;settings.sync();if(settings.status()!=QSettings::NoError)errors.append("通用设置");
    if(cloud&&!cloud->flush())errors.append("云端同步状态");
    return errors;
}
void AppContext::shutdown(){
    if(stopped)return;flushAll();stopped=true;clock.stop();mail.stop();notes.lock();
    for(auto engine:ConfigManager::getInstance()->findChildren<HelpJsonIOEngine*>())engine->forceWrite();
    for(auto engine:CacheManager::getInstance()->findChildren<HelpJsonIOEngine*>())engine->forceWrite();
    for(auto engine:MailAccountManager::getInstance()->findChildren<HelpJsonIOEngine*>())engine->forceWrite();
    MailManager::getInstance()->clearUp();
}

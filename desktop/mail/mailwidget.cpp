#include "uipalette.h"
#include "cloudconnection.h"
#include "pageheader.h"
#include "mailwidget.h"
#include "mailmanager.h"
#include "mailstyle.h"
#include <QPointer>
#include <QUrl>

MailWidget::MailWidget(MailGetService *department,QWidget *parent):QWidget(parent),m_mailGetService(department){
    setAttribute(Qt::WA_StyledBackground,true);setObjectName("mailPage");setStyleSheet(UiPalette::style(MailStyle::sheet));
    auto layout=new QVBoxLayout(this);layout->setContentsMargins(24,16,24,14);layout->setSpacing(12);
    addPageHeader(layout,"Mail");
    pages=new QStackedWidget;pages->setObjectName("mailPages");layout->addWidget(pages,1);
    m_mailSimpleDisplay=new MailSimpleDisplayWidget;pages->addWidget(m_mailSimpleDisplay);
    auto reading=new QWidget;reading->setObjectName("mailReadingPage");auto right=new QVBoxLayout(reading);right->setContentsMargins(0,0,0,0);right->setSpacing(12);
    toolbar=new QGridLayout;toolbar->setContentsMargins(0,0,0,0);toolbar->setHorizontalSpacing(14);toolbar->setVerticalSpacing(8);right->addLayout(toolbar);
    backButton=new MailStyle::Button("← 返回",true);backButton->setObjectName("mailBack");
    draftActions=new QWidget;auto drafts=new QHBoxLayout(draftActions);drafts->setContentsMargins(0,0,0,0);drafts->setSpacing(10);
    taskButton=new MailStyle::Button("转为事务",true);taskButton->setObjectName("mailToTask");noteButton=new MailStyle::Button("保存纸条",true);noteButton->setObjectName("mailToNote");drafts->addWidget(taskButton);drafts->addWidget(noteButton);
    mailActions=new QWidget;auto actions=new QHBoxLayout(mailActions);actions->setContentsMargins(0,0,0,0);actions->setSpacing(10);
    starButton=new MailStyle::Button("收藏",true);starButton->setObjectName("mailStar");muteButton=new MailStyle::Button("静音发件人",true);muteButton->setObjectName("mailMuteSender");deleteButton=new MailStyle::Button("删除",true);deleteButton->setObjectName("mailReadingDelete");deleteButton->setProperty("danger",true);actions->addWidget(starButton);actions->addWidget(muteButton);actions->addWidget(deleteButton);
    arrangeToolbar();
    auto bodyPage=new QWidget;bodyPage->setObjectName("mailBodyPage");auto bodyLayout=new QVBoxLayout(bodyPage);bodyLayout->setContentsMargins(0,0,0,0);
    m_mailBodyReader=new MailBodyReader;bodyLayout->addWidget(m_mailBodyReader);right->addWidget(bodyPage,1);pages->addWidget(reading);
    syncStatus=new QLabel("就绪");syncStatus->setObjectName("mailSyncStatus");syncStatus->setTextFormat(Qt::PlainText);syncStatus->setFixedHeight(22);syncStatus->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);layout->addWidget(syncStatus);
    connect(MailManager::getInstance(),&MailManager::storageError,this,[this](const QString &e){syncStatus->setText(e);syncStatus->setToolTip(e);});
    connect(backButton,&QPushButton::clicked,this,[this]{
        MailManager::getInstance()->pinBody();pages->setCurrentIndex(0);selected=MailBrief{};m_mailBodyReader->loadMail(QString());m_mailSimpleDisplay->reload();m_mailSimpleDisplay->findChild<QTreeWidget*>("mailRows")->setFocus();
    });
    auto backKey=new QShortcut(QKeySequence(Qt::Key_Escape),reading);backKey->setContext(Qt::WidgetWithChildrenShortcut);connect(backKey,&QShortcut::activated,backButton,&QPushButton::click);
    connect(starButton,&QPushButton::clicked,this,[this]{if(!MailManager::getInstance()->setStar(selected.ownerEmail,selected.uid,!selected.starred))return;selected.starred=!selected.starred;starButton->setText(selected.starred?"取消收藏":"收藏");});
    connect(muteButton,&QPushButton::clicked,this,[this]{
        auto *mgr = MailManager::getInstance();
        const QString pattern = mgr->matchingMutePattern(selected.sender);
        if (!pattern.isEmpty()) {
            auto removePattern = [mgr, pattern] {
                auto patterns = mgr->mutedPatterns();
                patterns.removeAll(pattern);
                mgr->setMutedPatterns(patterns);
            };
            if (!CloudConnection::enabled()) {
                removePattern();
                muteButton->setText(mgr->isMutedSender(selected.sender) ? "取消静音" : "静音发件人");
                return;
            }

            muteButton->setEnabled(false);
            auto finish = [widget = QPointer<MailWidget>(this), mgr](const QString &error) {
                if (!widget)
                    return;
                widget->muteButton->setEnabled(true);
                widget->muteButton->setText(mgr->isMutedSender(widget->selected.sender) ? "取消静音" : "静音发件人");
                const QString message = error.isEmpty() ? QString("静音规则已更新") : "取消静音失败：" + error;
                widget->syncStatus->setText(message);
                widget->syncStatus->setToolTip(message);
            };
            const QString path = "/v1/mail/mutes?pattern=" + QString::fromLatin1(QUrl::toPercentEncoding(pattern));
            auto *cloud = CloudConnection::instance();
            cloud->requestMethod("DELETE", path, {}, [cloud, mgr, removePattern, finish](const QJsonObject &result, const QString &error) {
                if (!error.isEmpty() || !result.value("ok").isBool()) {
                    finish(error.isEmpty() ? QString("删除规则响应无效") : error);
                    return;
                }
                if (result.value("ok").toBool()) {
                    removePattern();
                    finish({});
                    return;
                }

                cloud->requestMethod("GET", "/v1/mail/mutes", {}, [mgr, finish](const QJsonObject &result, const QString &error) {
                    const auto mutes = result.value("mutes");
                    if (!error.isEmpty() || !mutes.isArray()) {
                        finish(error.isEmpty() ? QString("静音规则列表无效") : error);
                        return;
                    }
                    QStringList patterns;
                    for (const auto &mute : mutes.toArray()) {
                        const QString pattern = mute.toObject().value("pattern").toString();
                        if (pattern.trimmed().isEmpty()) {
                            finish("静音规则列表无效");
                            return;
                        }
                        patterns.append(pattern);
                    }
                    mgr->setMutedPatterns(patterns);
                    finish({});
                });
            });
            return;
        }

        QString addr=selected.sender.trimmed().toLower();
        const int lt=addr.lastIndexOf('<'),gt=addr.lastIndexOf('>');
        if(lt>=0&&gt>lt)addr=addr.mid(lt+1,gt-lt-1).trimmed();
        addr.remove('"');
        if(addr.isEmpty())return;
        if (!CloudConnection::enabled()) {
            auto patterns = mgr->mutedPatterns();
            patterns.append(addr);
            mgr->setMutedPatterns(patterns);
            muteButton->setText("取消静音");
            return;
        }

        muteButton->setEnabled(false);
        CloudConnection::instance()->requestMethod(
            "POST", "/v1/mail/mutes", {{"pattern", addr}},
            [widget = QPointer<MailWidget>(this), mgr](const QJsonObject &result, const QString &error) {
                const QString pattern = result.value("pattern").toString();
                QString failure = error;
                if (failure.isEmpty() && pattern.trimmed().isEmpty())
                    failure = "添加规则响应无效";
                if (failure.isEmpty()) {
                    auto patterns = mgr->mutedPatterns();
                    if (!patterns.contains(pattern)) {
                        patterns.append(pattern);
                        mgr->setMutedPatterns(patterns);
                    }
                }

                if (!widget)
                    return;
                widget->muteButton->setEnabled(true);
                widget->muteButton->setText(mgr->isMutedSender(widget->selected.sender) ? "取消静音" : "静音发件人");
                const QString message = failure.isEmpty() ? QString("静音规则已更新") : "添加静音失败：" + failure;
                widget->syncStatus->setText(message);
                widget->syncStatus->setToolTip(message);
            });
    });
    connect(deleteButton,&QPushButton::clicked,this,[this]{if(MailManager::getInstance()->deleteMail(selected.ownerEmail,selected.uid))backButton->click();});
    connect(m_mailSimpleDisplay,&MailSimpleDisplayWidget::refreshRequest,department,[department]{department->mailPolling(true);});
    connect(m_mailSimpleDisplay,&MailSimpleDisplayWidget::historyRequest,department,&MailGetService::mailHistory);
    connect(m_mailSimpleDisplay,&MailSimpleDisplayWidget::restoreRequest,department,&MailGetService::restoreMail);
    connect(department,&MailGetService::restoreFinished,m_mailSimpleDisplay,&MailSimpleDisplayWidget::restoreFinished);
    connect(department,&MailGetService::pollingOver,this,[this]{m_mailSimpleDisplay->enablePollingBtn();});
    connect(department,&MailGetService::status,this,[this](const QString &message){syncStatus->setText(message.isEmpty()?"就绪":QString(message).replace('\n',' '));syncStatus->setToolTip(message);});
    connect(m_mailSimpleDisplay,&MailSimpleDisplayWidget::readRequest,this,[this](const MailAccount &,const MailBrief &brief){
        selected=brief;const bool readOnly=MailManager::getInstance()->isReadOnly(brief.ownerEmail,brief.uid);
        mailActions->setVisible(!readOnly);draftActions->setVisible(!readOnly);
        MailManager::getInstance()->pinBody(brief.ownerEmail,brief.uid);pages->setCurrentIndex(1);starButton->setText(brief.starred?"取消收藏":"收藏");muteButton->setText(MailManager::getInstance()->isMutedSender(brief.sender)?"取消静音":"静音发件人");requestBody();backButton->setFocus();
    });
    connect(department,&MailGetService::newMailBody,this,[this](const QString &address,const QString &id,const QString &body){const bool saved=MailManager::getInstance()->updateMailBody(address,id,body);if(address==selected.ownerEmail&&id==selected.uid&&!saved){temporaryBody=body;temporaryBodyAvailable=true;syncStatus->setText("正文已下载但未缓存；离开后需重新获取。"+MailManager::getInstance()->error());}});
    connect(department,&MailGetService::bodyFailed,this,[this](const QString &address,const QString &id,const QString &message){if(address==selected.ownerEmail&&id==selected.uid)bodyError=message;});
    connect(department,&MailGetService::getBodyOver,this,[this](const QString &address,const QString &id){
        if(address!=selected.ownerEmail||id!=selected.uid)return;
        const auto body=MailManager::getInstance()->getMailBody(address,id);
        if(temporaryBodyAvailable){m_mailBodyReader->loadMail(selected,temporaryBody.isEmpty()?"<p>（此邮件正文为空）</p>":temporaryBody);taskButton->setEnabled(true);noteButton->setEnabled(true);}
        else if(!MailManager::getInstance()->bodyLoaded(address,id))m_mailBodyReader->showError(bodyError.isEmpty()?"未能获取邮件正文。请检查网络和邮箱账号设置。":bodyError);
        else {m_mailBodyReader->loadMail(selected,body.isEmpty()?"<p>（此邮件正文为空）</p>":body);taskButton->setEnabled(true);noteButton->setEnabled(true);}
    });
    connect(m_mailBodyReader,&MailBodyReader::retryRequested,this,&MailWidget::requestBody);
    auto source=[this]{return "来源邮件："+selected.sender+" / "+selected.subject+"\n账号："+selected.ownerEmail+"\n"+m_mailBodyReader->plainText();};
    connect(taskButton,&QPushButton::clicked,this,[this,source]{if(!selected.uid.isEmpty()&&taskButton->isEnabled())emit taskDraft(selected.subject,source());});
    connect(noteButton,&QPushButton::clicked,this,[this,source]{if(!selected.uid.isEmpty()&&noteButton->isEnabled())emit noteDraft(selected.subject,source());});
}
void MailWidget::requestBody(){
    if(selected.uid.isEmpty())return;
    bodyError.clear();temporaryBody.clear();temporaryBodyAvailable=false;taskButton->setEnabled(false);noteButton->setEnabled(false);
    const auto body=MailManager::getInstance()->getMailBody(selected.ownerEmail,selected.uid);m_mailBodyReader->loadMail(selected,body.isEmpty()?"<p>（此邮件正文为空）</p>":body);
    const bool readOnly=MailManager::getInstance()->isReadOnly(selected.ownerEmail,selected.uid);
    if(MailManager::getInstance()->bodyLoaded(selected.ownerEmail,selected.uid)){taskButton->setEnabled(!readOnly);noteButton->setEnabled(!readOnly);return;}
    if(readOnly){m_mailBodyReader->showError("此邮件来自旧账号归档，服务器没有缓存正文，当前仅支持查看列表摘要。");return;}
    const auto account=MailAccountManager::getInstance()->getMailAcc(selected.ownerEmail);
    if(account.address.isEmpty()){m_mailBodyReader->showError("原邮箱账号尚未配置，请先在设置中添加账号。");return;}
    m_mailBodyReader->showLoading();m_mailGetService->mailBody(account,selected.uid);
}
void MailWidget::showUnread(){if(pages->currentIndex()==1)backButton->click();m_mailSimpleDisplay->showUnread();}
void MailWidget::arrangeToolbar(){
    toolbar->removeWidget(backButton);toolbar->removeWidget(draftActions);toolbar->removeWidget(mailActions);
    toolbar->setColumnStretch(1,1);toolbar->addWidget(backButton,0,0,Qt::AlignLeft);
    if(width()<850){toolbar->addWidget(mailActions,0,2,Qt::AlignRight);toolbar->addWidget(draftActions,1,0,1,3,Qt::AlignLeft);}
    else{toolbar->addWidget(draftActions,0,1,Qt::AlignRight);toolbar->addWidget(mailActions,0,2,Qt::AlignRight);}
}
void MailWidget::resizeEvent(QResizeEvent *event){QWidget::resizeEvent(event);arrangeToolbar();}

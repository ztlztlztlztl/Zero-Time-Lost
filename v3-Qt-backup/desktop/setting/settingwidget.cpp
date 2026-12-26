#include "uipalette.h"
#include "pageheader.h"
#include "settingwidget.h"
#include "settinghomepage.h"
#include "settingmailpage.h"
#include "settingdeadlinepage.h"
#include "generalsettings.h"
#include "cloudsettings.h"
#include "settingcontrols.h"
#include "uistyle.h"
#include <QtWidgets>

SettingWidget::SettingWidget(QWidget *parent):QWidget(parent){
    setAttribute(Qt::WA_StyledBackground,true);setObjectName("settingPage");setStyleSheet(UiPalette::style(UiStyle::sheet,UiPalette::Settings));
    setFocusPolicy(Qt::StrongFocus);
    auto layout=new QHBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(0);
    auto nav=new QWidget;nav->setObjectName("settingsSubnav");nav->setFixedWidth(166);
    nav->setStyleSheet("#settingsSubnav { background:#13161b; border-right:1px solid #262c36; }");
    auto navLayout=new QVBoxLayout(nav);navLayout->setContentsMargins(10,16,10,16);navLayout->setSpacing(4);
    auto navTitle=new QLabel("设置");navTitle->setStyleSheet("font-size:15px;font-weight:600;padding:2px 6px 10px;");navLayout->addWidget(navTitle);
    auto search=new QLineEdit;search->setObjectName("settingsSearch");search->setPlaceholderText("搜索设置项…");search->setClearButtonEnabled(true);
    search->setStyleSheet("QLineEdit { padding:7px 11px; border:1px solid #262c36; border-radius:6px; background:#1a1e25; }");navLayout->addWidget(search);
    auto stack=new QStackedWidget;stack->setObjectName("settingsPages");stack->setMinimumWidth(0);
    auto right=new QWidget;right->setMinimumWidth(0);auto rightLayout=new QVBoxLayout(right);rightLayout->setContentsMargins(0,0,0,0);rightLayout->setSpacing(0);
    auto titleBar=new QWidget;auto titleLayout=new QVBoxLayout(titleBar);titleLayout->setContentsMargins(24,0,24,0);
    addPageHeader(titleLayout,QStringLiteral("Home"));auto title=titleBar->findChild<QLabel*>("pageTitle");
    rightLayout->addWidget(titleBar);rightLayout->addWidget(stack,1);
    m_homePage=new SettingHomePage(this);m_mailPage=new SettingMailPage(this);m_deadlinePage=new SettingDeadlinePage;
    const QList<QWidget*> existing{m_homePage,m_mailPage,m_deadlinePage};
    const QStringList names{"Home","Mail","Calendar","Note","云端与服务","本机设置"};
    const QList<QColor> accents{UiPalette::color("#0c7362"),UiPalette::color("#754218"),UiPalette::color("#7f2636"),UiPalette::color("#176a39"),UiPalette::color("#463d73"),UiPalette::color("#463d73")};
    auto buttons=new QButtonGroup(this);buttons->setExclusive(true);
    for(int i=0;i<names.size();++i){
        if(i==0||i==4){auto caption=new QLabel(i==0?"功能模块":"系统与服务");caption->setStyleSheet("color:#8a929e;font-size:11px;padding:10px 8px 5px;");navLayout->addWidget(caption);}
        auto button=new QPushButton(names[i]);button->setObjectName("settingsJump"+QString::number(i));button->setCheckable(true);
        button->setStyleSheet(QString("QPushButton { text-align:left; padding:7px 10px; border:0; border-left:3px solid transparent; border-radius:6px; } QPushButton:hover { background:#20252d; } QPushButton:checked { background:%1; border-left:3px solid %2; color:white; }").arg(accents[i].darker(250).name(),accents[i].name()));
        buttons->addButton(button,i);navLayout->addWidget(button);
        auto scroll=new QScrollArea;scroll->setObjectName("settingsScroll"+QString::number(i));scroll->setWidgetResizable(true);scroll->setMinimumWidth(0);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        auto group=new QWidget;group->setObjectName("settingsGroup"+QString::number(i));SettingControls::applyTheme(group,accents[i]);
        auto section=new QVBoxLayout(group);section->setContentsMargins(28,20,28,32);section->setSpacing(16);section->setSizeConstraint(QLayout::SetMinAndMaxSize);
        if(i!=1 && i!=2 && i!=4){
            auto options=new GeneralSettings(static_cast<GeneralSettings::Section>(i==5?4:i),group);section->addWidget(options);
            connect(options,&GeneralSettings::applied,this,&SettingWidget::generalSettingsChanged);
            connect(options,&GeneralSettings::noteAction,this,&SettingWidget::noteAction);
            connect(options,&GeneralSettings::saveStatus,this,&SettingWidget::saveStatus);
        }
        if(i<3){auto page=existing[i];page->layout()->setSizeConstraint(QLayout::SetMinAndMaxSize);section->addWidget(page);}
        if(i==3)section->addWidget(new SettingDeadlinePage(group,true));
        if(i==4)section->addWidget(new CloudSettings(group));
        section->addStretch();scroll->setWidget(group);stack->addWidget(scroll);
        connect(button,&QPushButton::clicked,this,[stack,title,names,i]{stack->setCurrentIndex(i);title->setText(names[i]);});
    }
    auto noResults=new QLabel("没有匹配的设置");noResults->setObjectName("settingsNoResults");noResults->setWordWrap(true);noResults->setStyleSheet("color:#8a929e;font-size:11px;padding:8px;");noResults->hide();navLayout->addWidget(noResults);
    const QStringList keywords{
        "天气服务 界面动效 常用城市 高德 城市 动效 天气 Key",
        "管理邮件轮询 缓存 收件账号 邮件 邮箱 IMAP 账号 轮询 缓存",
        "提前提醒 常用标签 日历 DDL 企业微信 提醒 标签",
        "常用标签 密库密码 自动上锁 纸条 密码 备份 秘密 标签",
        "个人云服务 连接 设备 云端集成 数据维护 配对 小程序 AppID 备案 证书 企微 DeepSeek AI 简报 同步 云端 迁移 冲突 主页",
        "应用与备份 本机启动 数据目录 备份管理 开机 自启动 目录 托盘 存储 恢复"
    };
    connect(search,&QLineEdit::textChanged,this,[=](const QString &text){
        const auto query=text.trimmed();int first=-1;
        for(int i=0;i<names.size();++i){
            const bool match=query.isEmpty()||names[i].contains(query,Qt::CaseInsensitive)||keywords[i].contains(query,Qt::CaseInsensitive);
            buttons->button(i)->setVisible(match);if(match&&first<0)first=i;
        }
        noResults->setVisible(first<0);
        if(query.isEmpty()||first<0)return;
        buttons->button(first)->click();
        if(first==4){
            QString section="Site";
            if(query.contains("同步")||query.contains("迁移")||query.contains("冲突")||query.contains("维护"))section="Maintenance";
            else if(query.contains("连接")||query.contains("设备")||query.contains("配对")||query.contains("证书"))section="Connection";
            else if(query.contains("小程序")||query.contains("AppID",Qt::CaseInsensitive))section="MiniProgram";
            else if(query.contains("AI",Qt::CaseInsensitive)||query.contains("DeepSeek",Qt::CaseInsensitive)||query.contains("简报"))section="AI";
            else if(query.contains("企微"))section="Wecom";
            auto scroll=qobject_cast<QScrollArea*>(stack->widget(first));
            auto target=scroll->findChild<QWidget*>("cloudSection"+section);
            if(target)scroll->ensureWidgetVisible(target,0,0);
        }
    });
    navLayout->addStretch();auto version=new QLabel("Z.T.L  v"+QCoreApplication::applicationVersion());version->setStyleSheet("color:#8a929e;border-top:1px solid #262c36;padding:12px 8px;");navLayout->addWidget(version);
    layout->addWidget(nav);layout->addWidget(right,1);buttons->button(0)->click();
}
void SettingWidget::resetUI(){m_homePage->resetUI();m_mailPage->resetUI();m_deadlinePage->resetUI();}
void SettingWidget::setSecretInitialized(bool initialized){
    findChild<QPushButton*>("secretPasswordAction")->setText(initialized?"修改密码":"初始化");
}
void SettingWidget::showEvent(QShowEvent *event){
    QWidget::showEvent(event);
    if (auto cloud = findChild<CloudSettings *>()) cloud->refreshConfig();
    for(auto list:findChildren<QListWidget*>()){list->setCurrentRow(-1);list->clearSelection();}
    setFocus(Qt::OtherFocusReason);
}

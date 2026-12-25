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
        if(i!=1 && i!=4){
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
    navLayout->addStretch();auto version=new QLabel("Z.T.L  v"+QCoreApplication::applicationVersion());version->setStyleSheet("color:#8a929e;border-top:1px solid #262c36;padding:12px 8px;");navLayout->addWidget(version);
    layout->addWidget(nav);layout->addWidget(right,1);buttons->button(0)->click();
}
void SettingWidget::resetUI(){m_homePage->resetUI();m_mailPage->resetUI();m_deadlinePage->resetUI();}
void SettingWidget::setSecretInitialized(bool initialized){
    findChild<QPushButton*>("secretPasswordAction")->setText(initialized?"修改密码":"初始化");
}
void SettingWidget::showEvent(QShowEvent *event){
    QWidget::showEvent(event);
    for(auto list:findChildren<QListWidget*>()){list->setCurrentRow(-1);list->clearSelection();}
    setFocus(Qt::OtherFocusReason);
}

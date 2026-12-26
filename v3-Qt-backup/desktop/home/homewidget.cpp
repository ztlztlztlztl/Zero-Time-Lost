#include "uipalette.h"
#include "homewidget.h"
#include "homebackgroundshader.h"
#include "homeinfowidget.h"
#include "homedepartment.h"
#include <QtWidgets>

HomeWidget::HomeWidget(HomeDepartment *department,QWidget *parent):QWidget(parent){
    setObjectName("homePage");setFocusPolicy(Qt::StrongFocus);setAttribute(Qt::WA_StyledBackground);setStyleSheet(UiPalette::style("QWidget#homePage {background:#101216;} QLabel {background:transparent;font-family:'Microsoft YaHei UI';color:#8c939d;}"));
    auto grid=new QGridLayout(this);grid->setContentsMargins(0,0,0,0);grid->setSpacing(0);
    background=new HomeBackgroundShader(this);grid->addWidget(background,0,0);
    auto overlay=new QWidget;overlay->setObjectName("homeOverlay");overlay->setStyleSheet("QWidget#homeOverlay, QWidget#homeOverlay QWidget {background:transparent;}");
    auto layout=new QVBoxLayout(overlay);layout->setContentsMargins(40,24,40,28);layout->setSpacing(0);
    layout->addStretch(1);info=new HomeInfoWidget;layout->addWidget(info);layout->addStretch(6);
    auto footer=new QHBoxLayout;footer->setSpacing(36);
    auto weatherGroup=new QWidget;weatherGroup->setObjectName("homeWeatherGroup");weatherGroup->setStyleSheet(UiPalette::style("QWidget#homeWeatherGroup { background:rgba(21,25,31,.64); border:1px solid rgba(255,255,255,.08); border-radius:99px; } QLabel { background:transparent; }"));auto weatherLayout=new QVBoxLayout(weatherGroup);weatherLayout->setContentsMargins(14,7,14,7);weatherLayout->setSpacing(3);
    location=new QLabel("天气");location->setObjectName("homeLocation");location->setStyleSheet(UiPalette::style("font-size:12px;font-weight:600;color:#b9d8f2;"));location->setTextFormat(Qt::PlainText);weatherLayout->addWidget(location);
    auto conditions=new QHBoxLayout;conditions->setContentsMargins(0,0,0,0);conditions->setSpacing(8);
    temperature=new QLabel;temperature->setObjectName("homeTemperature");temperature->setStyleSheet(UiPalette::style("color:#b3bac3;font:22px 'Segoe UI';"));
    weather=new QLabel("正在获取天气");weather->setObjectName("homeWeather");weather->setTextFormat(Qt::PlainText);weather->setStyleSheet(UiPalette::style("font-size:13px;"));weather->setWordWrap(true);
    conditions->addWidget(temperature);conditions->addWidget(weather,1);weatherLayout->addLayout(conditions);
    summary=new QLabel("正在读取待办…");summary->setObjectName("homeSummary");summary->setStyleSheet(UiPalette::style("font-size:12px;"));summary->setAlignment(Qt::AlignRight|Qt::AlignBottom);summary->setWordWrap(true);summary->setMinimumWidth(0);
    summary->setTextFormat(Qt::RichText);summary->setOpenExternalLinks(false);summary->setTextInteractionFlags(Qt::LinksAccessibleByMouse|Qt::LinksAccessibleByKeyboard);
    footer->addWidget(weatherGroup,1,Qt::AlignBottom);footer->addStretch();footer->addWidget(summary,2,Qt::AlignBottom);layout->addLayout(footer);grid->addWidget(overlay,0,0);
    connect(department,&HomeDepartment::weatherUpdated,this,&HomeWidget::updateWeather);
    connect(department,&HomeDepartment::sceneWeatherUpdated,background,&HomeBackgroundShader::setWeather);
    connect(department,&HomeDepartment::sceneWindUpdated,background,&HomeBackgroundShader::setWind);
    connect(info,&HomeInfoWidget::localTimeChanged,background,&HomeBackgroundShader::setLocalTime);
    info->installEventFilter(this);background->setLocalTime(QTime::currentTime());
    connect(background,&HomeBackgroundShader::flowTimeChanged,info,&HomeInfoWidget::setFlowTime);
    connect(info,&HomeInfoWidget::itemRequested,this,&HomeWidget::calendarItemRequested);
    connect(info,&HomeInfoWidget::dayChanged,this,&HomeWidget::summaryRefreshRequested);
    connect(summary,&QLabel::linkHovered,this,[this](const QString &link){if(hoveredLink!=link){hoveredLink=link;updateSummaryText();}});
    connect(summary,&QLabel::linkActivated,this,[this](const QString &link){if(link=="mail")emit mailRequested();else emit ddlRequested(link=="tomorrow"?summaryDate.addDays(1):summaryDate);});
}
void HomeWidget::setSummary(const QDate &date,int today,int tomorrow,int overdue,qint64 unread,bool available){
    summaryDate=date;todayCount=today;tomorrowCount=tomorrow;overdueCount=overdue;unreadCount=unread;summaryAvailable=available&&unread>=0;updateSummaryText();
}
void HomeWidget::updateSummaryText(){
    auto link=[&](const QString &key,const QString &text,const QString &color){
        return QString("<a href='%1' style='color:%2;text-decoration:%3;'>%4</a>")
            .arg(key,color,hoveredLink==key?"underline":"none",text.toHtmlEscaped());
    };
    const auto pill=[&](const QString &dot,const QString &body){
        return QString(R"(<span style="background:rgba(21,25,31,.64);border:1px solid rgba(255,255,255,.08);border-radius:99px;padding:7px 14px;">%1 %2</span>)").arg(dot,body);
    };
    QString text;
    if(!summaryAvailable) text="待办统计暂不可用";
    else {
        if(todayCount>0) text += pill(R"(<span style="color:#dc87aa;">●</span>)",link("today",QString("今日 %1").arg(todayCount),"#dc87aa"));
        if(overdueCount>0) { if(!text.isEmpty()) text += "&nbsp;"; text += pill(R"(<span style="color:#dc87aa;">●</span>)",link("today",QString("逾期 %1").arg(overdueCount),"#dc87aa")); }
        if(unreadCount>0) { if(!text.isEmpty()) text += "&nbsp;"; text += pill(R"(<span style="color:#dfa96e;">●</span>)",link("mail",QString("未读 %1").arg(unreadCount),"#dfa96e")); }
        if(text.isEmpty()) {
            if(tomorrowCount>0) text=link("tomorrow",QString("今天的事都干完了，明天尚有 %1 个 DDL").arg(tomorrowCount),UiPalette::Muted.name());
            else text=link("today","最近的事都干完了",UiPalette::Muted.name());
        }
    }
    summary->setText(text);
    summary->setToolTip("DDL 统计今天截止且未完成的事务，排除暂停项；邮件统计本地未读且未删除的邮件。\n最近指今天和明天；逾期提示统计日程中保留的往日单次事务。点击文字进入对应页面。");
}
void HomeWidget::updateWeather(const QString &name,const QString &value,const QString &description){
    location->setText(name.isEmpty()||name=="无"?"天气":name);const bool unavailable=value=="--"||value.isEmpty();
    temperature->setText(unavailable?QString():value+"°");temperature->setVisible(!unavailable);weather->setText(description.isEmpty()?"天气暂不可用":description);
    location->setToolTip(description);weather->setToolTip(description);
}
void HomeWidget::showEvent(QShowEvent *event){QWidget::showEvent(event);setFocus(Qt::OtherFocusReason);info->refreshDateTime();emit summaryRefreshRequested();}
bool HomeWidget::eventFilter(QObject *object,QEvent *event){
    if(object==info&&(event->type()==QEvent::Move||event->type()==QEvent::Resize))
        background->setTextBounds(QRectF(background->mapFromGlobal(info->mapToGlobal(QPoint())),info->size()));
    return QWidget::eventFilter(object,event);
}

void HomeWidget::setCalendarContext(const QStringList &labels,const QStringList &intervals){info->setCalendarContext(labels,intervals);}

void HomeWidget::setCalendarItems(const QList<TaskOccurrence> &items){info->setCalendarItems(items);}

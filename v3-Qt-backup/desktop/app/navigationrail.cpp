#include "navigationrail.h"
#include "cloudconnection.h"
#include "uimotion.h"
#include "uipalette.h"
#include <QtWidgets>
#include <cmath>

namespace {
class RailBrand : public QLabel {
  public:
    qreal expanded = 1;
    explicit RailBrand(QWidget *parent) : QLabel(parent) {
        setAccessibleName("Z.T.L");
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF card = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
        QPainterPath clip;
        clip.addRoundedRect(card, 10, 10);
        p.setClipPath(clip);
        QLinearGradient background(card.topLeft(), card.bottomRight());
        background.setColorAt(0, QColor(98, 172, 230, 15));
        background.setColorAt(.55, QColor(148, 136, 220, 13));
        background.setColorAt(1, QColor(223, 169, 110, 10));
        p.setBrush(background);
        p.setPen(QColor(255, 255, 255, 13));
        p.drawRoundedRect(card, 10, 10);

        const QRectF emblem(9 - expanded, 8, 30, 30);
        p.setPen(Qt::NoPen);
        for (int spread = 6; spread > 0; --spread) {
            p.setBrush(QColor(0, 0, 0, 5));
            p.drawRoundedRect(emblem.translated(0, 4).adjusted(-spread, -spread, spread, spread),
                              8 + spread, 8 + spread);
        }
        p.setBrush(QColor("#171b23"));
        p.setPen(QColor(255, 255, 255, 26));
        p.drawRoundedRect(emblem.adjusted(.5, .5, -.5, -.5), 8, 8);
        p.setPen(QColor(255, 255, 255, 13));
        p.drawLine(emblem.topLeft() + QPointF(8, 1.5), emblem.topRight() + QPointF(-8, 1.5));

        p.save();
        p.translate(emblem.topLeft() + QPointF(6, 6));
        p.scale(.75, .75);
        QLinearGradient logo(0, 0, 24, 24);
        logo.setColorAt(0, QColor("#62ace6"));
        logo.setColorAt(.35, QColor("#5db8a6"));
        logo.setColorAt(.7, QColor("#dc87aa"));
        logo.setColorAt(1, QColor("#dfa96e"));
        QPainterPath z;
        z.moveTo(5, 6.5); z.lineTo(18.5, 6.5); z.lineTo(5.5, 17.5); z.lineTo(19, 17.5);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QBrush(logo), 2.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(z);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#62ace6")); p.drawEllipse(QPointF(18.5, 6.5), 1.4, 1.4);
        p.setBrush(QColor("#dfa96e")); p.drawEllipse(QPointF(5.5, 17.5), 1.4, 1.4);
        p.restore();
        if (expanded <= 0) return;
        p.setOpacity(expanded);

        // Reserve the existing toggle's full hit area at the right of the card.
        const QRectF title(47, 8, qMax(0, width() - 83), 19);
        auto nameFont = font();
        nameFont.setPixelSize(15);
        nameFont.setWeight(QFont::Bold);
        nameFont.setLetterSpacing(QFont::AbsoluteSpacing, 1.6);
        p.setFont(nameFont);
        p.setPen(QColor("#edf0f5"));
        p.drawText(title, Qt::AlignLeft | Qt::AlignVCenter, "Z.T.L");
        auto versionFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        versionFont.setPixelSize(10);
        p.setFont(versionFont);
        p.setPen(QColor("#636c7a"));
        const QString version = QCoreApplication::applicationVersion();
        p.drawText(QRectF(47, 28, title.width(), 13), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(versionFont).elidedText(version, Qt::ElideRight, qFloor(title.width())));

        const QColor spectrum[] = {QColor("#62ace6"), QColor("#dfa96e"), QColor("#dc87aa"),
                                   QColor("#92c47b"), QColor("#5db8a6"), QColor("#9488dc")};
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 6; ++i) {
            auto color = spectrum[i];
            color.setAlphaF(.78);
            p.setBrush(color);
            p.drawEllipse(QRectF(8 + i * 9, 48, 5, 5));
        }
        p.save();
        p.translate(8, 60);
        p.scale((width() - 16) / 168.0, 10.0 / 12.0);
        QLinearGradient waveInk(0, 0, 168, 0);
        waveInk.setColorAt(0, spectrum[0]); waveInk.setColorAt(.22, spectrum[4]);
        waveInk.setColorAt(.44, spectrum[3]); waveInk.setColorAt(.66, spectrum[1]);
        waveInk.setColorAt(.84, spectrum[2]); waveInk.setColorAt(1, spectrum[5]);
        QPainterPath wave;
        wave.moveTo(2, 8); wave.cubicTo(28, 2, 56, 2, 84, 6); wave.cubicTo(112, 10, 140, 10, 166, 4);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QBrush(waveInk), 1.8, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(wave);
        p.restore();
    }
};
void drawNavIcon(QPainter &p, int index, const QRectF &bounds) {
    p.save(); p.translate(bounds.topLeft());
    const qreal scale = bounds.width()/24.; p.scale(scale,scale);
    p.setBrush(Qt::NoBrush);
    switch (index) {
    case 0: {
        QPainterPath wave; wave.moveTo(2,10);wave.cubicTo(7,3,12,18,22,8);
        p.drawPath(wave);wave=QPainterPath();wave.moveTo(2,16);wave.cubicTo(9,9,14,23,22,14);p.drawPath(wave);break;
    }
    case 1: p.drawRoundedRect(QRectF(2,5,20,15),3,3);p.drawPolyline(QPolygonF{QPointF(3,7),QPointF(12,13),QPointF(21,7)});break;
    case 2: p.drawRoundedRect(QRectF(3,5,18,17),3,3);p.drawLine(3,10,21,10);p.drawLine(8,2,8,7);p.drawLine(16,2,16,7);p.drawLine(8,15,11,15);p.drawLine(14,15,17,15);break;
    case 3: {QPainterPath page;page.moveTo(5,3);page.lineTo(15,3);page.lineTo(20,8);page.lineTo(20,21);page.lineTo(5,21);page.closeSubpath();p.drawPath(page);p.drawLine(9,12,16,12);p.drawLine(9,16,14,16);break;}
    case 4: p.drawRoundedRect(QRectF(3,4,18,13),3,3);p.drawLine(8,17,6,21);p.drawLine(6,21,12,17);p.drawLine(7,9,17,9);p.drawLine(7,13,13,13);break;
    case 5: p.drawEllipse(QRectF(5,5,14,14));p.drawEllipse(QRectF(9,9,6,6));for(int i=0;i<8;++i){p.save();p.translate(12,12);p.rotate(i*45);p.drawLine(0,-10,0,-8);p.restore();}break;
    default: p.drawRoundedRect(QRectF(5,10,14,11),2,2);p.drawArc(QRectF(8,2,8,14),0,180*16);break;
    }
    p.restore();
}
class NavButton : public QAbstractButton {
  public:
    int index;
    int count = 0;
    qreal expanded = 1;
    bool active = false, compact = false;
    NavButton(int index, const QString &name, QWidget *parent) : QAbstractButton(parent), index(index) {
        setText(name);setAccessibleName(name);setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);setFixedHeight(38);
    }
  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(underMouse()&&!active){p.setPen(Qt::NoPen);p.setBrush(QColor(255,255,255,10));p.drawRoundedRect(rect(),8,8);}
        auto ink=UiPalette::pageAccent(index);ink.setAlpha(active||underMouse()?255:190);
        p.setPen(QPen(ink,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        const QRectF icon(15-4*expanded,10,18,18);
        drawNavIcon(p,index,icon);
        const auto accent=UiPalette::pageAccent(index);
        qreal badgeWidth=0;
        QFont badgeFont=QFontDatabase::systemFont(QFontDatabase::FixedFont);
        badgeFont.setPointSizeF(10.5*72.0/96.0);
        if(count>0&&!compact)badgeWidth=qMax(18,QFontMetrics(badgeFont).horizontalAdvance(QString::number(count))+12);
        if(expanded>0){
            p.save();p.setOpacity(expanded);
            auto f=font();f.setPointSizeF(13.5*72.0/96.0);f.setWeight(QFont::Medium);p.setFont(f);
            p.setPen(active||underMouse()?UiPalette::Text:QColor("#9ba3b0"));
            const QRect label(40,0,qMax(0,width()-51-int(badgeWidth)-(badgeWidth>0?8:0)),height());
            p.drawText(label,Qt::AlignVCenter|Qt::AlignLeft,QFontMetrics(f).elidedText(text(),Qt::ElideRight,label.width()));
            if(badgeWidth>0&&width()-11-badgeWidth>icon.right()+11){
                const QRectF badge(width()-11-badgeWidth,(height()-17)/2.0,badgeWidth,17);
                p.setPen(Qt::NoPen);p.setBrush(UiPalette::tint(accent));p.drawRoundedRect(badge,8.5,8.5);
                p.setFont(badgeFont);p.setPen(accent);p.drawText(badge,Qt::AlignCenter,QString::number(count));
            }
            p.restore();
        }
        if(count>0&&compact){p.setPen(Qt::NoPen);p.setBrush(accent);p.drawEllipse(QPointF(icon.right()+2,icon.top()-1),3.5,3.5);}
        if(hasFocus()){p.setPen(QPen(ink,1));p.setBrush(Qt::NoBrush);p.drawRoundedRect(rect().adjusted(2,2,-3,-3),5,5);}
    }
    void enterEvent(QEnterEvent *event) override {QAbstractButton::enterEvent(event);update();}
    void leaveEvent(QEvent *event) override {QAbstractButton::leaveEvent(event);update();}
};
class RailToggleButton : public QAbstractButton {
  public:
    bool compact = false;
    explicit RailToggleButton(QWidget *parent) : QAbstractButton(parent) {
        setObjectName("navToggle");
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setFixedSize(30, 30);
        setToolTip("收起侧边栏");
        setAccessibleName("切换侧边栏");
    }
  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (underMouse()) {
            p.setPen(Qt::NoPen);
            p.setBrush(UiPalette::Surface);
            p.drawRoundedRect(rect(), 6, 6);
        }
        p.setPen(QPen(underMouse() || hasFocus() ? UiPalette::Text : UiPalette::Muted, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const qreal cy = height() / 2.0, cx = width() / 2.0;
        const qreal dir = compact ? 1.0 : -1.0;
        for (qreal offset : {-3.5, 2.0}) {
            const qreal x = cx + offset;
            p.drawLine(QPointF(x - dir * 3.0, cy - 4.0), QPointF(x + dir * 1.5, cy));
            p.drawLine(QPointF(x + dir * 1.5, cy), QPointF(x - dir * 3.0, cy + 4.0));
        }
        if (hasFocus()) {
            p.setPen(QPen(UiPalette::Home, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(rect().adjusted(1, 1, -2, -2), 5, 5);
        }
    }
    void enterEvent(QEnterEvent *event) override { QAbstractButton::enterEvent(event); update(); }
    void leaveEvent(QEvent *event) override { QAbstractButton::leaveEvent(event); update(); }
};
}
NavigationRail::NavigationRail(QWidget *parent):QWidget(parent) {
    setObjectName("navigationRail");setFixedWidth(204);setAttribute(Qt::WA_StyledBackground,false);
    brand=new RailBrand(this);brand->setObjectName("navigationBrand");
    toggleButton=new RailToggleButton(this);
    connect(toggleButton,&QAbstractButton::clicked,this,[this]{setCompact(!compact);emit compactToggled(compact);});
    const QStringList names{"Home","Mail","Calendar","Note","Chat","设置"};
    const QStringList shortcuts{"Alt+H","Alt+M","Alt+C","Alt+N","Alt+A","Alt+S"};
    for(int i=0;i<names.size();++i){
        auto button=new NavButton(i,names[i],this);button->setObjectName("nav"+QString::number(i));
        button->setToolTip(names[i]+"  "+shortcuts[i]);buttons.append(button);
        connect(button,&QAbstractButton::clicked,this,[this,i]{emit pageRequested(i);});
    }
    cloud=new QLabel(this);cloud->setObjectName("navigationCloudStatus");cloud->setTextFormat(Qt::PlainText);
    cloud->setStyleSheet("background:transparent;color:#A0A4AD;font-size:12px;");
    QEasingCurve easing(QEasingCurve::BezierSpline);
    easing.addCubicBezierSegment(QPointF(.2,.8),QPointF(.2,1),QPointF(1,1));
    motion.setDuration(200);motion.setEasingCurve(easing);
    connect(&motion,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){selectionY=v.toReal();update();});
    widthMotion.setDuration(200);widthMotion.setEasingCurve(easing);
    connect(&widthMotion,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){setFixedWidth(v.toInt());});
    connect(CloudConnection::instance(),&CloudConnection::settingsChanged,this,[this]{
        cloudState=CloudState::Waiting;
        cloudMessage.clear();
        setCloudStatus();
    });
    connect(CloudConnection::instance(),&CloudConnection::status,this,&NavigationRail::setCloudStatus);
    qApp->installEventFilter(this);setCloudStatus();arrange();setCurrent(0);
}
void NavigationRail::arrange() {
    const qreal expanded=qBound(0.0,(width()-64)/140.0,1.0);
    const int inset=qRound(8+2*expanded);
    brand->setGeometry(inset,16,width()-2*inset,76);
    static_cast<RailBrand*>(brand)->expanded=expanded;
    brand->update();
    const qreal toggleRise=qBound(0.0,(expanded-.4)/.6,1.0);
    toggleButton->setGeometry(qRound(17+145*expanded),qRound(60-33*toggleRise),30,30);
    for(int i=0;i<buttons.size();++i){
        auto *button=static_cast<NavButton*>(buttons[i]);
        button->setGeometry(inset,i==5?qMax(332,height()-106):108+i*42,width()-2*inset,38);
        button->expanded=expanded;
        button->update();
    }
    cloud->setGeometry(compact?8:46,qMax(376,height()-52),width()-(compact?16:56),26);
    if(motion.state()!=QAbstractAnimation::Running)settle();
}
void NavigationRail::settle(){motion.stop();if(buttons.isEmpty())return;selectionY=buttons[current]->y();update();}
void NavigationRail::settleWidth(){widthMotion.stop();setFixedWidth(compact?64:204);arrange();}
void NavigationRail::setCurrent(int page) {
    if(page<0||page>=buttons.size())return;
    current=page;
    for(int i=0;i<buttons.size();++i){auto button=static_cast<NavButton*>(buttons[i]);button->active=i==current;button->update();}
    motion.stop();
    if(UiMotion::enabled()&&isVisible()){motion.setStartValue(selectionY);motion.setEndValue(qreal(buttons[current]->y()));motion.start();}
    else settle();
}
void NavigationRail::setCompact(bool value) {
    if(compact==value)return;
    widthMotion.stop();
    compact=value;
    for(auto item:buttons)static_cast<NavButton*>(item)->compact=compact;
    auto *toggle=static_cast<RailToggleButton*>(toggleButton);
    toggle->compact=compact;
    toggle->setToolTip(compact?"展开侧边栏":"收起侧边栏");
    toggle->update();
    arrange();setCloudStatus();
    if(UiMotion::enabled()&&isVisible()){
        widthMotion.setStartValue(width());widthMotion.setEndValue(compact?64:204);widthMotion.start();
    }else settleWidth();
}
void NavigationRail::setSummaryCounts(int unread,int pending) {
    const int counts[]={qMax(0,unread),qMax(0,pending)};
    for(int i=0;i<2;++i){
        auto *button=static_cast<NavButton*>(buttons[i+1]);
        if(button->count==counts[i])continue;
        button->count=counts[i];
        button->setAccessibleDescription(counts[i]>0?QString::number(counts[i]):QString());
        button->update();
    }
}
void NavigationRail::setCloudStatus(const QString &message) {
    if(!CloudConnection::enabled()){
        cloudState=CloudState::Disabled;
        cloudMessage.clear();
    }else{
        if(cloudState==CloudState::Disabled)cloudState=CloudState::Waiting;
        if(message.startsWith("云端同步完成")||message.startsWith("同步正常")){
            cloudState=CloudState::Healthy;
            cloudMessage=message;
        }else if(message.startsWith("有 ")&&message.contains("项同步冲突")){
            cloudState=CloudState::Conflict;
            cloudMessage=message;
        }else if(message.contains("失败")||message.contains("暂停")||message.contains("异常")||
                 message.contains("错误")||message.contains("无法")){
            cloudState=CloudState::Error;
            cloudMessage=message;
        }
    }
    QString text;
    switch(cloudState){
    case CloudState::Disabled:text="云端停用";break;
    case CloudState::Waiting:text="等待同步";break;
    case CloudState::Healthy:text="同步正常";break;
    case CloudState::Conflict:text="待处理冲突";break;
    case CloudState::Error:text="同步异常";break;
    }
    const auto color=cloudState==CloudState::Error||cloudState==CloudState::Conflict?UiPalette::Danger:UiPalette::Muted;
    cloud->setStyleSheet(QString("background:transparent;color:%1;font-size:12px;").arg(color.name()));
    cloud->setText(compact?QString():text);
    cloud->setAccessibleName(text);
    cloud->setToolTip(cloudMessage.isEmpty()?text:cloudMessage);
    update();
}
void NavigationRail::paintEvent(QPaintEvent *) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(),QColor("#111318"));
    // Stationary, low-contrast flecks: no texture allocation or timer in work pages.
    p.setPen(QColor(180,180,190,7));for(int y=8;y<height();y+=19)for(int x=5;x<width()-2;x+=23)p.drawPoint(x+(y%5),y);
    p.setPen(UiPalette::Line);p.drawLine(width()-1,0,width()-1,height());
    const qreal expanded=qBound(0.0,(width()-64)/140.0,1.0);
    const int inset=qRound(8+2*expanded);
    p.drawLine(inset,buttons[5]->y()-10,width()-inset,buttons[5]->y()-10);
    const QColor syncColor=cloudState==CloudState::Healthy?QColor("#7bc482"):
        cloudState==CloudState::Error||cloudState==CloudState::Conflict?UiPalette::Danger:
        cloudState==CloudState::Waiting?QColor("#dfa96e"):UiPalette::Muted;
    const QPointF syncDot(32-expanded,cloud->y()+13);
    p.setPen(Qt::NoPen);
    if(cloudState==CloudState::Healthy){
        for(int radius=6;radius>3;--radius){auto glow=syncColor;glow.setAlpha(18);p.setBrush(glow);p.drawEllipse(syncDot,radius,radius);}
    }
    p.setBrush(syncColor);p.drawEllipse(syncDot,3.5,3.5);
    const auto accent=UiPalette::pageAccent(current);
    p.setBrush(UiPalette::tint(accent));p.drawRoundedRect(QRectF(inset,selectionY,width()-2*inset,38),8,8);
    p.setBrush(accent);p.drawRoundedRect(QRectF(inset,selectionY+7,3,24),1.5,1.5);
}
void NavigationRail::resizeEvent(QResizeEvent *event){QWidget::resizeEvent(event);arrange();}
void NavigationRail::hideEvent(QHideEvent *event){settle();settleWidth();QWidget::hideEvent(event);}
bool NavigationRail::eventFilter(QObject *object,QEvent *event){
    if(object==qApp&&event->type()==QEvent::DynamicPropertyChange&&static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName()=="ztlAnimation"&&!UiMotion::enabled()){settle();settleWidth();}
    return QWidget::eventFilter(object,event);
}

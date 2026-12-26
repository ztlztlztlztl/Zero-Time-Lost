#include "uipalette.h"
#include "notecard.h"
#include "notestyle.h"
#include "settingcontrols.h"
#include <QDateTime>
#include <QTextBoundaryFinder>

namespace {
// Plain text summaries wrap to a fixed number of lines and elide the last one.
class SummaryLabel:public QLabel {
public:
    enum TextStyle { Summary, Monospace };
    SummaryLabel(int lines,int pixels,const QColor &color,TextStyle textStyle=Summary):lines(lines),textStyle(textStyle){
        const QStringList families=textStyle==Monospace
            ? QStringList{"Cascadia Code","JetBrains Mono","Consolas","monospace"}
            : QStringList{"DengXian"};
        QFont face;
        face.setFamilies(families);
        if(textStyle==Monospace)face.setStyleHint(QFont::Monospace);
        face.setPixelSize(pixels);
        setFont(face);
        setStyleSheet(QString("color:%1;background:transparent;font-size:%2px;font-family:'%3';")
            .arg(color.name()).arg(pixels).arg(families.join("','")));
        setTextFormat(Qt::PlainText);setAttribute(Qt::WA_TransparentForMouseEvents);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        setFixedHeight(QFontMetrics(face).lineSpacing()*lines);
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);painter.setPen(palette().color(QPalette::WindowText));
        if(textStyle==Monospace){
            auto target=textForLayout();
            target.replace(QChar::LineSeparator,' ').replace(QChar::ParagraphSeparator,' ').replace('\r',' ');
            const auto visible=fontMetrics().elidedText(target,Qt::ElideRight,width());
            painter.drawText(rect(),Qt::AlignLeft|Qt::AlignVCenter|Qt::TextSingleLine,visible);
            return;
        }
        QTextLayout text(textForLayout(),font());QTextOption option;option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);text.setTextOption(option);
        text.beginLayout();
        for(int i=0;i<lines;++i){
            auto line=text.createLine();if(!line.isValid())break;line.setLineWidth(width());
            const qreal y=i*fontMetrics().lineSpacing();
            if(i==lines-1&&line.textStart()+line.textLength()<text.text().size()){
                auto tail=text.text().mid(line.textStart());const int newline=tail.indexOf(QChar::LineSeparator);
                if(newline>=0)tail=tail.left(newline)+QChar(0x2026);
                painter.drawText(QPointF(0,y+fontMetrics().ascent()),fontMetrics().elidedText(tail,Qt::ElideRight,width()));
            }else line.draw(&painter,QPointF(0,y));
        }
        text.endLayout();
    }
private:
    QString textForLayout() const {auto value=QLabel::text();return value.replace('\n',QChar::LineSeparator);}
    int lines;
    TextStyle textStyle;
};
class LockMark:public QWidget {
public:
    LockMark(){setObjectName("noteLockMark");setFixedSize(18,21);setToolTip("正文已加密，双击验证后查看");}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);painter.setRenderHint(QPainter::Antialiasing);painter.setPen(QPen(UiPalette::color("#678573"),1.4));
        painter.drawRoundedRect(QRectF(3,9,12,10),2,2);painter.drawArc(QRectF(5,2,8,13),0,180*16);painter.drawLine(QPointF(9,13),QPointF(9,16));
    }
};
class BookmarkIconButton:public QPushButton {
public:
    enum IconKind { Edit, Locate };
    explicit BookmarkIconButton(IconKind kind,QWidget *parent=nullptr):QPushButton(parent),kind(kind){
        setFixedSize(28,28);setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);
        setFlat(true);setStyleSheet("QPushButton { background:transparent; border:0; padding:0; }");
    }
protected:
    void keyPressEvent(QKeyEvent *event) override {
        if(event->key()==Qt::Key_Return||event->key()==Qt::Key_Enter){
            event->accept();
            click();
            return;
        }
        QPushButton::keyPressEvent(event);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool hot=underMouse()||hasFocus();
        if(hot){
            p.setPen(Qt::NoPen);p.setBrush(QColor(100,233,162,36));
            p.drawRoundedRect(rect().adjusted(1,1,-1,-1),6,6);
        }
        p.setPen(QPen(hot?UiPalette::color("#64e9a2"):UiPalette::color("#92a49b"),1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        if(kind==Edit){
            QPolygonF body{QPointF(17.5,6.5),QPointF(21.5,10.5),QPointF(11.5,20.5),QPointF(7.0,21.0),QPointF(7.5,16.5)};
            p.drawPolygon(body);
            p.drawLine(QPointF(15.2,8.8),QPointF(19.2,12.8));
        }else{
            p.drawEllipse(QRectF(7,7,14,14));
            p.drawLine(QPointF(14,4.5),QPointF(14,8.5));p.drawLine(QPointF(14,19.5),QPointF(14,23.5));
            p.drawLine(QPointF(4.5,14),QPointF(8.5,14));p.drawLine(QPointF(19.5,14),QPointF(23.5,14));
        }
        if(hasFocus()){p.setPen(QPen(UiPalette::color("#64e9a2"),1));p.drawRoundedRect(rect().adjusted(1,1,-2,-2),6,6);}
    }
private:
    IconKind kind;
};
}

NoteFields::NoteFields(const QJsonObject &e,QWidget *parent):QWidget(parent),original(e){
    setObjectName("noteFields");
    auto layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(8);
    auto label=[&](const QString &text){auto caption=new QLabel(text);caption->setProperty("noteRole","field");layout->addWidget(caption);};
    auto pending=[this]{if(property("remotelyDeleted").toBool())return;setError({});status->setText(explicitSave?"尚未保存":"等待保存…");if(!explicitSave)autosave.start();};
    autosave.setSingleShot(true);autosave.setInterval(500);
    connect(&autosave,&QTimer::timeout,this,[this]{if(explicitSave)return;status->setText("保存中…");emit saveRequested();});
    label("标题");title=new QLineEdit(e["title"].toString());title->setObjectName("noteTitle");title->setFixedHeight(36);title->setPlaceholderText("输入标题");layout->addWidget(title);title->installEventFilter(this);
    if(e["kind"].toInt()==1){
        label("目标");targetType=new NoWheelComboBox;targetType->setObjectName("noteTargetType");targetType->addItem("网站","website");targetType->addItem("文件","file");targetType->addItem("文件夹","folder");
        targetType->setCurrentIndex(qMax(0,targetType->findData(e["targetType"].toString())));layout->addWidget(targetType);
        auto row=new QHBoxLayout;target=new QLineEdit(e["target"].toString());target->setObjectName("noteTarget");target->installEventFilter(this);
        auto browse=new NoteStyle::Button("选择…",true);browse->setObjectName("noteBrowse");row->addWidget(target,1);row->addWidget(browse);layout->addLayout(row);
        auto browserLabel=new QLabel("浏览器");layout->addWidget(browserLabel);browser=new NoWheelComboBox;browser->setObjectName("noteBrowser");browser->addItem("默认浏览器","default");browser->addItem("Edge","edge");browser->addItem("Chrome","chrome");browser->setCurrentIndex(qMax(0,browser->findData(e["browser"].toString("default"))));layout->addWidget(browser);connect(browser,&QComboBox::currentIndexChanged,this,pending);
        auto mode=[this,browse,browserLabel]{bool website=targetType->currentData()=="website";target->setReadOnly(!website);target->setPlaceholderText(website?"https://example.edu":"请选择本地目标");browse->setVisible(!website);browser->setVisible(website);browserLabel->setVisible(website);};
        connect(targetType,&QComboBox::currentIndexChanged,this,[mode,pending]{mode();pending();});mode();
        connect(target,&QLineEdit::textChanged,this,pending);
        connect(browse,&QPushButton::clicked,this,[this]{
            auto path=targetType->currentData()=="file"?QFileDialog::getOpenFileName(this,"选择文件",target->text(),"全部文件 (*)"):QFileDialog::getExistingDirectory(this,"选择文件夹",target->text(),QFileDialog::ShowDirsOnly);
            if(!path.isEmpty()){target->setText(QDir::toNativeSeparators(path));if(!explicitSave)emit saveRequested();}
        });
    }else{
        label("正文");body=new QTextEdit;body->setObjectName("noteBody");body->setAcceptRichText(false);body->setPlainText(e["body"].toString());body->setPlaceholderText(e["kind"].toInt()==0?"输入需要加密保存的内容":"记下值得留住的片段…");body->installEventFilter(this);body->setMinimumHeight(110);layout->addWidget(body,1);
        connect(body,&QTextEdit::textChanged,this,pending);
    }
    if(e["kind"].toInt()!=0){
        label("标签");tags=new DeadlineTagPicker(e["tags"].toString(),nullptr,true);tags->setObjectName("noteTagChoices");
        tags->setStyleSheet(UiPalette::style("QListWidget {border:1px solid #343841;background:#14171d;outline:0;} QListWidget::item {height:24px;padding:2px 8px;border:1px solid transparent;} QListWidget::item:hover,QListWidget::item:selected {border:1px solid #176a39;background:transparent;} QListWidget::item:disabled {color:#555b64;}"));
        layout->addWidget(tags);tags->findChild<QListWidget*>("ddlSelectedTags")->setObjectName("noteSelectedTags");tags->findChild<QListWidget*>("ddlAvailableTags")->setObjectName("noteAvailableTags");
        connect(tags,&DeadlineTagPicker::selectionChanged,this,[this,pending]{if(explicitSave){pending();return;}autosave.stop();status->setText("保存中…");emit saveRequested();});
    }
    if(target)layout->addStretch();
    feedback=new QLabel;feedback->setObjectName("noteError");feedback->setTextFormat(Qt::PlainText);feedback->setWordWrap(true);feedback->hide();layout->addWidget(feedback);
    status=new QLabel("已保存");status->setObjectName("noteSaveStatus");layout->addWidget(status);
    connect(title,&QLineEdit::textChanged,this,pending);
}
QJsonObject NoteFields::values() const {
    auto e=original;e["title"]=title->text().trimmed();
    if(tags)e["tags"]=tags->selectedTags();else e.remove("tags");
    if(body)e["body"]=body->toPlainText();
    if(target){e["targetType"]=targetType->currentData().toString();e["target"]=target->text().trimmed();e.remove("body");if(targetType->currentData()=="website")e["browser"]=browser->currentData().toString();else e.remove("browser");}
    return e;
}
bool NoteFields::dirty() const {
    auto e=values(),baseline=original;
    for(const auto &field:{"title","body","tags","target","targetType","browser"}){
        const auto before=QString(field)=="browser"&&browser&&baseline["targetType"]=="website"?baseline[field].toString("default"):baseline[field].toString();
        if(e[field].toString()!=before)return true;
    }
    return false;
}
void NoteFields::setCreationMode(){status->hide();}
void NoteFields::setExplicitSaveMode(){explicitSave=true;autosave.stop();}
void NoteFields::committed(const QJsonObject &e){
    autosave.stop();QSignalBlocker a(title);title->setText(e["title"].toString());
    if(body&&body->toPlainText()!=e["body"].toString()){QSignalBlocker b(body);body->setPlainText(e["body"].toString());}
    if(tags){QSignalBlocker b(tags);tags->setSelectedTags(e["tags"].toString());}
    if(target){QSignalBlocker b(target),c(targetType),d(browser);target->setText(e["target"].toString());targetType->setCurrentIndex(qMax(0,targetType->findData(e["targetType"].toString())));browser->setCurrentIndex(qMax(0,browser->findData(e["browser"].toString("default"))));}
    original=e;setError({});status->setText("已保存");
}
void NoteFields::setError(const QString &message){
    feedback->setText(message);feedback->setVisible(!message.isEmpty());status->setProperty("failed",!message.isEmpty());
    status->style()->unpolish(status);status->style()->polish(status);
    if(!message.isEmpty())status->setText("保存失败，输入已保留");
}
bool NoteFields::eventFilter(QObject *object,QEvent *event){
    if(!explicitSave&&event->type()==QEvent::FocusOut){autosave.stop();QTimer::singleShot(0,this,[this]{if(!explicitSave)emit saveRequested();});}
    return QWidget::eventFilter(object,event);
}
NoteCard::NoteCard(const QJsonObject &e,NoteDepartment *department,QWidget *parent):QFrame(parent),dept(department),record(e){
    const int kind=e["kind"].toInt();
    const bool paper=kind==2;
    setObjectName("noteCard");setProperty("noteId",id());setProperty("selected",false);setFocusPolicy(Qt::StrongFocus);setAttribute(Qt::WA_StyledBackground,true);
    if(paper)setProperty("paperCard",true);
    const bool bookmark=kind==1;
    if(paper||bookmark)setStyleSheet("QFrame#noteCard[dragReady=\"true\"] { border-style: dashed; }");
    const int verticalPadding=paper||bookmark?16:14;
    layout=new QVBoxLayout(this);layout->setContentsMargins(16,verticalPadding,16,verticalPadding);layout->setSpacing(0);
    small=new QWidget;small->setObjectName("noteCardSummary");auto content=new QVBoxLayout(small);content->setContentsMargins(0,0,0,0);content->setSpacing(paper||bookmark?8:7);
    heading=new SummaryLabel(paper||bookmark?1:2,16,UiPalette::color("#d5dcda"));heading->setObjectName("noteCardTitle");
    if(bookmark){
        auto top=new QHBoxLayout;top->setContentsMargins(0,0,0,0);top->setSpacing(4);
        top->addWidget(heading,1,Qt::AlignVCenter);
        auto locate=new BookmarkIconButton(BookmarkIconButton::Locate),edit=new BookmarkIconButton(BookmarkIconButton::Edit);
        locate->setObjectName("noteBookmarkLocate");edit->setObjectName("noteBookmarkEdit");
        locate->setToolTip("在资源管理器中定位文件");locate->setAccessibleName("定位文件");
        edit->setToolTip("编辑书签");edit->setAccessibleName("编辑书签");
        top->addWidget(locate,0,Qt::AlignTop);top->addWidget(edit,0,Qt::AlignTop);
        content->addLayout(top);
        connect(locate,&QPushButton::clicked,this,[this]{emit locateRequested(this);});
        connect(edit,&QPushButton::clicked,this,[this]{emit selected(this,false);emit expansionRequested(this);});
    }else if(kind==0){
        auto top=new QHBoxLayout;
        top->setSpacing(8);
        top->addWidget(heading,1);
        top->addWidget(new LockMark,0,Qt::AlignTop);
        content->addLayout(top);
    }else content->addWidget(heading);
    preview=new SummaryLabel(paper?2:1,bookmark?12:14,UiPalette::color("#929a9f"),bookmark?SummaryLabel::Monospace:SummaryLabel::Summary);
    preview->setObjectName("noteCardPreview");
    content->addWidget(preview);
    type=new SummaryLabel(1,12,UiPalette::color("#789183"));type->setObjectName("noteCardType");content->addWidget(type);
    content->addStretch();
    meta=new SummaryLabel(1,12,UiPalette::color("#789183"));meta->setObjectName("noteCardTags");
    if(paper){
        auto footer=new QHBoxLayout;
        footer->setSpacing(8);
        footer->addWidget(meta,1);
        auto updated=new QLabel;
        updated->setObjectName("noteCardUpdatedAt");
        updated->setTextFormat(Qt::PlainText);
        updated->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        updated->setAttribute(Qt::WA_TransparentForMouseEvents);
        footer->addWidget(updated);
        content->addLayout(footer);
    }else content->addWidget(meta);
    layout->addWidget(small);updateRecord(e);
    if(kind==0)connect(dept,&NoteDepartment::locked,this,[this]{updateRecord(record);});
}
void NoteCard::updateRecord(const QJsonObject &e){
    if(auto locate=findChild<QPushButton*>("noteBookmarkLocate"))locate->setVisible(e["targetType"]=="file");
    record=e;heading->setText(e["title"].toString());heading->setToolTip(e["title"].toString());setAccessibleName(e["title"].toString());
    const int kind=e["kind"].toInt();type->setVisible(kind==1);meta->setVisible(kind!=0&&!e["tags"].toString().isEmpty());
    meta->setText(e["tags"].toString().replace(",","   "));meta->setToolTip(e["tags"].toString());
    if(kind==2){
        preview->setText(e["body"].toString());
        if(auto updated=small->findChild<QLabel*>("noteCardUpdatedAt")){
            const auto raw=e["updatedAt"].toString();
            const auto time=QDateTime::fromString(raw,Qt::ISODateWithMs);
            const bool utc=time.isValid()&&(time.timeSpec()==Qt::UTC||
                (time.timeSpec()==Qt::OffsetFromUTC&&time.offsetFromUtc()==0));
            updated->setText(utc?time.toLocalTime().toString("yyyy-MM-dd HH:mm"):QString());
            updated->setToolTip(utc?raw:QString());
            updated->setVisible(utc);
        }
    }else if(kind==1){
        const auto target=e["target"].toString(),targetType=e["targetType"].toString();
        type->setText(targetType=="website"?"网站":targetType=="folder"?"文件夹":"文件");
        preview->setText(target);
        preview->setToolTip(target);small->setToolTip(target+"\n（双击打开）");
    }else{
        record.remove("body");
        meta->clear();
        const bool unlocked=dept->unlocked()&&!e["legacy"].toBool();
        if(auto mark=small->findChild<QWidget*>("noteLockMark"))mark->setVisible(!unlocked);
        if(!unlocked){preview->setText(QString(10,QChar(0x2022)));return;}

        const auto body=dept->entry(id())["body"].toString();
        QTextBoundaryFinder characters(QTextBoundaryFinder::Grapheme,body);
        qsizetype end=0;
        for(int count=0;count<6&&end<body.size();++count){
            const auto next=characters.toNextBoundary();
            if(next<0)break;
            end=next;
        }
        auto prefix=body.left(end);
        prefix.replace('\n',' ').replace('\r',' ').replace(QChar::LineSeparator,' ').replace(QChar::ParagraphSeparator,' ');
        if(end<body.size())prefix+=QChar(0x2026);
        preview->setText(prefix);
    }
}
void NoteCard::select(bool selected){
    if(property("selected").toBool()==selected)return;
    setProperty("selected",selected);style()->unpolish(this);style()->polish(this);update();
}
void NoteCard::expand(QWidget *drawerHost){
    if(editor||record["kind"].toInt()==0)return;
    if(!drawerHost)drawerHost=parentWidget();
    auto drawer=new QWidget(drawerHost);drawer->setObjectName("noteEditDrawer");drawer->setAttribute(Qt::WA_StyledBackground,true);drawer->setStyleSheet(UiPalette::style("QWidget#noteEditDrawer { background:#14171d; border-left:1px solid #343841; }"));large=drawer;
    auto content=new QVBoxLayout(drawer);content->setContentsMargins(18,18,18,18);content->setSpacing(14);
    auto heading=new QHBoxLayout;auto title=new QLabel(record["kind"].toInt()==1?"编辑书签":"编辑纸条");title->setObjectName("noteDrawerHeading");heading->addWidget(title,1);
    auto close=new NoteStyle::Button("×",true);close->setObjectName("noteCollapse");close->setAccessibleName("关闭");close->setFixedSize(36,36);heading->addWidget(close);content->addLayout(heading);
    auto scroller=new QScrollArea;scroller->setObjectName("noteDrawerScroll");scroller->setWidgetResizable(true);scroller->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);scroller->setFrameShape(QFrame::NoFrame);scroller->setMinimumSize(0,0);
    editor=new NoteFields(record);editor->setExplicitSaveMode();scroller->setWidget(editor);content->addWidget(scroller,1);
    auto footer=new QWidget(drawer);footer->setObjectName("noteDrawerFooter");auto footerLayout=new QVBoxLayout(footer);footerLayout->setContentsMargins(0,14,0,0);footerLayout->setSpacing(10);
    auto editorLayout=qobject_cast<QVBoxLayout*>(editor->layout());
    auto feedback=editor->findChild<QLabel*>("noteError");auto status=editor->findChild<QLabel*>("noteSaveStatus");
    editorLayout->removeWidget(feedback);editorLayout->removeWidget(status);
    footerLayout->addWidget(feedback);footerLayout->addWidget(status);
    conflictActions=new QWidget(footer);auto actions=new QHBoxLayout(conflictActions);actions->setContentsMargins(0,0,0,0);
    auto copy=new NoteStyle::Button("保存输入为副本",true),latest=new NoteStyle::Button("采用仓库最新内容",true);latest->setObjectName("noteUseLatest");actions->addWidget(copy);actions->addWidget(latest);footerLayout->addWidget(conflictActions);conflictActions->hide();
    auto buttons=new QHBoxLayout;auto remove=new NoteStyle::Button("删除",true);remove->setObjectName("noteDelete");remove->setProperty("danger",true);auto cancel=new NoteStyle::Button("取消",true);cancel->setObjectName("noteCancel");auto saveButton=new NoteStyle::Button("保存");saveButton->setObjectName("noteSave");buttons->addWidget(remove);buttons->addStretch();buttons->addWidget(cancel);buttons->addWidget(saveButton);footerLayout->addLayout(buttons);content->addWidget(footer);
    connect(copy,&QPushButton::clicked,this,[this]{auto e=editor->values();e.remove("id");e["title"]=e["title"].toString()+"（副本）";if(!dept->save(e)){editor->setError(dept->error());return;}editor->committed(record);emit collapseRequested(this,Resolved);});
    connect(latest,&QPushButton::clicked,this,[this]{if(deletedRemotely){emit collapseRequested(this,Resolved);return;}auto e=dept->entry(id());if(e.isEmpty()){editor->committed(record);emit collapseRequested(this,Resolved);return;}updateRecord(e);editor->committed(e);conflictActions->hide();});
    connect(editor,&NoteFields::saveRequested,this,[this]{save();});
    connect(close,&QPushButton::clicked,this,[this]{emit collapseRequested(this,Ask);});
    connect(cancel,&QPushButton::clicked,this,[this]{emit collapseRequested(this,Discard);});
    connect(saveButton,&QPushButton::clicked,this,[this]{emit collapseRequested(this,Save);});
    connect(remove,&QPushButton::clicked,this,[this]{emit deleteRequested(this);});
}
bool NoteCard::save(){
    if(!editor)return true;
    auto e=editor->values(),latest=dept->entry(id());
    if(!editor->dirty()){if(!latest.isEmpty()){updateRecord(latest);editor->committed(latest);}return true;}
    QStringList conflicts;
    if(latest.isEmpty())conflicts.append("记录已被删除");
    else for(const auto &field:{"title","body","tags","target","targetType","browser"}){
        if(e[field]==record[field]){if(latest.contains(field))e[field]=latest[field];else e.remove(field);}
        else if(latest[field]!=record[field]&&latest[field]!=e[field])conflicts.append(QString::fromLatin1(field));
    }
    if(!conflicts.isEmpty()){editor->setError("仓库内容已改变："+conflicts.join("、")+"。输入已保留，请保存副本或采用最新内容。");conflictActions->show();return false;}
    if(!dept->save(e)){editor->setError(dept->error());emit saveFailed(dept->error());return false;}
    updateRecord(dept->entry(id()));editor->committed(record);return true;
}
void NoteCard::markRemotelyDeleted(){
    if(!editor||deletedRemotely)return;
    deletedRemotely=true;
    editor->setProperty("remotelyDeleted",true);
    editor->setError("该条目已被删除。输入已保留，请保存副本或放弃修改。");
    conflictActions->show();
    if(auto latest=large->findChild<QPushButton*>("noteUseLatest"))latest->setText("放弃修改");
    if(auto saveButton=large->findChild<QPushButton*>("noteSave"))saveButton->hide();
    if(auto remove=large->findChild<QPushButton*>("noteDelete"))remove->hide();
}
void NoteCard::collapse(){
    if(!large)return;
    for(auto animation:large->findChildren<QAbstractAnimation*>())animation->stop();
    for(auto object:large->findChildren<QObject*>())disconnect(object,nullptr,this,nullptr);
    large->hide();large->deleteLater();large=nullptr;editor=nullptr;conflictActions=nullptr;deletedRemotely=false;small->show();
}
void NoteCard::mousePressEvent(QMouseEvent *event){
    if(event->button()==Qt::LeftButton){emit selected(this,true);event->accept();return;}
    QFrame::mousePressEvent(event);
}
void NoteCard::mouseDoubleClickEvent(QMouseEvent *event){
    if(event->button()==Qt::LeftButton){if(expanded()){QFrame::mouseDoubleClickEvent(event);return;}emit selected(this,false);if(record["kind"].toInt()==2)emit expansionRequested(this);else emit activated(this);event->accept();return;}
    QFrame::mouseDoubleClickEvent(event);
}
void NoteCard::keyPressEvent(QKeyEvent *event){
    if(event->modifiers()==Qt::AltModifier&&(event->key()==Qt::Key_Up||event->key()==Qt::Key_Down)){emit moveRequested(this,event->key()==Qt::Key_Up?-1:1);return;}
    if(expanded()){QFrame::keyPressEvent(event);return;}
    if(event->key()==Qt::Key_Space){emit selected(this,true);event->accept();return;}
    if(event->key()==Qt::Key_Return||event->key()==Qt::Key_Enter){emit selected(this,false);if(record["kind"].toInt()==2)emit expansionRequested(this);else emit activated(this);return;}
    QFrame::keyPressEvent(event);
}
void NoteCard::focusInEvent(QFocusEvent *event){
    QFrame::focusInEvent(event);setProperty("keyboardFocus",event->reason()==Qt::TabFocusReason||event->reason()==Qt::BacktabFocusReason);style()->unpolish(this);style()->polish(this);
}
void NoteCard::focusOutEvent(QFocusEvent *event){
    QFrame::focusOutEvent(event);setProperty("keyboardFocus",false);style()->unpolish(this);style()->polish(this);
}


void NoteCard::setDragReady(bool ready){
    setProperty("dragReady",ready);
    if(record["kind"].toInt()!=0){
        if(ready){
            auto opacity=new QGraphicsOpacityEffect;
            opacity->setOpacity(0.6);
            setGraphicsEffect(opacity);
        }else setGraphicsEffect(nullptr);
        style()->unpolish(this);style()->polish(this);
    }
    update();emit dragReadyChanged(ready);
}
void NoteCard::paintEvent(QPaintEvent *event){
    QFrame::paintEvent(event);
    if(record["kind"].toInt()==0&&property("dragReady").toBool()){
        QPainter painter(this);painter.setRenderHint(QPainter::Antialiasing);painter.setPen(QPen(UiPalette::color("#64e9a2"),3));painter.drawLine(8,2,width()-8,2);
    }
    const auto progress=property("dragProgress").toDouble();
    if(progress>0){
        QPainter painter(this);
        painter.fillRect(QRectF(0,height()-2,width()*progress,2),UiPalette::color("#64e9a2"));
    }
}

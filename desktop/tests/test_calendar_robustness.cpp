#include <QtTest>
#include <QtWidgets>
#include "calendarquery.h"
#include "ddldepartment.h"
#include "deadlineeditor.h"
#include "deadlinewidget.h"
#include "deadlineagendawidget.h"
#include "deadlinecalendarwidget.h"
#include "homeinfowidget.h"
#include "draftstore.h"
#include "configmanager.h"
#include "paths.h"
#include "calendardto.h"
#include "uipalette.h"
#include <cmath>

class CalendarRobustnessTests:public QObject {
    Q_OBJECT
    QTemporaryDir storage{QStringLiteral("D:/Zero-Time-Lost-tobedone/build/calendar-tests-XXXXXX")};
    QDate day=QDate::currentDate().addDays(10);
    QJsonObject make(const QString &id,int count=10,const QString &type="ddl"){
        return {{"id",id},{"type",type},{"title",id},{"repeat",count>1?"daily":"none"},{"countLimited",count>1},{"countLimit",count},{"hasDue",true},{"due",QDateTime(day,QTime(type=="label"?0:10,0)).toString(Qt::ISODate)},{"start",QDateTime(day,QTime(9,0)).toString(Qt::ISODate)}};
    }
    QJsonObject suffix(DDLDepartment &dept,const TaskOccurrence &o){auto t=dept.task(o.taskId);t["due"]=o.due.toString(Qt::ISODate);t["remainingCount"]=dept.suffixRemaining(o.taskId,QDate::fromString(o.key,Qt::ISODate));return t;}
    QList<QAbstractButton*> cards(QWidget &w){return w.findChildren<QAbstractButton*>("ddlAgendaCard");}
private slots:
    void initTestCase(){QVERIFY(storage.isValid());qputenv("ZTL_DATA_DIR",storage.path().toUtf8());Paths::initialize();QCoreApplication::setOrganizationName("ZTL-Tests");QCoreApplication::setApplicationName("CalendarRobustness");QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,storage.path());ConfigManager::getInstance()->initialize();}
    void agendaNowBelongsToToday_data(){
        QTest::addColumn<int>("scenario");
        QTest::newRow("empty")<<0;
        QTest::newRow("past-only")<<1;
        QTest::newRow("future-only")<<2;
        QTest::newRow("past-and-future")<<3;
    }
    void agendaNowBelongsToToday(){
        QFETCH(int,scenario);
        const auto now=QDateTime::currentDateTime();
        QList<TaskOccurrence> items;
        for(int offset:{-1,1}){
            if(!(scenario&(offset<0?1:2)))continue;
            TaskOccurrence item;item.taskId=QString::number(offset);item.key="one";
            item.title=item.taskId;item.due=now.addSecs(offset*3600);
            items.append(item);
        }
        DeadlineAgendaWidget agenda;agenda.resize(1000,700);agenda.show();
        const auto sunday=now.date().addDays(7-now.date().dayOfWeek());
        for(const auto &anchor:{now.date().addDays(15),sunday,now.date().addDays(-7),now.date()}){
            agenda.setOccurrences(items,anchor,false);
            const auto lines=agenda.findChildren<QLabel*>("ddlNowBoundary");
            QCOMPARE(lines.size(),1);
            QWidget *group=lines.first()->parentWidget();
            while(group&&group->objectName()!="ddlDateGroup")group=group->parentWidget();
            QVERIFY(group);
            QCOMPARE(group->property("date").toDate(),now.date());
            auto entries=qobject_cast<QVBoxLayout*>(group->layout()->itemAt(1)->layout());
            QVERIFY(entries);
            const int boundary=entries->indexOf(lines.first());
            for(auto card:group->findChildren<QAbstractButton*>("ddlAgendaCard")){
                int row=-1;
                for(int i=0;i<entries->count();++i){
                    auto layout=entries->itemAt(i)->layout();
                    if(layout&&layout->indexOf(card)>=0)row=i;
                }
                QVERIFY(row>=0);
                QCOMPARE(row<boundary,card->property("due").toDateTime()<=now);
            }
        }
    }
    void agendaNowStaysUniqueWhenGroupsAreReused(){
        const auto today=QDate::currentDate();
        TaskOccurrence item;item.taskId="future";item.key="one";item.title="future";
        item.due=QDateTime(today.addDays(10),QTime(10,0));
        DeadlineAgendaWidget agenda;
        for(int offset:{10,9,8,10,0,-1,8}){
            agenda.setOccurrences({item},today.addDays(offset),false);
            QCOMPARE(agenda.findChildren<QLabel*>("ddlNowBoundary").size(),1);
        }
    }
    void agendaNowSurvivesCalendarTabNavigation(){
        TaskRepository repo(storage.filePath("now-navigation.db"));DDLDepartment dept(&repo);
        DeadlineWidget page(&dept);page.resize(1100,800);page.show();
        auto tabs=page.findChild<QTabBar*>("ddlTabs");
        auto calendar=page.findChild<DeadlineCalendarWidget*>();
        auto agenda=page.findChild<DeadlineAgendaWidget*>();
        QVERIFY(tabs&&calendar&&agenda);
        const auto today=QDate::currentDate();
        for(int offset:{7,14,0,-7,7}){
            tabs->setCurrentIndex(1);calendar->setDate(today.addDays(offset));
            calendar->dateActivated(today.addDays(offset));
            QTRY_COMPARE(tabs->currentIndex(),0);
            QTRY_COMPARE(agenda->findChildren<QLabel*>("ddlNowBoundary").size(),1);
            auto group=agenda->findChildren<QLabel*>("ddlNowBoundary").first()->parentWidget();
            while(group&&group->objectName()!="ddlDateGroup")group=group->parentWidget();
            QVERIFY(group);QCOMPARE(group->property("date").toDate(),today);
            tabs->setCurrentIndex(2);tabs->setCurrentIndex(0);
            QTRY_COMPARE(agenda->findChildren<QLabel*>("ddlNowBoundary").size(),1);
        }
    }
    void suffixCountAndIdentity(){
        TaskRepository repo(storage.filePath("count.db"));DDLDepartment dept(&repo);QVERIFY(dept.save(make("ten")));const auto before=dept.occurrences(day,day.addDays(30));auto t=suffix(dept,before[4]);t["note"]="changed note";
        QCOMPARE(t["remainingCount"].toInt(),6);const auto snapshot=dept.templates();QVERIFY(!dept.previewSplit("ten",day.addDays(4),t).isEmpty());QCOMPARE(dept.templates(),snapshot);QVERIFY(dept.splitSeries("ten",day.addDays(4),t));const auto after=dept.occurrences(day,day.addDays(30));QCOMPARE(after.size(),10);for(int i=0;i<10;++i)QCOMPARE(after[i].identity(),before[i].identity());
    }
    void splitAtFirstOccurrenceKeepsEveryTemplateValidForSync(){
        for(const auto &kind:QStringList{"ddl","interval"}){
            TaskRepository repo(storage.filePath("first-prefix-"+kind+".db"));DDLDepartment dept(&repo);
            QVERIFY(dept.save(make("series",5,kind)));
            const auto before=dept.occurrences(day,day.addDays(10));QCOMPARE(before.size(),5);
            auto edit=suffix(dept,before.first());edit["note"]="updated series";
            QVERIFY(dept.splitSeries("series",day,edit));
            const auto prefix=dept.task("series");
            QCOMPARE(prefix["until"].toString(),day.toString(Qt::ISODate));
            QVERIFY(prefix["excluded"].toArray().contains(day.toString(Qt::ISODate)));
            for(const auto &t:dept.templates())QVERIFY2(CalendarDTO::validate(t).isEmpty(),qPrintable(CalendarDTO::validate(t)));
            const auto after=dept.occurrences(day,day.addDays(10));QCOMPARE(after.size(),before.size());
            for(int i=0;i<before.size();++i){QCOMPARE(after[i].identity(),before[i].identity());QCOMPARE(after[i].due,before[i].due);}
            auto later=suffix(dept,after[2]);later["note"]="later suffix";
            if(kind=="interval")later["start"]=after[2].start.toString(Qt::ISODate);
            QVERIFY2(dept.splitSeries(after[2].taskId,day.addDays(2),later),qPrintable(dept.error()));
            for(const auto &t:dept.templates())QVERIFY2(CalendarDTO::validate(t).isEmpty(),qPrintable(CalendarDTO::validate(t)));
            QCOMPARE(dept.occurrences(day,day.addDays(10)).size(),5);
        }
    }
    void suffixKeepsStatesAndRepeatedSplits(){
        TaskRepository repo(storage.filePath("states.db"));DDLDepartment dept(&repo);QVERIFY(dept.save(make("states",6)));auto before=dept.occurrences(day,day.addDays(20));QVERIFY(dept.complete(before[1]));QVERIFY(dept.removeOccurrence(before[2]));QVERIFY(dept.setOccurrence("states",before[3].key,{{"title","special"}}));
        auto t=suffix(dept,before[0]);t["title"]="batch";QVERIFY(dept.splitSeries("states",day,t));auto after=dept.occurrences(day,day.addDays(20));QCOMPARE(after.size(),5);bool done=false,special=false;for(const auto &o:after){QVERIFY(o.date()!=day.addDays(2));if(o.date()==day.addDays(1)){QVERIFY(o.done);QCOMPARE(o.title,QString("states"));done=true;}if(o.date()==day.addDays(3)){QCOMPARE(o.title,QString("special"));special=true;}}
        QVERIFY(done&&special);const auto last=after.last();auto next=suffix(dept,last);next["note"]="second split";QVERIFY(dept.splitSeries(last.taskId,QDate::fromString(last.key,Qt::ISODate),next));QCOMPARE(dept.occurrences(day,day.addDays(20)).size(),5);
    }
    void structuralRuleChangeKeepsExceptions(){
        TaskRepository repo(storage.filePath("structure.db"));DDLDepartment dept(&repo);QVERIFY(dept.save(make("rule",6)));auto before=dept.occurrences(day,day.addDays(20));QVERIFY(dept.complete(before[1]));QVERIFY(dept.removeOccurrence(before[2]));QVERIFY(dept.setOccurrence("rule",before[3].key,{{"title","special"}}));auto t=suffix(dept,before[0]);t["repeat"]="weekly";t["weekdays"]=QJsonArray{1,2,3,4,5,6,7};QVERIFY(dept.splitSeries("rule",day,t));auto after=dept.occurrences(day,day.addDays(30));QCOMPARE(after.size(),5);bool special=false,done=false;for(const auto &o:after){QVERIFY(o.date()!=day.addDays(2));if(o.title=="special")special=true;if(o.identity()==before[1].identity()){QVERIFY(o.done);done=true;}}QVERIFY(done&&special);
    }
    void countReductionRetainsCompletedAndOverriddenInstances(){
        TaskRepository repo(storage.filePath("reduction.db"));DDLDepartment dept(&repo);QVERIFY(dept.save(make("reduce",10)));auto before=dept.occurrences(day,day.addDays(20));QVERIFY(dept.complete(before[9]));QVERIFY(dept.setOccurrence("reduce",before[8].key,{{"title","retained override"}}));auto t=suffix(dept,before[0]);t["remainingCount"]=1;t["_remainingEdited"]=true;QVERIFY(dept.splitSeries("reduce",day,t));auto after=dept.occurrences(day,day.addDays(30));QCOMPARE(after.size(),2);bool done=false,custom=false;for(const auto &o:after){done|=o.done;custom|=o.title=="retained override";}QVERIFY(done&&custom);
    }
    void historicalTemplatesStayImmutable(){
        TaskRepository repo(storage.filePath("history.db"));DDLDepartment dept(&repo);auto t=make("history",5);const auto first=QDate::currentDate().addDays(-2);t["due"]=QDateTime(first,QTime(10,0)).toString(Qt::ISODate);QVERIFY(dept.save(t));const auto before=dept.occurrences(first,first.addDays(10));auto edit=suffix(dept,before[0]);edit["title"]="future title";QVERIFY(dept.splitSeries("history",first,edit));const auto after=dept.occurrences(first,first.addDays(10));QCOMPARE(after.size(),5);for(const auto &o:after)QCOMPARE(o.title,o.due<=QDateTime::currentDateTime()?QString("history"):QString("future title"));
    }
    void movedSplitKeepsNominalMembership(){
        TaskRepository repo(storage.filePath("moved.db"));DDLDepartment dept(&repo);QVERIFY(dept.save(make("move",6)));auto before=dept.occurrences(day,day.addDays(20));QVERIFY(dept.setOccurrence("move",before[2].key,{{"due",before[2].due.addDays(10).toString(Qt::ISODate)}}));const auto moved=dept.resolve("move",before[2].key);auto t=suffix(dept,moved);t["note"]="batch";QVERIFY(dept.splitSeries("move",day.addDays(2),t));const auto after=dept.occurrences(day,day.addDays(30));QCOMPARE(after.size(),6);bool found=false;for(const auto &o:after)if(o.identity()==before[2].identity()){QCOMPARE(o.due,moved.due);found=true;}QVERIFY(found);
    }
    void unchangedExceptionFieldsDoNotSpreadAndStartOnlyEditWorks(){
        TaskRepository repo(storage.filePath("delta.db"));DDLDepartment dept(&repo);QVERIFY(dept.save(make("delta",4,"interval")));auto before=dept.occurrences(day,day.addDays(20));QVERIFY(dept.setOccurrence("delta",before[1].key,{{"title","one special title"}}));auto selected=dept.resolve("delta",before[1].key);auto t=suffix(dept,selected);t["title"]=selected.title;t["note"]="batch note";t["start"]=QDateTime(day.addDays(1),QTime(8,0)).toString(Qt::ISODate);QVERIFY(dept.splitSeries("delta",day.addDays(1),t));const auto after=dept.occurrences(day,day.addDays(20));QCOMPARE(after.size(),4);QCOMPARE(after[1].title,QString("one special title"));QCOMPARE(after[2].title,QString("delta"));QCOMPARE(after[2].start.time(),QTime(8,0));QCOMPARE(after[2].due.time(),QTime(10,0));
    }
    void recoveredEditsKeepIdentity(){
        for(const auto &type:{QString("ddl"),QString("label"),QString("interval")}){
            TaskRepository repo(storage.filePath("draft-"+type+".db"));DDLDepartment dept(&repo);auto t=make("single",1,type);QVERIFY(dept.save(t));const auto o=dept.occurrences(day,day).first();DeadlineEditor draft(t,o.due,true,false);draft.findChild<QLineEdit*>("ddlTitle")->setText("recovered");QVERIFY(DraftStore::save("calendar/single/"+o.key+"/series",draft.values()));
            DeadlineWidget page(&dept);page.show();bool saved=false;QTimer::singleShot(0,&page,[&]{auto detail=page.findChild<QDialog*>("ddlDetail");QVERIFY(detail);QTimer::singleShot(0,&page,[&]{auto editor=page.findChild<DeadlineEditor*>("ddlEditor");QVERIFY(editor);editor->findChild<QPushButton*>("ddlSave")->click();saved=true;});for(auto button:detail->findChildren<QPushButton*>())if(button->text()=="编辑"){button->click();break;}});page.findChild<DeadlineAgendaWidget*>()->detailRequested(o);QVERIFY(saved);QCOMPARE(dept.templates().size(),1);QCOMPARE(dept.task("single")["title"].toString(),QString("recovered"));QVERIFY(!dept.update("missing",t));QCOMPARE(dept.templates().size(),1);
        }
    }
    void centuryQueryIsBoundedAndExceptionsMatch(){
        QList<QJsonObject> snapshot;for(int i=0;i<5;++i)snapshot.append(make(QString("long%1").arg(i),100000));AdvancedFilter f;f.limitDates=true;f.from=day;f.to=day.addYears(100);QElapsedTimer timer;timer.start();const auto first=CalendarQuery::page(snapshot,f,f.from,f.to,200,QDateTime::currentDateTime(),true);QCOMPARE(first.items.size(),200);QVERIFY(first.more);qInfo()<<"Century first page milliseconds:"<<timer.elapsed();
        auto t=snapshot.first();t["instances"]=QJsonObject{{day.addDays(1000).toString(Qt::ISODate),QJsonObject{{"title","unique override"}}}};f.keywords="unique override";const auto found=CalendarQuery::page({t},f,f.from,f.to,200,QDateTime::currentDateTime(),true);QCOMPARE(found.items.size(),1);QCOMPARE(found.items.first().title,QString("unique override"));auto cancellation=std::make_shared<std::atomic_bool>(true);QVERIFY(CalendarQuery::page(snapshot,f,f.from,f.to,200,QDateTime::currentDateTime(),true,cancellation).items.isEmpty());
    }
    void targetLabelsPaginationAndStableWidgets(){
        QList<TaskOccurrence> items;for(int i=0;i<410;++i){TaskOccurrence o;o.taskId=QString::number(i);o.key="one";o.title="item";o.due=QDateTime(day.addDays(i),QTime(10,0));items.append(o);}TaskOccurrence label;label.type="label";label.taskId="label";label.key="one";label.title="target label";label.due=QDateTime(day.addDays(300),QTime());items.insert(301,label);
        DeadlineAgendaWidget agenda;agenda.resize(1000,700);agenda.setOccurrences(items,day.addDays(300),false);agenda.show();QVERIFY(agenda.findChild<QPushButton*>("ddlAllDayLabel"));QCOMPARE(cards(agenda).size(),201);agenda.findChild<QPushButton*>("ddlAgendaMore")->click();QCOMPARE(cards(agenda).size(),400);QPointer<QAbstractButton> unchanged;for(auto card:cards(agenda))if(card->property("taskId")=="350")unchanged=card;QVERIFY(unchanged);items[0].done=true;agenda.setOccurrences(items,day.addDays(300),false);QCOMPARE(cards(agenda).size(),400);QVERIFY(unchanged);QSignalSpy detail(&agenda,&DeadlineAgendaWidget::detailRequested);auto button=agenda.findChild<QPushButton*>("ddlAllDayLabel");button->setFocus();QTest::keyClick(button,Qt::Key_Enter);QTRY_COMPARE(detail.size(),1);
    }
    void asynchronousRangeFocusAndCancellation(){
        TaskRepository repo(storage.filePath("async.db"));DDLDepartment dept(&repo);for(int i=0;i<5;++i)QVERIFY(dept.save(make(QString("async%1").arg(i),100000)));DeadlineWidget page(&dept);page.resize(1000,700);page.show();const auto target=day.addDays(500);page.showDay(target);
        QTimer::singleShot(0,&page,[&]{auto filter=page.findChild<QDialog*>("advancedFilter");QVERIFY(filter);filter->findChild<QCheckBox*>("filterLimitDates")->setChecked(true);filter->findChild<QPushButton*>("filterApply")->click();});page.findChild<QPushButton*>("ddlFilter")->click();
        auto hasTarget=[&]{for(auto card:cards(page))if(card->property("due").toDateTime().date()==target)return true;return false;};QTRY_VERIFY(cards(page).size()>=200);QVERIFY(hasTarget());
        page.findChild<QPushButton*>("ddlFilter")->click();QCOMPARE(cards(page).size(),10);QTest::qWait(250);QCOMPARE(cards(page).size(),10);
    }
    void detailTracksEndBoundary(){
        const auto now=QDateTime::currentDateTime();if(now.time()>QTime(23,59,55))QSKIP("midnight boundary covered separately");TaskRepository repo(storage.filePath("detail.db"));DDLDepartment dept(&repo);auto t=make("detail",1,"interval");t["start"]=now.addSecs(1).toString(Qt::ISODate);t["due"]=now.addSecs(2).toString(Qt::ISODate);QVERIFY(dept.save(t));const auto o=dept.occurrences(now.date(),now.date()).first();DeadlineWidget page(&dept);page.show();bool ended=false;
        QTimer::singleShot(2300,&page,[&]{auto dialog=page.findChild<QDialog*>("ddlDetail");QVERIFY(dialog);for(auto label:dialog->findChildren<QLabel*>())if(label->text().contains("已结束"))ended=true;dialog->accept();});page.findChild<DeadlineAgendaWidget*>()->detailRequested(o);QVERIFY(ended);QVERIFY(cards(page).isEmpty());
    }
    void validDefaultsSharedDateAndPreciseTime(){
        DeadlineEditor editor({},QDateTime(day,QTime(0,30)),false,false);auto type=editor.findChild<QComboBox*>("calendarType");type->setCurrentIndex(type->findData("interval"));QVERIFY(DDLDepartment::validateType(editor.values()).isEmpty());auto date=editor.findChild<DeadlineDateTimeInput*>("labelDate");date->findChild<QSpinBox*>("ddlDay")->setValue(qMin(day.day()+1,day.daysInMonth()));QCOMPARE(QDateTime::fromString(editor.values()["start"].toString(),Qt::ISODate).date(),QDateTime::fromString(editor.values()["due"].toString(),Qt::ISODate).date());
        const auto precise=QDateTime(day,QTime(9,2,3));DeadlineDateTimeInput input(precise);QCOMPARE(input.dateTime(),precise);DeadlineDateTimeInput month(QDateTime(QDate(2032,1,31),QTime(9,0)));month.findChild<QSpinBox*>("ddlMonth")->setValue(2);QCOMPARE(month.dateTime().date(),QDate(2032,2,29));month.findChild<QSpinBox*>("ddlMonth")->setValue(3);QCOMPARE(month.dateTime().date(),QDate(2032,3,31));
    }
    void multipleOngoingAndPausedSeries(){
        TaskRepository repo(storage.filePath("ongoing.db"));DDLDepartment dept(&repo);QVERIFY(dept.save(make("overlap",3,"interval")));auto all=dept.occurrences(day,day.addDays(10));QVERIFY(dept.setOccurrence("overlap",all[1].key,{{"start",all[0].start.toString(Qt::ISODate)},{"due",all[0].due.toString(Qt::ISODate)}}));const auto now=QDateTime(day,QTime(9,30));QCOMPARE(dept.currentIntervals(now).size(),2);QCOMPARE(dept.listOccurrences(now,false).size(),3);QVERIFY(dept.setPaused("overlap",true));QVERIFY(dept.currentIntervals(now).isEmpty());QVERIFY(dept.listOccurrences(now,false).isEmpty());QCOMPARE(dept.occurrences(day,day.addDays(10)).size(),3);
    }
    void undoPreservesLaterEditsAndReceipts(){
        TaskRepository repo(storage.filePath("undo.db"));DDLDepartment dept(&repo);QVERIFY(dept.save(make("undo",3)));auto o=dept.occurrences(day,day).first();QVERIFY(dept.complete(o));QVERIFY(!dept.complete(o));QVERIFY(dept.setOccurrence(o.taskId,o.key,{{"note","later edit"}}));QVERIFY2(dept.undo(),qPrintable(dept.error()));auto actual=dept.resolve(o.taskId,o.key);QVERIFY(!actual.done);QCOMPARE(actual.note,QString("later edit"));QVERIFY(dept.removeOccurrence(actual));QVERIFY2(dept.undo(),qPrintable(dept.error()));QCOMPARE(dept.occurrences(day,day).size(),1);QVERIFY(repo.recordReminder("undo/receipt"));QVERIFY(dept.setDeleted("undo",true));QVERIFY2(dept.undo(),qPrintable(dept.error()));QVERIFY(!repo.recordReminder("undo/receipt"));QCOMPARE(dept.templates().size(),1);
    }
    void metadataEditsDoNotRepeatReminders(){
        TaskRepository repo(storage.filePath("delivery.db"));DDLDepartment dept(&repo);dept.setQuiet(0,0);const auto now=QDateTime::currentDateTime(),due=now.addSecs(60);auto t=make("delivery",3);t["due"]=due.toString(Qt::ISODate);t["remind"]=true;t["advanceMinutes"]=5;QVERIFY(dept.save(t));QSignalSpy notices(&dept,&DDLDepartment::reminder);dept.checkReminders(now.toSecsSinceEpoch());QCOMPARE(notices.size(),1);
        auto o=dept.occurrences(due.date(),due.date()).first();auto edit=suffix(dept,o);edit["note"]="metadata";QVERIFY(dept.splitSeries(o.taskId,QDate::fromString(o.key,Qt::ISODate),edit));dept.checkReminders(now.toSecsSinceEpoch());QCOMPARE(notices.size(),1);o=dept.occurrences(due.date(),due.date()).first();QVERIFY(dept.setOccurrence(o.taskId,o.key,{{"title","one title"},{"due",o.due.toString(Qt::ISODate)}}));dept.checkReminders(now.toSecsSinceEpoch());QCOMPARE(notices.size(),1);
    }
    void resumeDoesNotDeliverPausedNotifications(){
        TaskRepository repo(storage.filePath("paused-delivery.db"));DDLDepartment dept(&repo);dept.setQuiet(0,0);const auto now=QDateTime::currentDateTime();auto t=make("paused-delivery",3);t["due"]=now.addSecs(-60).toString(Qt::ISODate);t["remind"]=true;t["pauseWindows"]=QJsonArray{QJsonObject{{"from",now.addSecs(-120).toSecsSinceEpoch()},{"to",now.toSecsSinceEpoch()}}};QVERIFY(dept.save(t));QSignalSpy notices(&dept,&DDLDepartment::reminder);dept.checkReminders(now.toSecsSinceEpoch());QCOMPARE(notices.size(),0);QCOMPARE(Recurrence::remaining(dept.task("paused-delivery"),now),2);
    }
    void dstPairAndBoundaryConsumption(){
        auto t=make("dst",2,"interval");const QTimeZone zone("America/Chicago");const QDate prior(2027,3,13);t["zone"]="America/Chicago";t["start"]=QDateTime(prior,QTime(2,30),zone).toString(Qt::ISODate);t["due"]=QDateTime(prior,QTime(3,0),zone).toString(Qt::ISODate);
        const auto generated=CalendarRules::occurrence(t,"2027-03-14",QDateTime(prior.addDays(1),QTime(3,0),zone));QVERIFY(generated.issue.isEmpty());QVERIFY(generated.start<generated.due);QCOMPARE(generated.start.secsTo(generated.due),1800);QCOMPARE(Recurrence::remaining(t,generated.due.addSecs(-1)),1);QCOMPARE(Recurrence::remaining(t,generated.due),0);
    }
    void homeSummaryIsBoundedAndNavigable(){
        HomeInfoWidget info;info.resize(900,500);QList<TaskOccurrence> items;for(int i=0;i<12;++i){TaskOccurrence o;o.taskId=QString::number(i);o.key="one";o.type=i<6?"label":"interval";o.title=QString(100,QChar(0x957f));o.start=QDateTime(day,QTime(9,0));o.due=QDateTime(day,QTime(10,0));items.append(o);}info.setCalendarItems(items);info.show();auto label=info.findChild<QLabel*>("homeCalendarLabels");QVERIFY(label->height()<=58);QVERIFY(label->text().contains("还有 4 项"));QSignalSpy navigation(&info,&HomeInfoWidget::itemRequested);label->linkActivated("item/0");QCOMPARE(navigation.size(),1);QCOMPARE(navigation.first()[0].toString(),items[0].identity());
    }
    void labelsHaveNoNote(){
        DeadlineEditor editor({},QDateTime(day,QTime(10,0)),false,false);editor.show();auto type=editor.findChild<QComboBox*>("calendarType");auto note=editor.findChild<QTextEdit*>("ddlNote");note->setPlainText("DDL note");type->setCurrentIndex(type->findData("label"));QVERIFY(note->isHidden());QVERIFY(editor.values()["note"].toString().isEmpty());type->setCurrentIndex(type->findData("interval"));QVERIFY(note->isVisible());QCOMPARE(editor.values()["note"].toString(),QString("DDL note"));
        TaskRepository repo(storage.filePath("label-note.db"));DDLDepartment dept(&repo);auto label=make("no-note",1,"label");label["note"]="obsolete note";QVERIFY(dept.save(label));QVERIFY(dept.task("no-note")["note"].toString().isEmpty());DeadlineWidget page(&dept);page.showDay(day);page.show();bool checked=false;QTimer::singleShot(0,&page,[&]{auto dialog=page.findChild<QDialog*>("ddlDetail");QVERIFY(dialog);QVERIFY(dialog->findChildren<QTextEdit*>().isEmpty());checked=true;dialog->accept();});page.findChild<DeadlineAgendaWidget*>()->detailRequested(dept.occurrences(day,day).first());QVERIFY(checked);
    }
    void agendaSelectionAndIndependentHover(){
        TaskRepository repo(storage.filePath("selection.db"));DDLDepartment dept(&repo);QVERIFY(dept.save(make("first",1,"interval")));auto next=make("second",1,"interval");next["start"]=QDateTime(day.addDays(1),QTime(9,0)).toString(Qt::ISODate);next["due"]=QDateTime(day.addDays(1),QTime(10,0)).toString(Qt::ISODate);QVERIFY(dept.save(next));DeadlineWidget page(&dept);page.resize(1100,900);page.showDay(day);page.show();QTest::qWait(20);auto agenda=page.findChild<DeadlineAgendaWidget*>();QAbstractButton *first=nullptr,*second=nullptr;for(auto card:cards(page)){if(card->property("title")=="first")first=card;if(card->property("title")=="second")second=card;}QVERIFY(first&&second);QTest::mouseClick(first,Qt::LeftButton);const auto firstId=first->property("identity").toString(),secondId=second->property("identity").toString();
        auto enter=[&](QWidget *target){QEnterEvent event(QPointF(5,5),QPointF(5,5),QPointF(5,5));QApplication::sendEvent(target,&event);};enter(second);QVERIFY(first->property("selected").toBool());QVERIFY(!first->property("hoverEnabled").toBool());QVERIFY(second->property("hoverEnabled").toBool());for(auto group:agenda->findChildren<QWidget*>("ddlDateGroup")){QCOMPARE(group->property("activeIdentity").toString(),firstId);QCOMPARE(group->property("hoverIdentity").toString(),secondId);}
        QEvent leave(QEvent::Leave);QApplication::sendEvent(second,&leave);enter(first);for(auto group:agenda->findChildren<QWidget*>("ddlDateGroup")){QCOMPARE(group->property("activeIdentity").toString(),firstId);QVERIFY(group->property("hoverIdentity").toString().isEmpty());}
        QWidget otherWindow;otherWindow.show();QTest::mouseClick(&otherWindow,Qt::LeftButton);QVERIFY(first->property("selected").toBool());
        QTest::mouseClick(page.findChild<QLabel*>("ddlPeriod"),Qt::LeftButton);QVERIFY(!first->property("selected").toBool());QVERIFY(second->property("hoverEnabled").toBool());enter(second);for(auto group:agenda->findChildren<QWidget*>("ddlDateGroup"))QCOMPARE(group->property("activeIdentity").toString(),secondId);
        QTest::mouseClick(first,Qt::LeftButton);auto dateGroup=agenda->findChild<QWidget*>("ddlDateGroup");QTest::mouseClick(dateGroup->findChild<QLabel*>(),Qt::LeftButton);QVERIFY(!first->property("selected").toBool());QTest::mouseClick(second,Qt::LeftButton);QVERIFY(second->property("selected").toBool());QTest::mouseClick(agenda->viewport(),Qt::LeftButton,Qt::NoModifier,QPoint(2,2));QVERIFY(!second->property("selected").toBool());
    }
    void busyWeekExpandsAndKeepsFilteredSlots(){
        const auto qa=qEnvironmentVariable("ZTL_QA_DIR");if(!qa.isEmpty()){QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");QApplication::setFont(QFont("Microsoft YaHei UI",10));}
        TaskRepository repo(storage.filePath("busy-week.db"));DDLDepartment dept(&repo);const auto monday=day.addDays(1-day.dayOfWeek());
        auto add=[&](const QString &id,const QDate &date,const QTime &time){auto t=make(id,1);t["due"]=QDateTime(date,time).toString(Qt::ISODate);return dept.save(t);};
        for(int i=0;i<30;++i)QVERIFY(add(QString("same%1").arg(i,2,10,QChar('0')),monday,QTime(9,30)));
        for(int i=0;i<8;++i){QVERIFY(add(QString("late%1").arg(i),monday,QTime(9,59)));QVERIFY(add(QString("next%1").arg(i),monday,QTime(10,0)));}
        for(int i=0;i<45;++i)QVERIFY(add(QString("Tuesday%1").arg(i),monday.addDays(1),QTime(9,30)));
        QVERIFY(add("midnight",monday,QTime(0,0)));QVERIFY(add("last-minute",monday,QTime(23,59)));auto interval=make("short interval",1,"interval");interval["start"]=QDateTime(monday,QTime(9,30)).toString(Qt::ISODate);interval["due"]=QDateTime(monday,QTime(9,45)).toString(Qt::ISODate);QVERIFY(dept.save(interval));
        QVERIFY(add("early",monday,QTime(14,5)));QVERIFY(add("middle",monday,QTime(14,30)));QVERIFY(add("late",monday,QTime(14,55)));
        DeadlineCalendarWidget calendar(&dept);calendar.resize(1120,1000);calendar.setMonthView(false);calendar.setDate(monday);calendar.show();QTest::qWait(20);
        auto grid=calendar.findChild<QTableWidget*>("ddlCalendarGrid");
        // The visual role describes the same packed rectangles used for painting and hit testing.
        const int visualsRole=DeadlineCalendarWidget::WeekVisualsRole;
        auto inspect=[&]{
            for(int col=0;col<7;++col){
                QSet<int> logical,represented;QList<QRect> rectangles;
                for(int row=0;row<24;++row){
                    auto cell=grid->item(row,col);int minute=-1;
                    for(const auto &value:cell->data(DeadlineCalendarWidget::EntriesRole).toList()){
                        const auto entry=value.toMap();QVERIFY(entry["minute"].toInt()>=minute);minute=entry["minute"].toInt();
                        QVERIFY(!logical.contains(entry["index"].toInt()));logical.insert(entry["index"].toInt());
                    }
                    for(const auto &value:cell->data(visualsRole).toList()){
                        const auto visual=value.toMap();const auto rect=visual["rect"].toRect().translated(grid->visualItemRect(cell).topLeft());
                        QVERIFY(rect.width()>=48);QVERIFY(rect.height()>=QFontMetrics(grid->font()).height());
                        for(const auto &other:rectangles)QVERIFY(!rect.intersects(other));rectangles.append(rect);
                        for(const auto &id:visual["indexes"].toList()){QVERIFY(!represented.contains(id.toInt()));represented.insert(id.toInt());}
                    }
                }
                QCOMPARE(represented,logical);
            }
        };inspect();
        auto cell=grid->item(9,0);const auto entries=cell->data(DeadlineCalendarWidget::EntriesRole).toList();
        const auto titles=cell->data(DeadlineCalendarWidget::TitlesRole).toStringList();QCOMPARE(entries.size(),39);
        QCOMPARE(titles.count("short interval"),1);QCOMPARE(grid->item(9,1)->data(DeadlineCalendarWidget::CountRole).toInt(),45);
        QCOMPARE(grid->item(0,0)->data(DeadlineCalendarWidget::TitlesRole).toStringList(),QStringList{"midnight"});
        QCOMPARE(grid->item(23,0)->data(DeadlineCalendarWidget::TitlesRole).toStringList(),QStringList{"last-minute"});
        QCOMPARE(grid->item(10,0)->data(DeadlineCalendarWidget::CountRole).toInt(),8);
        QCOMPARE(grid->item(14,0)->data(DeadlineCalendarWidget::TitlesRole).toStringList(),QStringList({"early","middle","late"}));
        grid->scrollToItem(cell,QAbstractItemView::PositionAtTop);QCoreApplication::processEvents();
        QSignalSpy details(&calendar,&DeadlineCalendarWidget::detailRequested);
        for(int target:{0,20,38}){
            const int id=entries[target].toMap()["index"].toInt();QVariantMap chosen;
            for(const auto &value:cell->data(visualsRole).toList())if(value.toMap()["indexes"].toList().contains(id))chosen=value.toMap();
            QVERIFY(!chosen.isEmpty());
            if(chosen["indexes"].toList().size()>1)QTimer::singleShot(0,&calendar,[&]{
                auto list=calendar.findChild<QListWidget*>("calendarOverflow");QVERIFY(list);QCOMPARE(list->count(),chosen["indexes"].toList().size());
                for(int i=0;i<list->count();++i)if(list->item(i)->text().contains(titles[target]+" · ")){list->itemActivated(list->item(i));return;}
                QFAIL("Selected task missing from overflow");
            });
            const auto point=chosen["rect"].toRect().center()+grid->visualItemRect(cell).topLeft();
            QTest::mouseDClick(grid->viewport(),Qt::LeftButton,Qt::NoModifier,point);QTRY_COMPARE(details.size(),1);
            QCOMPARE(qvariant_cast<TaskOccurrence>(details.takeFirst().first()).title,titles[target]);
        }
        AdvancedFilter filter;filter.keywords="late";calendar.setFilter(filter);
        QCOMPARE(grid->item(9,0)->data(DeadlineCalendarWidget::CountRole).toInt(),8);
        for(const auto &title:grid->item(9,0)->data(DeadlineCalendarWidget::TitlesRole).toStringList())QVERIFY(title.contains("late"));inspect();
        calendar.setFilter({});calendar.resize(760,760);QTest::qWait(20);inspect();
        auto font=grid->font();font.setPointSize(font.pointSize()+6);grid->setFont(font);calendar.refresh();inspect();
        calendar.setMonthView(true);calendar.setMonthView(false);inspect();
        calendar.setDate(monday.addDays(7));inspect();QCOMPARE(grid->item(9,0)->data(visualsRole).toList().size(),0);
        calendar.setDate(monday);inspect();
        if(!qa.isEmpty()){QDir().mkpath(qa);grid->verticalScrollBar()->setValue(grid->verticalHeader()->sectionPosition(9));calendar.grab().save(qa+"/busy-week-narrow.png");}
    }
    void weekDeadlinesAndIntervalsShareGeometry(){
        if(QFile::exists("C:/Windows/Fonts/msyh.ttc"))QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
        TaskRepository repo(storage.filePath("packed-week.db"));DDLDepartment dept(&repo);
        const auto monday=day.addDays(1-day.dayOfWeek());
        for(const auto &spec:QList<QPair<QString,QString>>{{"09:00 deadline","ddl"},{"09:30 deadline","ddl"},{"interval A","interval"},{"interval B","interval"},{"interval C","interval"}}){
            auto task=make(spec.first,1,spec.second);const bool half=spec.first.contains("09:30");
            task["priority"]=spec.first=="interval A"?1:0;
            task["tags"]=spec.first=="interval A"||spec.first=="interval B"?"pair":"";
            task["due"]=QDateTime(monday,QTime(spec.second=="interval"?10:9,half?30:0)).toString(Qt::ISODate);
            task["start"]=QDateTime(monday,QTime(9,spec.first.endsWith("B")?15:0)).toString(Qt::ISODate);QVERIFY(dept.save(task));
        }
        DeadlineCalendarWidget calendar(&dept);calendar.setFont(QFont("Microsoft YaHei UI",10));calendar.setMonthView(false);calendar.setDate(monday);calendar.show();
        auto grid=calendar.findChild<QTableWidget*>("ddlCalendarGrid");grid->setFont(QFont("Microsoft YaHei UI",10));calendar.refresh();QSignalSpy details(&calendar,&DeadlineCalendarWidget::detailRequested);
        const auto qa=qEnvironmentVariable("ZTL_QA_DIR");
        for(int width:{1180,760}){
            calendar.resize(width,760);QTest::qWait(20);auto cell=grid->item(9,0);grid->scrollToItem(cell,QAbstractItemView::PositionAtTop);QCoreApplication::processEvents();
            const auto visuals=cell->data(DeadlineCalendarWidget::WeekVisualsRole).toList();QVERIFY(!visuals.isEmpty());
            QSet<int> ids;QList<QRect> rects;
            for(const auto &value:visuals){
                const auto visual=value.toMap();const auto rect=visual["rect"].toRect();QVERIFY(rect.width()>=48);
                for(const auto &other:rects)QVERIFY(!rect.intersects(other));rects.append(rect);
                const auto indexes=visual["indexes"].toList();for(const auto &id:indexes){QVERIFY(!ids.contains(id.toInt()));ids.insert(id.toInt());}
                if(indexes.size()>1)QTimer::singleShot(0,&calendar,[&]{auto list=calendar.findChild<QListWidget*>("calendarOverflow");QVERIFY(list);QCOMPARE(list->count(),indexes.size());list->itemActivated(list->item(0));});
                const auto point=rect.center()+grid->visualItemRect(cell).topLeft();
                QTest::mouseDClick(grid->viewport(),Qt::LeftButton,Qt::NoModifier,point);QTRY_COMPARE(details.size(),1);
                const auto logical=cell->data(DeadlineCalendarWidget::EntriesRole).toList();
                const auto titles=cell->data(DeadlineCalendarWidget::TitlesRole).toStringList();QString expected;
                for(int i=0;i<logical.size();++i)if(logical[i].toMap()["index"]==indexes.first())expected=titles[i];
                QCOMPARE(qvariant_cast<TaskOccurrence>(details.first().first()).title,expected);
                details.clear();
            }
            QCOMPARE(ids.size(),5);
            if(!qa.isEmpty()){QDir().mkpath(qa);calendar.grab().save(qa+QString("/packed-week-%1.png").arg(width));}
        }
        AdvancedFilter single;single.starred=1;calendar.setFilter(single);
        grid->scrollToItem(grid->item(9,0),QAbstractItemView::PositionAtTop);QCoreApplication::processEvents();
        const auto singleVisual=grid->item(9,0)->data(DeadlineCalendarWidget::WeekVisualsRole).toList();QCOMPARE(singleVisual.size(),1);
        const auto rect=singleVisual.first().toMap()["rect"].toRect().translated(grid->visualItemRect(grid->item(9,0)).topLeft());
        QTest::mouseClick(grid->viewport(),Qt::LeftButton,Qt::NoModifier,rect.center());
        QCOMPARE(grid->item(9,0)->data(DeadlineCalendarWidget::HighlightStartRole).toInt(),540);
        QCOMPARE(grid->item(9,0)->data(DeadlineCalendarWidget::HighlightEndRole).toInt(),600);
        QTest::mouseDClick(grid->viewport(),Qt::LeftButton,Qt::NoModifier,rect.center());QTRY_COMPARE(details.size(),1);
        QCOMPARE(qvariant_cast<TaskOccurrence>(details.first().first()).title,QString("interval A"));
        details.clear();
        AdvancedFilter intervals;intervals.calendarDDL=false;intervals.tags={"pair"};calendar.resize(1180,760);calendar.setFilter(intervals);QTest::qWait(20);
        const auto lanes=grid->item(9,0)->data(DeadlineCalendarWidget::WeekVisualsRole).toList();
        QVERIFY2(lanes.size()==2,qPrintable(QString("Expected 2 lanes, got %1; column=%2, font=%3, clockWidth=%4").arg(lanes.size()).arg(grid->columnWidth(0)).arg(grid->font().toString()).arg(QFontMetrics(grid->font()).horizontalAdvance("00:00"))));
        for(const auto &value:lanes){
            const auto visual=value.toMap();QCOMPARE(visual["indexes"].toList().size(),1);
            const auto point=visual["rect"].toRect().center()+grid->visualItemRect(grid->item(9,0)).topLeft();
            QTest::mouseDClick(grid->viewport(),Qt::LeftButton,Qt::NoModifier,point);QTRY_COMPARE(details.size(),1);
            const auto logical=grid->item(9,0)->data(DeadlineCalendarWidget::EntriesRole).toList();
            const auto titles=grid->item(9,0)->data(DeadlineCalendarWidget::TitlesRole).toStringList();QString expected;
            for(int i=0;i<logical.size();++i)if(logical[i].toMap()["index"]==visual["indexes"].toList().first())expected=titles[i];
            QCOMPARE(qvariant_cast<TaskOccurrence>(details.takeFirst().first()).title,expected);
        }
        if(!qa.isEmpty())calendar.grab().save(qa+"/parallel-intervals-1180.png");
    }
    void calendarSemanticTextContrast(){
        auto luminance=[](const QColor &color){
            auto channel=[](qreal value){return value<=.04045?value/12.92:std::pow((value+.055)/1.055,2.4);};
            return .2126*channel(color.redF())+.7152*channel(color.greenF())+.0722*channel(color.blueF());
        };
        for(int style:{0,1,2,3}){
            const auto accent=UiPalette::calendarEvent(style);
            for(qreal amount:{.12,.24}){
                const auto background=UiPalette::tint(accent,amount);
                const auto foreground=style==3?UiPalette::Muted:UiPalette::Text;
                QVERIFY((luminance(foreground)+.05)/(luminance(background)+.05)>=4.5);
            }
        }
        for(const auto &accent:{UiPalette::CalendarLabel,UiPalette::CalendarInterval,UiPalette::Danger,UiPalette::Muted})
            QVERIFY((luminance(accent)+.05)/(luminance(UiPalette::Surface)+.05)>=4.5);
    }
};
QTEST_MAIN(CalendarRobustnessTests)
#include "test_calendar_robustness.moc"

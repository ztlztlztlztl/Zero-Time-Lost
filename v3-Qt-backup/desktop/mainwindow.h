#pragma once
#include <QMainWindow>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QQueue>
#include <QTimer>
#include <QAbstractNativeEventFilter>
class AppContext;class QStackedWidget;class HomeWidget;class SettingWidget;class MailWidget;class DeadlineWidget;class NoteWidget;class ChatWidget;class QSystemTrayIcon;
class LocalDataService;
class NavigationRail;
class MainWindow:public QMainWindow,public QAbstractNativeEventFilter {
    Q_OBJECT
public:
    explicit MainWindow(AppContext *context,QWidget *parent=nullptr);
    ~MainWindow() override;
    void lock();
    void openFromTray();
    void saveWindowState();
protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *object,QEvent *event) override;
    bool nativeEventFilter(const QByteArray &,void *,qintptr *) override;
private:
    void navigate(int page);
    void showHelp();
    void refreshHomeSummary();
    void dataAction(const QString &action);
    void queueNotification(const QJsonObject &event);
    void showNextNotification();
    AppContext *app;
    LocalDataService *localData;
    NavigationRail *navigation = nullptr;
    QStackedWidget *stack;
    HomeWidget *home;
    SettingWidget *settings;
    MailWidget *mail;
    DeadlineWidget *ddl;
    NoteWidget *notes;
    ChatWidget *chat = nullptr;
    QSystemTrayIcon *tray;
    QQueue<QJsonObject> notifications;
    QTimer notificationTimer;
    QElapsedTimer activity;
    bool quitting=false;
    int notificationPage=2;
};

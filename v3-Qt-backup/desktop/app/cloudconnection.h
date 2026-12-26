#pragma once
#include <QObject>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSet>
#include <functional>
#include "cloudprofile.h"

class CloudConnection : public QObject {
    Q_OBJECT
public:
    using Callback=std::function<void(const QJsonObject &,const QString &)>;
    static CloudConnection *instance();
    static bool enabled();
    static QString identity();
    void request(const QString &path,const QJsonObject &body,Callback callback,bool post=false);
    void requestMethod(const QString &method,const QString &path,const QJsonObject &body,Callback callback);
    void notifySettingsChanged();
    void testProfile(const CloudProfile &profile,Callback callback);
signals:
    void settingsChanged();
    void syncRequested();
    void conflictsRequested();
    void reconnectRequested();
    void setupRequested();
    void migrateRequested();
    void status(const QString &message);
private:
    explicit CloudConnection(QObject *parent=nullptr):QObject(parent),network(new QNetworkAccessManager(this)){}
    QNetworkAccessManager *network;
    QSet<QNetworkReply*> activeReplies;
    quint64 generation=0;
};

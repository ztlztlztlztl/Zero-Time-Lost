#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QUrl>
class QNetworkReply;
struct CityWeatherInfo;
class HomeWeatherService:public QObject {
    Q_OBJECT
public:
    explicit HomeWeatherService(QObject *parent=nullptr,const QUrl &endpoint=QUrl("https://restapi.amap.com/v3/weather/weatherInfo"));
    void updateWeather(bool force=false);
signals:
    void updateWeatherRequest(QString name,QString temp,QString weather);
    void sceneWeatherUpdated(QString condition);
    void sceneWindUpdated(QString direction, QString power);
private:
    void publish(const QString &name,const CityWeatherInfo &info, const QString &error={});
    void publish(const QString &name,const QString &temperature,const QString &description,const QString &condition={});
    QNetworkAccessManager network;
    QUrl endpoint;
    QPointer<QNetworkReply> pending;
    QString active;
    QString sceneCity;
    quint64 cloudGeneration=0;
};

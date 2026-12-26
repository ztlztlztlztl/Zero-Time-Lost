#ifndef CACHEMANAGER_H
#define CACHEMANAGER_H

#include "helpjsonioengine.h"

#include <QObject>
#include <QString>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonArray>
#include <QList>
#include <QHash>


struct CityWeatherInfo {
    QString cityCode; // 城市编码
    qint64 timestamp; // 天气信息的秒级时间戳
    QString weather; // 天气现象 (如 "晴")
    QString temperature; // 温度
    QString winddirection, windpower, humidity, reporttime, error;
    qint64 attempted = 0;

    CityWeatherInfo(){
        cityCode = "000000";
        timestamp = 0;
        weather = "";
        temperature = "";
    }

    CityWeatherInfo(const QJsonObject &weatherObect){
        cityCode = weatherObect["cityCode"].toString();
        timestamp = weatherObect["timestamp"].toVariant().toLongLong();
        weather = weatherObect["weather"].toString();
        temperature = weatherObect["temperature"].toString();
        winddirection = weatherObect["winddirection"].toString();
        windpower = weatherObect["windpower"].toString();
        humidity = weatherObect["humidity"].toString();
        reporttime = weatherObect["reporttime"].toString();
        attempted = weatherObect["attempted"].toVariant().toLongLong();
        error = weatherObect["error"].toString();
        // Older cloud caches stored presentation text in the condition.
        weather = weather.section("（缓存；", 0, 0).section(" · ", 0, 0);
    }

    QJsonObject toJson() const{
        QJsonObject weatherObect;
        weatherObect["cityCode"] = cityCode;
        weatherObect["timestamp"] = QString::number(timestamp);
        weatherObect["weather"] = weather;
        weatherObect["temperature"] = temperature;
        weatherObect["winddirection"] = winddirection;
        weatherObect["windpower"] = windpower;
        weatherObect["humidity"] = humidity;
        weatherObect["reporttime"] = reporttime;
        weatherObect["attempted"] = QString::number(attempted);
        weatherObect["error"] = error;
        return weatherObect;
    }
};


class CacheManager : public QObject
{
    Q_OBJECT
public:
    // 单例模式
    static CacheManager* getInstance();
    void initialize();
    // 获取信息
    // weather
    CityWeatherInfo getCityWeatherInfo(QString code) const;
    void updateWeatherCache(const CityWeatherInfo& newWeatherCache);


signals:
    void weatherCacheUpdated(QString code);

private slots:




private:
    explicit CacheManager(QObject *parent = nullptr);
    ~CacheManager();
    CacheManager(const CacheManager&) = delete;
    CacheManager& operator=(const CacheManager&) = delete;

    // 文件 I/O 与自愈层
    void loadFromFile();

    void saveScript();

    // 配置储存
    QHash<QString, CityWeatherInfo> m_weatherCaches;

    HelpJsonIOEngine *m_scriptEngine=nullptr;




};

#endif // CACHEMANAGER_H

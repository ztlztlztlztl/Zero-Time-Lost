#pragma once
#include "homeweatherservice.h"
class HomeDepartment:public QObject {
    Q_OBJECT
public:
    explicit HomeDepartment(QObject *parent=nullptr):QObject(parent),weather(this){
        connect(&weather,&HomeWeatherService::updateWeatherRequest,this,&HomeDepartment::weatherUpdated);
        connect(&weather,&HomeWeatherService::sceneWeatherUpdated,this,&HomeDepartment::sceneWeatherUpdated);
        connect(&weather,&HomeWeatherService::sceneWindUpdated,this,&HomeDepartment::sceneWindUpdated);
    }
    void refresh(bool force=false){weather.updateWeather(force);}
signals:
    void weatherUpdated(QString,QString,QString);
    void sceneWeatherUpdated(QString condition);
    void sceneWindUpdated(QString direction,QString power);
private:
    HomeWeatherService weather;
};

#pragma once
#include <QWidget>
#include <QList>
#include <functional>
class CloudSettings : public QWidget {
    Q_OBJECT
public:
    explicit CloudSettings(QWidget *parent=nullptr);
    void refreshConfig();
private:
    QList<std::function<void()>> m_refreshers;
};

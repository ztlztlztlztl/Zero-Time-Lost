#pragma once
#include <QWidget>
#include <QStringList>
class QListWidget;class QSpinBox;class QPushButton;
class SettingDeadlinePage:public QWidget {
    Q_OBJECT
public:
    explicit SettingDeadlinePage(QWidget *parent=nullptr,bool noteScope=false);
    void resetUI();
private:
    void editTag(bool creating);
    QListWidget *tags;
    QListWidget *advances=nullptr;
    QSpinBox *advance=nullptr;
    QPushButton *addAdvance=nullptr;
    QPushButton *removeAdvance=nullptr;
    bool noteScope=false;
    QStringList values() const;
    void applyValues(const QStringList &values);
};

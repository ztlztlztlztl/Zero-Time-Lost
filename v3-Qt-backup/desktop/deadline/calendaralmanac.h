#pragma once
#include <QDate>
#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QStringList>

struct AlmanacDay {
    QDate date;
    QString lunarMonth;
    QString lunarDay;
    QString solarTerm;
    QStringList festivals;
    QString statutoryName;
    int statutoryState = 0; // 0=none, 1=off-day("休"), 2=workday("班")

    QString badge() const {
        return statutoryState == 1 ? QStringLiteral("休")
             : statutoryState == 2 ? QStringLiteral("班")
                                   : QString();
    }
    QString subtitle() const;
    bool isHighlight() const;
};

class CalendarAlmanac : public QObject {
    Q_OBJECT
  public:
    static CalendarAlmanac *instance();

    AlmanacDay dayInfo(const QDate &date) const;
    bool applyCloudAlmanacDays(const QJsonArray &days, bool persist = true);
    void ensureYearSynced(int year);
    void syncYearFromCloud(int year);
    void reload();

  signals:
    void changed();

  private:
    explicit CalendarAlmanac(QObject *parent = nullptr);
    void loadBuiltinAndCache();
    void loadHolidayJsonObject(const QJsonObject &yearMap);

    struct StatutoryEntry {
        QString name;
        bool isOffDay = false;
    };
    QHash<QDate, StatutoryEntry> statutoryMap;
    mutable QHash<QDate, AlmanacDay> cache;
    QSet<int> syncedYears;
    QSet<int> syncingYears;
};

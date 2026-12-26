#include <QtTest>
#include "calendarrules.h"

class CalendarContractTests : public QObject {
    Q_OBJECT
private slots:
    void sharedContract_data() {
        QTest::addColumn<QJsonObject>("testCase");
        QFile file(QStringLiteral(ZTL_CALENDAR_CONTRACT));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(file.readAll(), &error);
        QCOMPARE(error.error, QJsonParseError::NoError);
        QVERIFY(document.isArray());
        for (const auto &value : document.array()) {
            const auto testCase = value.toObject();
            QTest::newRow(qPrintable(testCase["name"].toString())) << testCase;
        }
    }
    void sharedContract() {
        QFETCH(QJsonObject, testCase);
        const auto task = testCase["task"].toObject();
        const auto now = QDateTime::fromString(testCase["now"].toString(), Qt::ISODate);
        const QTimeZone display(testCase["displayZone"].toString("Asia/Shanghai").toUtf8());
        QVERIFY(display.isValid());
        int index = 0;
        for (const auto &expected : testCase["nth"].toArray())
            QCOMPARE(Recurrence::nth(task, ++index).toString(Qt::ISODate), expected.toString());
        if (testCase.contains("last"))
            QCOMPARE(Recurrence::last(task).toString(Qt::ISODate), testCase["last"].toString());
        if (testCase.contains("remaining"))
            QCOMPARE(Recurrence::remaining(task, now), testCase["remaining"].toInt());
        for (const auto &value : testCase["schedule"].toArray()) {
            const auto check = value.toArray();
            const auto day = QDate::fromString(check[0].toString(), Qt::ISODate);
            QCOMPARE(Recurrence::scheduled(task, day), check[1].toBool());
            QCOMPARE(Recurrence::ordinal(task, day), check[2].toInt());
        }
        for (const auto &value : testCase["boundaryRemaining"].toArray()) {
            const auto check = value.toArray();
            QCOMPARE(Recurrence::remaining(task, QDateTime::fromString(check[0].toString(), Qt::ISODate)), check[1].toInt());
        }
        for (const auto &value : testCase["occurrences"].toArray()) {
            const auto expected = value.toObject();
            const auto key = expected["key"].toString();
            const auto occurrence = CalendarRules::occurrence(task, key, {});
            const QJsonObject actual {
                {"key", key}, {"identity", occurrence.identity()}, {"title", occurrence.title},
                {"done", occurrence.done}, {"deleted", occurrence.deleted}, {"issue", occurrence.issue},
                {"dueUTC", occurrence.due.toUTC().toString(Qt::ISODate)},
                {"startUTC", occurrence.start.toUTC().toString(Qt::ISODate)},
                {"dueWall", occurrence.due.toTimeZone(display).time().toString("HH:mm")},
                {"startWall", occurrence.start.toTimeZone(display).time().toString("HH:mm")},
                {"date", occurrence.due.toTimeZone(display).date().toString(Qt::ISODate)}
            };
            for (auto it = expected.begin(); it != expected.end(); ++it)
                QCOMPARE(actual[it.key()], it.value());
        }
    }
};

QTEST_GUILESS_MAIN(CalendarContractTests)
#include "test_calendar_contract.moc"

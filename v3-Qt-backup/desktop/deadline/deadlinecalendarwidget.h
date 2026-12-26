#pragma once
#include <QWidget>
#include <QDate>
#include <QRect>
#include <QVector>
#include "advancedfilter.h"
#include "ddldepartment.h"

class DDLDepartment;
class QFrame;
class QLabel;
class QPushButton;
class QScrollArea;
class QTableWidget;
class QVBoxLayout;
class CalendarGridWidget;

class DeadlineCalendarWidget : public QWidget {
    Q_OBJECT
  public:
    enum CellRole {
        DateRole = Qt::UserRole,
        TitlesRole,
        CountRole,
        MonthRole,
        DetailsRole,
        EntriesRole,
        LabelsRole,
        RowStartRole,
        RowEndRole,
        HighlightStartRole,
        HighlightEndRole,
        HighlightTopRole,
        HighlightBottomRole,
        NowLineRole,
        AlmanacSubtitleRole,
        AlmanacHighlightRole,
        AlmanacStatutoryRole,
        ChipStylesRole,
        WeekVisualsRole
    };

    struct VisualIntervalBlock {
        int displayIndex = -1;
        int col = 0;
        QDate date;
        int startMin = 0;
        int endMin = 0;
        QRect rect;
        QList<int> indexes;
    };

    struct DeadlinePill {
        int col = 0;
        int hour = 0;
        QRect rect;
        QList<int> indexes;
    };

    explicit DeadlineCalendarWidget(DDLDepartment *department, QWidget *parent = nullptr);
    void refresh();
    void setDate(const QDate &date);
    void setFilter(const AdvancedFilter &value);
    void setFilter(const QString &keyword, const QString &tag, int starred);
    void setMonthView(bool month);
    void cancelPendingWeekCreate();
    bool isMonthView() const { return monthView; }
    QDate date() const { return anchor; }

  signals:
    void createRequested(const QDate &date, int minute, const QString &type);
    void intervalDraftRequested(const QDate &date, int startMinute, int endMinute);
    void rescheduleRequested(const TaskOccurrence &item, const QDateTime &newStart, const QDateTime &newDue);
    void completeRequested(const TaskOccurrence &item);
    void dateActivated(const QDate &date);
    void detailRequested(const TaskOccurrence &item);

  protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

  private:
    friend class CalendarGridWidget;
    void activateCell(const QModelIndex &index, const QPoint &position);
    void showItems(const QList<int> &indexes, const QPoint &position);
    void highlight(const QString &identity);
    void updateInspector();
    void updateInspectorVisibility();
    void rebuildWeekBlocks();
    int minuteAtViewportPos(const QPoint &pos, int *outCol = nullptr) const;
    int yForMinute(int minute) const;

    QList<TaskOccurrence> displayed;
    QVector<QPair<int, int>> timeRows;
    QVector<VisualIntervalBlock> weekBlocks;
    QVector<DeadlinePill> deadlinePills;
    QString selectedIdentity, hoverIdentity;
    DDLDepartment *dept;
    QDate anchor = QDate::currentDate();
    QDate inspectedDate = QDate::currentDate();
    CalendarGridWidget *grid = nullptr;
    QFrame *inspector = nullptr;
    QLabel *inspectorDateLabel = nullptr;
    QLabel *inspectorAlmanacLabel = nullptr;
    QWidget *inspectorListContainer = nullptr;
    QVBoxLayout *inspectorListLayout = nullptr;
    AdvancedFilter filter;
    bool monthView = true, scrollPending = true;

    enum DragMode { DragNone, DragCreate, DragMove, DragResizeTop, DragResizeBottom };
    DragMode dragMode = DragNone;
    bool dragging = false;
    QPoint dragPressPos;
    int dragAnchorMin = 0;
    int dragStartMin = 0;
    int dragEndMin = 0;
    int dragCol = 0;
    int dragDurationMin = 60;
    QDate dragDate;
    TaskOccurrence dragItem;
};

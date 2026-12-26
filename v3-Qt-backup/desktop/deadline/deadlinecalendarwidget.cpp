#include "uipalette.h"
#include "deadlinecalendarwidget.h"
#include "calendaralmanac.h"
#include "popuppolicy.h"
#include "dialoglayout.h"
#include "weeklayout.h"
#include <QtWidgets>
#include <algorithm>

namespace {
using C = DeadlineCalendarWidget;

int minutes(const QDateTime &time) {
    const auto t = time.toLocalTime().time();
    return t.hour() * 60 + t.minute();
}

int snap15(int minute) {
    return qBound(0, ((minute + 7) / 15) * 15, 1440);
}

QRect entryArea(QRect rect, bool month) {
    rect.adjust(8, 7, -8, -7);
    if (month)
        rect.setTop(rect.top() + 28);
    return rect;
}

struct MonthCellLayout {
    QVector<QRect> chips;
    QRect overflow;
    QRect label;
    QRect statutory;
    bool compact = false;
};

MonthCellLayout monthCellLayout(const QRect &cell, const QModelIndex &index, const QFont &font) {
    MonthCellLayout layout;
    if (!index.data(C::MonthRole).toBool())
        return layout;
    const int total = index.data(C::EntriesRole).toList().size();
    const QFontMetrics metrics(font);
    const QRect head = cell.adjusted(8, 7, -8, -7);
    const QRect area = entryArea(cell, true);
    const int rowHeight = qMax(22, metrics.height() + 6);
    const int available = qMax(0, area.height());
    int shown = qMin(total, qMin(2, (available + 3) / (rowHeight + 3)));
    if (shown == 0 && total > 0 && available >= metrics.height()) {
        layout.compact = true;
        shown = qMin(total, 2);
        const int slotWidth = qMax(1, area.width() / qMax(1, shown));
        for (int i = 0; i < shown; ++i)
            layout.chips.append(QRect(area.left() + i * slotWidth, area.top(),
                                      i == shown - 1 ? qMax(0, area.width() - i * slotWidth) : slotWidth,
                                      metrics.height()));
    } else {
        for (int i = 0; i < shown; ++i)
            layout.chips.append(QRect(area.left(), area.top() + i * (rowHeight + 3), qMax(0, area.width()), rowHeight));
    }
    int x = head.left() + 28;
    if (shown < total && head.right() >= x) {
        const int width = qMin(head.right() - x + 1, metrics.horizontalAdvance(QString("+%1").arg(total - shown)) + 8);
        layout.overflow = QRect(x, head.top(), width, qMin(24, qMax(0, head.height())));
        x += width + 4;
    }
    const int statutory = index.data(C::AlmanacStatutoryRole).toInt();
    if ((statutory == 1 || statutory == 2) && head.right() - x + 1 >= 15) {
        layout.statutory = QRect(x, head.top() + 5, 15, 14);
        x += 19;
    }
    if (head.right() >= x)
        layout.label = QRect(x, head.top(), head.right() - x + 1, qMin(24, qMax(0, head.height())));
    return layout;
}

MonthCellLayout monthCellLayoutForView(const QTableWidget *grid, const QModelIndex &index) {
    const auto fontData = index.data(Qt::FontRole);
    const QFont font = fontData.isValid() ? qvariant_cast<QFont>(fontData).resolve(grid->font()) : grid->font();
    return monthCellLayout(grid->visualRect(index), index, font);
}

class CalendarHeader : public QHeaderView {
  public:
    explicit CalendarHeader(QWidget *parent) : QHeaderView(Qt::Horizontal, parent) {
        setDefaultAlignment(Qt::AlignCenter);
    }

  protected:
    void paintSection(QPainter *p, const QRect &rect, int section) const override {
        p->save();
        p->setClipRect(rect);
        p->fillRect(rect, UiPalette::color("#101216"));
        const auto lines = model()->headerData(section, orientation()).toString().split('\n');
        if (lines.size() < 2) {
            p->setPen(UiPalette::color("#81868e"));
            p->drawText(rect, Qt::AlignCenter, lines.value(0));
        } else {
            const auto date = model()->headerData(section, orientation(), Qt::UserRole).toDate();
            const bool isToday = date == QDate::currentDate();
            const auto alm = CalendarAlmanac::instance()->dayInfo(date);
            const QString badge = alm.badge();

            // Weekday + statutory badge
            p->setPen(isToday ? UiPalette::Text : UiPalette::Muted);
            if (badge.isEmpty()) {
                p->drawText(QRect(rect.left(), rect.top() + 3, rect.width(), 17), Qt::AlignCenter, lines[0]);
            } else {
                const int w = fontMetrics().horizontalAdvance(lines[0]);
                const int totalW = w + 20;
                const int sx = rect.center().x() - totalW / 2;
                p->drawText(QRect(sx, rect.top() + 3, w, 17), Qt::AlignLeft | Qt::AlignVCenter, lines[0]);
                const QRect bRect(sx + w + 4, rect.top() + 4, 16, 14);
                p->setPen(Qt::NoPen);
                p->setBrush(UiPalette::tint(alm.statutoryState == 1 ? UiPalette::Success : UiPalette::Warning));
                p->drawRoundedRect(bRect, 3, 3);
                p->setPen(UiPalette::Text);
                QFont bf = p->font();
                bf.setPixelSize(10);
                bf.setBold(true);
                p->setFont(bf);
                p->drawText(bRect, Qt::AlignCenter, badge);
            }

            // Today uses the same calendar accent as the month and agenda views.
            const QPointF center(rect.center().x(), rect.top() + 34);
            if (isToday) {
                p->setPen(Qt::NoPen);
                p->setBrush(UiPalette::tint(UiPalette::Calendar,.32));
                p->drawEllipse(center, 13, 13);
            }
            QFont df = font();
            df.setPixelSize(14);
            df.setWeight(isToday ? QFont::Bold : QFont::DemiBold);
            p->setFont(df);
            p->setPen(UiPalette::Text);
            p->drawText(QRectF(center.x() - 18, center.y() - 13, 36, 26), Qt::AlignCenter, QString::number(date.day()));

            // Lunar / Festival / Solar Term subtitle
            QFont sf = font();
            sf.setPixelSize(10);
            p->setFont(sf);
            p->setPen(alm.statutoryState == 1 ? UiPalette::Success : alm.statutoryState == 2 ? UiPalette::Warning : alm.isHighlight() ? UiPalette::CalendarLabel : UiPalette::Muted);
            p->drawText(QRect(rect.left() + 4, rect.top() + 48, rect.width() - 8, 16), Qt::AlignCenter,
                        p->fontMetrics().elidedText(alm.subtitle(), Qt::ElideRight, rect.width() - 8));

            const auto labels = model()->headerData(section, orientation(), C::LabelsRole).toStringList();
            // Keep a distinct, fixed all-day band below the weekday heading.
            const int allDayTop = rect.top() + 66;
            const int allDayHeight = rect.height() - 66;
            p->fillRect(QRect(rect.left(), allDayTop, rect.width(), allDayHeight), UiPalette::color("#15181f"));
            p->setPen(UiPalette::color("#262c36"));
            p->drawLine(rect.left(), allDayTop - 3, rect.right(), allDayTop - 3);
            p->setFont(font());
            const int labelRows = qMin(3, labels.size());
            const int labelTop = allDayTop + qMax(0, (allDayHeight - 22 * labelRows) / 2);
            for (int i = 0; i < labelRows; ++i) {
                const QRect pill(rect.left() + 5, labelTop + i * 22, rect.width() - 10, 19);
                p->setPen(Qt::NoPen);
                p->setBrush(UiPalette::tint(UiPalette::CalendarLabel));
                p->drawRoundedRect(pill, 4, 4);
                p->setPen(UiPalette::CalendarLabel);
                const auto text = i == 2 && labels.size() > 3 ? QString("还有 %1 个全天标签").arg(labels.size() - 2) : labels[i];
                p->drawText(pill.adjusted(6, 0, -6, 0), Qt::AlignCenter,
                            fontMetrics().elidedText(text, Qt::ElideRight, qMax(0, pill.width() - 12)));
            }
        }
        p->setPen(UiPalette::color("#2a2f3a"));
        p->drawLine(rect.bottomLeft(), rect.bottomRight());
        p->restore();
    }
};

class CalendarDelegate : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setClipRect(option.rect);
        const auto date = index.data(C::DateRole).toDate();
        const bool month = index.data(C::MonthRole).toBool(), today = date == QDate::currentDate();
        p->fillRect(option.rect, index.data(Qt::BackgroundRole).value<QBrush>());
        if (!month) {
            if (option.state & QStyle::State_MouseOver)
                p->fillRect(option.rect, UiPalette::color(255, 255, 255, 12));
            const auto top = index.data(C::HighlightTopRole), bottom = index.data(C::HighlightBottomRole);
            if (top.isValid() && bottom.isValid())
                p->fillRect(QRect(option.rect.left(), option.rect.top() + top.toInt(), option.rect.width(), bottom.toInt() - top.toInt()),
                            UiPalette::color(127, 38, 54, 55));
        }
        p->setPen(UiPalette::color("#232832"));
        p->drawRect(option.rect.adjusted(0, 0, -1, -1));
        if (!month) {
            p->setPen(QPen(UiPalette::Raised, 1, Qt::DotLine));
            const int midY = option.rect.top() + option.rect.height() / 2;
            p->drawLine(option.rect.left() + 1, midY, option.rect.right() - 1, midY);
        }
        p->setFont(option.font);
        const auto layout = monthCellLayout(option.rect, index, option.font);
        if (month) {
            const auto head = option.rect.adjusted(8, 7, -8, -7);
            if (today) {
                p->setPen(Qt::NoPen);
                p->setBrush(UiPalette::tint(UiPalette::Calendar,.32));
                p->drawEllipse(QRectF(head.left(), head.top(), 24, 24));
            }
            p->setPen(today ? UiPalette::Text : index.data(Qt::ForegroundRole).value<QBrush>().color());
            p->drawText(QRect(head.left(), head.top(), 24, 24), Qt::AlignCenter, QString::number(date.day()));

            const int statutory = index.data(C::AlmanacStatutoryRole).toInt();
            if (!layout.statutory.isEmpty()) {
                const QRect bRect = layout.statutory;
                p->setPen(Qt::NoPen);
                p->setBrush(UiPalette::tint(statutory == 1 ? UiPalette::Success : UiPalette::Warning));
                p->drawRoundedRect(bRect, 3, 3);
                p->setPen(UiPalette::Text);
                QFont bf = option.font;
                bf.setPixelSize(10);
                bf.setBold(true);
                p->setFont(bf);
                p->drawText(bRect, Qt::AlignCenter, statutory == 1 ? QStringLiteral("休") : QStringLiteral("班"));
                p->setFont(option.font);
            }
            const QStringList labels = index.data(C::LabelsRole).toStringList();
            const QString almText = index.data(C::AlmanacSubtitleRole).toString();
            const bool almHi = index.data(C::AlmanacHighlightRole).toBool();
            if (!labels.isEmpty()) {
                p->setPen(UiPalette::CalendarLabel);
                p->drawText(layout.label, Qt::AlignVCenter,
                            fontMetrics(option).elidedText(labels.join("，"), Qt::ElideRight, layout.label.width()));
            } else if (!almText.isEmpty()) {
                QFont af = option.font;
                af.setPixelSize(11);
                p->setFont(af);
                p->setPen(statutory == 1 ? UiPalette::Success : statutory == 2 ? UiPalette::Warning : almHi ? UiPalette::CalendarLabel : UiPalette::Muted);
                p->drawText(layout.label, Qt::AlignRight | Qt::AlignVCenter,
                            p->fontMetrics().elidedText(almText, Qt::ElideRight, layout.label.width()));
                p->setFont(option.font);
            }
        }
        const auto titles = index.data(C::DetailsRole).toStringList();
        const auto styles = index.data(C::ChipStylesRole).toList();
        const auto entries = index.data(C::EntriesRole).toList();
        const auto chips = layout.chips;
        const int shown = chips.size();
        const bool compactMonth = layout.compact;
        for (int i = 0; i < chips.size(); ++i) {
            const auto chip = chips[i];
            if (compactMonth) {
                p->setPen(UiPalette::calendarEvent(styles.value(i).toInt()));
                p->drawText(chip, Qt::AlignCenter,
                            entries.value(i).toMap().value("isInterval").toBool() ? QStringLiteral("●") : QStringLiteral("□"));
                continue;
            }
            const int styleCode = styles.value(i).toInt(); // 0=ddl, 1=overdue, 2=interval, 3=done
            const QColor stripe = UiPalette::calendarEvent(styleCode);
            const QColor fill = UiPalette::tint(stripe);
            const QColor fg = styleCode == 3 ? UiPalette::Muted : UiPalette::Text;
            p->setPen(Qt::NoPen);
            p->setBrush(fill);
            p->drawRoundedRect(chip, 4, 4);
            p->setBrush(stripe);
            p->drawRoundedRect(QRect(chip.left(), chip.top() + 2, 3, qMax(2, chip.height() - 4)), 1, 1);
            p->setPen(fg);
            p->drawText(chip.adjusted(7, 0, -5, 0), Qt::AlignVCenter,
                        fontMetrics(option).elidedText(titles[i], Qt::ElideRight, qMax(0, chip.width() - 12)));
        }
        if (month && shown < entries.size() && !layout.overflow.isEmpty()) {
            p->setPen(UiPalette::Calendar);
            p->drawText(layout.overflow, Qt::AlignCenter, QString("+%1").arg(entries.size() - shown));
        }
        if (option.state & (QStyle::State_MouseOver | QStyle::State_Selected)) {
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(UiPalette::Calendar, (option.state & QStyle::State_Selected) ? 2 : 1));
            p->drawRect(option.rect.adjusted(1, 1, -2, -2));
        }
        p->restore();
    }

  private:
    static QFontMetrics fontMetrics(const QStyleOptionViewItem &option) { return QFontMetrics(option.font); }
};
} // namespace

class CalendarGridWidget : public QTableWidget {
  public:
    explicit CalendarGridWidget(DeadlineCalendarWidget *owner) : QTableWidget(owner), owner(owner) {}

  protected:
    void paintEvent(QPaintEvent *event) override {
        QTableWidget::paintEvent(event);
        if (!owner || owner->monthView)
            return;

        QPainter p(viewport());
        p.setRenderHint(QPainter::Antialiasing);

        // Week events share one geometry for drawing, tooltips and pointer interaction.
        owner->rebuildWeekBlocks();
        for (const auto &blk : owner->weekBlocks) {
            if (!blk.rect.isValid() || blk.rect.height() < 6)
                continue;
            const auto &o = owner->displayed.value(blk.displayIndex);
            const bool collapsed = blk.indexes.size() > 1;
            const bool selected = !collapsed && (o.identity() == owner->selectedIdentity);
            const bool hovered = !collapsed && (o.identity() == owner->hoverIdentity);
            const int style = o.done || o.paused ? 3 : o.isInterval() ? 2 : o.due <= QDateTime::currentDateTime() ? 1 : 0;
            const auto accent = collapsed ? UiPalette::Muted : UiPalette::calendarEvent(style);
            const auto fill = UiPalette::tint(accent, selected || hovered ? .24 : .12);
            const auto border = selected || hovered ? accent : UiPalette::tint(accent, .45);
            p.setPen(QPen(border, selected ? 2 : 1));
            p.setBrush(collapsed ? QBrush(fill, Qt::BDiagPattern) : QBrush(fill));
            p.drawRoundedRect(blk.rect, 5, 5);
            p.setPen(Qt::NoPen);
            p.setBrush(accent);
            p.drawRoundedRect(QRect(blk.rect.left() + 1, blk.rect.top() + 2, 3, qMax(2, blk.rect.height() - 4)), 1, 1);

            p.setPen(style == 3 && !collapsed ? UiPalette::Muted : UiPalette::Text);
            QFont f = font();
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            const auto clock = [](int minute) { return QString("%1:%2").arg(minute / 60, 2, 10, QChar('0')).arg(minute % 60, 2, 10, QChar('0')); };
            QString timeStr = collapsed ? clock(blk.startMin) + "–" + clock(blk.endMin)
                : o.isInterval() ? o.start.toLocalTime().toString("HH:mm") + "–" + o.due.toLocalTime().toString("HH:mm")
                                 : o.due.toLocalTime().toString("HH:mm");
            const QString title = collapsed ? QString("%1 项重叠").arg(blk.indexes.size())
                : (o.done ? QString("✓ ") : o.paused ? QString("暂停 · ") : QString()) + o.title;
            const bool hasCheck = !collapsed && o.isDDL() && !o.done && !o.paused && !o.deleted;
            const QRect textR = blk.rect.adjusted(7, 3, hasCheck ? -21 : -5, -3);
            const int lineHeight = QFontMetrics(font()).height();
            const QString measuredText = textR.height() < 2 * lineHeight && !collapsed
                ? timeStr + " " + title : timeStr;
            if (p.fontMetrics().horizontalAdvance(measuredText) > textR.width())
                timeStr = collapsed ? clock(blk.startMin) : o.isInterval()
                    ? o.start.toLocalTime().toString("HH:mm") : o.due.toLocalTime().toString("HH:mm");
            if (textR.height() >= 2 * lineHeight) {
                p.drawText(QRect(textR.left(), textR.top(), textR.width(), lineHeight), Qt::AlignLeft | Qt::AlignVCenter,
                           p.fontMetrics().elidedText(title, Qt::ElideRight, textR.width()));
                f.setWeight(QFont::Normal);
                p.setFont(f);
                p.setPen(accent);
                p.drawText(QRect(textR.left(), textR.top() + lineHeight, textR.width(), lineHeight), Qt::AlignLeft | Qt::AlignVCenter,
                           p.fontMetrics().elidedText(timeStr, Qt::ElideRight, textR.width()));
            } else {
                const QString compactText = collapsed ? QString("%1 项重叠").arg(blk.indexes.size())
                    : timeStr + " " + title;
                p.drawText(textR, Qt::AlignLeft | Qt::AlignVCenter,
                           p.fontMetrics().elidedText(compactText, Qt::ElideRight, textR.width()));
            }

            if (hasCheck) {
                const QRect checkRect(blk.rect.right() - 15, blk.rect.top() + 3, 12, 12);
                p.setPen(QPen(o.done ? accent : UiPalette::Muted, 1));
                p.setBrush(o.done ? accent : UiPalette::Base);
                p.drawRoundedRect(checkRect, 2, 2);
                if (o.done) {
                    p.setPen(QPen(UiPalette::Text, 1.5));
                    p.drawLine(checkRect.left() + 3, checkRect.center().y(), checkRect.left() + 5, checkRect.bottom() - 3);
                    p.drawLine(checkRect.left() + 5, checkRect.bottom() - 3, checkRect.right() - 2, checkRect.top() + 3);
                }
            }
        }

        // The same pill rectangles are used for painting and pointer hit testing.
        for (const auto &pill : owner->deadlinePills) {
            p.setPen(QPen(UiPalette::tint(UiPalette::Calendar, .55), 1));
            p.setBrush(UiPalette::color("#1b2028"));
            p.drawRoundedRect(pill.rect, 8, 8);
            p.setPen(UiPalette::Calendar);
            p.setFont(QFont(font().family(), 8, QFont::DemiBold));
            p.drawText(pill.rect, Qt::AlignCenter, QString("◆ %1 截止").arg(pill.indexes.size()));
        }

        // 2. Apple Current-Time Red Line
        const QDate today = QDate::currentDate();
        for (int col = 0; col < 7; ++col) {
            auto *head = horizontalHeaderItem(col);
            if (!head || head->data(Qt::UserRole).toDate() != today)
                continue;
            const auto now = QTime::currentTime();
            const int y = owner->yForMinute(now.hour() * 60 + now.minute());
            if (y >= 0 && y <= viewport()->height()) {
                const int x = columnViewportPosition(col);
                const int w = columnWidth(col);
                p.setPen(Qt::NoPen);
                p.setBrush(UiPalette::Danger);
                p.drawEllipse(QPointF(x + 4, y), 4.5, 4.5);
                p.setPen(QPen(UiPalette::Danger, 2));
                p.drawLine(x + 6, y, x + w - 1, y);
            }
            break;
        }

        // 3. Live Drag Preview Block
        if (owner->dragging && owner->dragCol >= 0 && owner->dragCol < 7) {
            const int x = columnViewportPosition(owner->dragCol) + 3;
            const int w = qMax(20, columnWidth(owner->dragCol) - 21);
            const int y1 = owner->yForMinute(owner->dragStartMin);
            const int y2 = owner->yForMinute(owner->dragEndMin);
            const QRect preview(x, qMin(y1, y2), w, qMax(14, qAbs(y2 - y1)));
            p.setPen(QPen(UiPalette::CalendarInterval, 1.5, Qt::DashLine));
            p.setBrush(UiPalette::tint(UiPalette::CalendarInterval,.24));
            p.drawRoundedRect(preview, 5, 5);
            p.setPen(UiPalette::Text);
            QFont f = font();
            f.setPixelSize(11);
            f.setBold(true);
            p.setFont(f);
            const QString label = QString("%1:%2 – %3:%4")
                                      .arg(owner->dragStartMin / 60, 2, 10, QChar('0'))
                                      .arg(owner->dragStartMin % 60, 2, 10, QChar('0'))
                                      .arg(owner->dragEndMin / 60, 2, 10, QChar('0'))
                                      .arg(owner->dragEndMin % 60, 2, 10, QChar('0'));
            p.drawText(preview.adjusted(6, 2, -4, -2), Qt::AlignTop | Qt::AlignLeft, label);
        }
    }

  private:
    DeadlineCalendarWidget *owner;
};

DeadlineCalendarWidget::DeadlineCalendarWidget(DDLDepartment *department, QWidget *parent)
    : QWidget(parent), dept(department) {
    setObjectName("ddlCalendar");
    auto layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    grid = new CalendarGridWidget(this);
    grid->setObjectName("ddlCalendarGrid");
    grid->setColumnCount(7);
    grid->setItemDelegate(new CalendarDelegate(grid));
    grid->setHorizontalHeader(new CalendarHeader(grid));
    grid->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    grid->horizontalHeader()->setHighlightSections(false);
    grid->setSelectionMode(QAbstractItemView::SingleSelection);
    grid->setSelectionBehavior(QAbstractItemView::SelectItems);
    grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid->setFocusPolicy(Qt::StrongFocus);
    grid->setShowGrid(false);
    grid->setMouseTracking(true);
    grid->setCursor(Qt::PointingHandCursor);
    grid->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    grid->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    grid->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    grid->setStyleSheet(UiPalette::style(
        "QTableWidget {border:1px solid #2b303b;border-radius:8px;background:#101216;} "
        "QHeaderView::section {background:#101216;color:#81868e;border:0;padding:6px;font-size:12px;}"));
    layout->addWidget(grid, 1);

    // Month View Linked Day Agenda Inspector
    inspector = new QFrame;
    inspector->setObjectName("ddlMonthInspector");
    inspector->setFixedWidth(qMin(qRound(width() * .28), 280));
    inspector->setStyleSheet(UiPalette::style(
        "QFrame#ddlMonthInspector { background:#14171d; border:1px solid #2b303b; border-radius:8px; }"));
    auto insLayout = new QVBoxLayout(inspector);
    insLayout->setContentsMargins(14, 14, 14, 14);
    insLayout->setSpacing(10);

    auto insHead = new QHBoxLayout;
    insHead->setSpacing(8);
    inspectorDateLabel = new QLabel;
    inspectorDateLabel->setObjectName("ddlInspectorDate");
    inspectorDateLabel->setStyleSheet(QString("color:%1;font-size:16px;font-weight:600;background:transparent;border:0;").arg(UiPalette::Text.name()));
    auto *insDateGroup = new QVBoxLayout;
    insDateGroup->setSpacing(2);
    insDateGroup->addWidget(inspectorDateLabel);
    auto insAdd = new QPushButton("＋ 新建");
    insAdd->setObjectName("ddlInspectorAdd");
    insAdd->setCursor(Qt::PointingHandCursor);
    insAdd->setStyleSheet(QString("QPushButton { background:%1; color:%2; border:1px solid %3; border-radius:5px; padding:4px 10px; font-size:12px; } QPushButton:hover { background:%4; }").arg(UiPalette::tint(UiPalette::Calendar).name(), UiPalette::Text.name(), UiPalette::Calendar.name(), UiPalette::tint(UiPalette::Calendar,.24).name()));
    connect(insAdd, &QPushButton::clicked, this, [this] { emit createRequested(inspectedDate, 600, "ddl"); });
    insHead->addLayout(insDateGroup, 1);
    insHead->addWidget(insAdd);
    insLayout->addLayout(insHead);

    inspectorAlmanacLabel = new QLabel;
    inspectorAlmanacLabel->setObjectName("ddlInspectorAlmanac");
    inspectorAlmanacLabel->setWordWrap(true);
    inspectorAlmanacLabel->setStyleSheet(QString("color:%1;font-size:12px;background:transparent;border:0;").arg(UiPalette::Muted.name()));
    insDateGroup->addWidget(inspectorAlmanacLabel);

    auto insScroll = new QScrollArea;
    insScroll->setObjectName("ddlInspectorList");
    insScroll->setWidgetResizable(true);
    insScroll->setFrameShape(QFrame::NoFrame);
    insScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    insScroll->setStyleSheet("QScrollArea { background:transparent; border:0; }");
    inspectorListContainer = new QWidget;
    inspectorListContainer->setStyleSheet("background:transparent;");
    inspectorListLayout = new QVBoxLayout(inspectorListContainer);
    inspectorListLayout->setContentsMargins(0, 0, 0, 0);
    inspectorListLayout->setSpacing(8);
    inspectorListLayout->addStretch();
    insScroll->setWidget(inspectorListContainer);
    insLayout->addWidget(insScroll, 1);
    layout->addWidget(inspector);

    grid->viewport()->installEventFilter(this);
    grid->horizontalHeader()->viewport()->installEventFilter(this);
    connect(grid->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (!monthView) {
            rebuildWeekBlocks();
            grid->viewport()->update();
        }
    });

    auto openItems = [this] {
        if (auto cell = grid->currentItem()) {
            QList<int> ids;
            for (const auto &entry : cell->data(EntriesRole).toList()) {
                const int id = entry.toMap()["index"].toInt();
                if (!ids.contains(id))
                    ids.append(id);
            }
            for (int i = 0; i < displayed.size(); ++i)
                if (displayed[i].isLabel() && displayed[i].date() == cell->data(DateRole).toDate())
                    ids.append(i);
            if (ids.isEmpty())
                emit dateActivated(cell->data(DateRole).toDate());
            else
                showItems(ids, grid->mapToGlobal(grid->visualItemRect(cell).center()));
        }
    };
    for (int key : {Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}) {
        auto open = new QShortcut(QKeySequence(key), grid);
        open->setContext(Qt::WidgetWithChildrenShortcut);
        connect(open, &QShortcut::activated, this, openItems);
    }
    grid->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(grid, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto index = grid->indexAt(pos);
        if (!index.isValid())
            return;
        QMenu menu;
        for (const auto &entry : QList<QPair<QString, QString>>{{"新增 DDL", "ddl"}, {"新增区间事务", "interval"}, {"新增全天标签", "label"}}) {
            auto action = menu.addAction(entry.first);
            connect(action, &QAction::triggered, this, [this, index, kind = entry.second] {
                emit createRequested(index.data(DateRole).toDate(), monthView ? 600 : index.data(RowStartRole).toInt(), kind);
            });
        }
        menu.exec(grid->viewport()->mapToGlobal(pos));
    });
    refresh();
}

void DeadlineCalendarWidget::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    inspector->setFixedWidth(qMin(qRound(width() * .28), 280));
    updateInspectorVisibility();
    if (!monthView)
        rebuildWeekBlocks();
}

void DeadlineCalendarWidget::updateInspectorVisibility() {
    if (inspector)
        inspector->setVisible(monthView && width() >= 940);
}

void DeadlineCalendarWidget::setDate(const QDate &date) {
    if (date.isValid()) {
        inspectedDate = date;
        if (anchor != date) {
            cancelPendingWeekCreate();
            grid->clearSelection();
            anchor = date;
            scrollPending = true;
            refresh();
        } else {
            updateInspector();
        }
    }
}

void DeadlineCalendarWidget::setMonthView(bool month) {
    if (monthView != month) {
        cancelPendingWeekCreate();
        grid->clearSelection();
        monthView = month;
        QFont timeFont = grid->font();
        timeFont.setWeight(QFont::DemiBold);
        const int weekMinWidth = QFontMetrics(timeFont).horizontalAdvance("00:00") + 7 + 21 + 52 + 12;
        grid->horizontalHeader()->setMinimumSectionSize(month ? 1 : weekMinWidth);
        grid->setHorizontalScrollBarPolicy(month ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
        scrollPending = true;
        refresh();
    }
}

void DeadlineCalendarWidget::cancelPendingWeekCreate() {
    setProperty("pendingWeekCreate", property("pendingWeekCreate").toULongLong() + 1);
}

void DeadlineCalendarWidget::setFilter(const AdvancedFilter &value) {
    filter = value;
    refresh();
}

void DeadlineCalendarWidget::setFilter(const QString &text, const QString &tag, int star) {
    AdvancedFilter value;
    value.keywords = text;
    if (!tag.isEmpty())
        value.tags = {tag};
    value.starred = star;
    setFilter(value);
}

void DeadlineCalendarWidget::showItems(const QList<int> &indexes, const QPoint &position) {
    if (indexes.isEmpty())
        return;
    if (indexes.size() == 1) {
        const auto item = displayed.value(indexes.first());
        QTimer::singleShot(0, this, [this, item] { emit detailRequested(item); });
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle("当天事务");
    auto layout = new QVBoxLayout(&dialog);
    auto list = new QListWidget;
    list->setObjectName("calendarOverflow");
    layout->addWidget(new QLabel("双击或按 Enter 查看详情"));
    layout->addWidget(list);
    list->setFocus();
    QList<TaskOccurrence> choices;
    for (int id : indexes) {
        const auto o = displayed.value(id);
        choices.append(o);
        auto item = new QListWidgetItem((o.isLabel() ? QString("全天 · ")
                                         : o.isInterval() ? o.start.toLocalTime().toString("HH:mm") + " — " + o.due.toLocalTime().toString("HH:mm") + " · "
                                                          : o.due.toLocalTime().toString("HH:mm") + " · ") +
                                            o.title + " · " + o.state(),
                                        list);
        item->setData(Qt::UserRole, o.identity());
        if (o.isDDL() && !o.done && !o.paused && !o.deleted) {
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Unchecked);
        }
    }
    if (list->count())
        list->setCurrentRow(0);
    QString chosen;
    connect(list, &QListWidget::itemChanged, &dialog, [&](QListWidgetItem *row) {
        if (row->checkState() != Qt::Checked || !(row->flags() & Qt::ItemIsUserCheckable))
            return;
        const QString identity = row->data(Qt::UserRole).toString();
        for (const auto &choice : choices) {
            if (choice.identity() == identity && choice.isDDL() && !choice.done && !choice.paused && !choice.deleted) {
                row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
                emit completeRequested(choice);
                break;
            }
        }
    });
    connect(list, &QListWidget::itemActivated, &dialog, [&](QListWidgetItem *item) {
        chosen = item->data(Qt::UserRole).toString();
        dialog.accept();
    });
    const auto bounds = DialogLayout::fit(dialog, this, QSize(460, 320));
    dialog.move(DialogLayout::clamp(position, dialog.size(), bounds));
    PopupPolicy::exec(dialog);
    for (const auto &item : choices) {
        if (item.identity() == chosen) {
            QTimer::singleShot(0, this, [this, item] { emit detailRequested(item); });
            break;
        }
    }
}

void DeadlineCalendarWidget::activateCell(const QModelIndex &index, const QPoint &position) {
    if (!index.isValid())
        return;
    if (!monthView) {
        rebuildWeekBlocks();
        for (const auto &pill : deadlinePills) {
            if (pill.rect.contains(position)) {
                showItems(pill.indexes, grid->viewport()->mapToGlobal(position));
                return;
            }
        }
        for (const auto &blk : weekBlocks) {
            if (blk.rect.contains(position)) {
                showItems(blk.indexes, grid->viewport()->mapToGlobal(position));
                return;
            }
        }
    }
    const auto entries = index.data(EntriesRole).toList();
    const auto layout = monthCellLayoutForView(grid, index);
    if (monthView && layout.overflow.contains(position)) {
        QList<int> ids;
        for (const auto &entry : entries) {
            const int id = entry.toMap()["index"].toInt();
            if (!ids.contains(id))
                ids.append(id);
        }
        showItems(ids, grid->viewport()->mapToGlobal(position));
        return;
    }
    if (monthView && layout.label.contains(position)) {
        QList<int> labels;
        for (int i = 0; i < displayed.size(); ++i)
            if (displayed[i].isLabel() && displayed[i].due.toLocalTime().date() == index.data(DateRole).toDate())
                labels.append(i);
        if (!labels.isEmpty()) {
            showItems(labels, grid->viewport()->mapToGlobal(position));
            return;
        }
    }
    for (int i = 0; i < layout.chips.size(); ++i)
        if (layout.chips[i].contains(position)) {
            showItems({entries[i].toMap()["index"].toInt()}, grid->viewport()->mapToGlobal(position));
            return;
        }
    emit dateActivated(index.data(DateRole).toDate());
}

void DeadlineCalendarWidget::highlight(const QString &identity) {
    TaskOccurrence active;
    for (const auto &o : displayed)
        if (o.identity() == identity && o.isInterval() && CalendarRules::matches(o, filter))
            active = o;
    for (int r = 0; r < grid->rowCount(); ++r)
        for (int c = 0; c < 7; ++c) {
            auto item = grid->item(r, c);
            if (!item)
                continue;
            const bool match = !active.taskId.isEmpty() && item->data(DateRole).toDate() == active.due.toLocalTime().date();
            item->setData(HighlightStartRole, match ? QVariant(minutes(active.start)) : QVariant());
            item->setData(HighlightEndRole, match ? QVariant(minutes(active.due)) : QVariant());
            QVariant top, bottom;
            const int low = item->data(RowStartRole).toInt(), high = item->data(RowEndRole).toInt();
            if (match && !monthView && minutes(active.start) < high && minutes(active.due) >= low) {
                const int rowTop = grid->rowViewportPosition(r);
                top = qBound(0, yForMinute(minutes(active.start)) - rowTop, grid->rowHeight(r));
                bottom = qBound(0, yForMinute(minutes(active.due)) - rowTop, grid->rowHeight(r));
            }
            item->setData(HighlightTopRole, top);
            item->setData(HighlightBottomRole, bottom);
        }
    grid->viewport()->update();
}

int DeadlineCalendarWidget::yForMinute(int minute) const {
    if (monthView || grid->rowCount() == 0)
        return 0;
    const int m = qBound(0, minute, 1440);
    const int hour = qMin(23, m / 60);
    const int rowY = grid->rowViewportPosition(hour);
    const int rowH = grid->rowHeight(hour);
    const int offsetInHour = m - hour * 60;
    return rowY + qRound((offsetInHour / 60.0) * rowH);
}

int DeadlineCalendarWidget::minuteAtViewportPos(const QPoint &pos, int *outCol) const {
    if (outCol) {
        int col = grid->columnAt(pos.x());
        if (col < 0)
            col = pos.x() <= 0 ? 0 : 6;
        *outCol = qBound(0, col, 6);
    }
    for (int r = 0; r < grid->rowCount(); ++r) {
        const int top = grid->rowViewportPosition(r);
        const int h = grid->rowHeight(r);
        if (pos.y() >= top && pos.y() <= top + h) {
            const double frac = h > 0 ? double(pos.y() - top) / h : 0.0;
            return snap15(r * 60 + qRound(frac * 60.0));
        }
    }
    return pos.y() < 0 ? 0 : 1440;
}

void DeadlineCalendarWidget::rebuildWeekBlocks() {
    weekBlocks.clear();
    deadlinePills.clear();
    if (monthView || grid->rowCount() < 24)
        return;

    struct RawBlock {
        int displayIndex;
        int startMin;
        int endMin;
        int top;
        int bottom;
        int lane = 0;
    };
    QList<RawBlock> byCol[7];
    for (int col = 0; col < 7; ++col) {
        auto *head = grid->horizontalHeaderItem(col);
        if (!head)
            continue;
        const QDate date = head->data(Qt::UserRole).toDate();
        QMap<int, QList<int>> byHour;
        for (int i = 0; i < displayed.size(); ++i) {
            const auto &item = displayed[i];
            if (item.isDDL() && !item.deleted && item.due.isValid() &&
                item.due.toLocalTime().date() == date && CalendarRules::matches(item, filter))
                byHour[minutes(item.due) / 60].append(i);
        }
        for (auto it = byHour.begin(); it != byHour.end(); ++it) {
            auto &ids = it.value();
            std::stable_sort(ids.begin(), ids.end(), [this](int a, int b) {
                return displayed[a].due < displayed[b].due;
            });
            const int x = grid->columnViewportPosition(col) + qMax(2, grid->columnWidth(col) - 52);
            const int y = yForMinute(it.key() * 60) + 1;
            const int height = qMax(18, QFontMetrics(grid->font()).height());
            deadlinePills.append({col, it.key(), QRect(x, y, qMin(48, grid->columnWidth(col) - 4), height), ids});
        }
        for (int i = 0; i < displayed.size(); ++i) {
            const auto &o = displayed[i];
            if (!o.isInterval() || o.deleted || !o.due.isValid() || !o.start.isValid())
                continue;
            if (o.due.toLocalTime().date() != date || !CalendarRules::matches(o, filter))
                continue;
            const int sm = o.isInterval() ? minutes(o.start) : minutes(o.due);
            const int em = o.isInterval() ? qMax(sm + 15, minutes(o.due)) : sm;
            const int minHeight = qMax(22, QFontMetrics(grid->font()).height() + 10);
            const int dayBottom = yForMinute(1440) - 2;
            const int top = qMin(yForMinute(sm) + 1, dayBottom - minHeight);
            const int bottom = qMin(dayBottom, qMax(top + minHeight, yForMinute(em) - 1));
            byCol[col].append({i, sm, em, top, bottom});
        }
        std::sort(byCol[col].begin(), byCol[col].end(), [](const RawBlock &a, const RawBlock &b) {
            if (a.top != b.top)
                return a.top < b.top;
            if (a.bottom != b.bottom)
                return a.bottom < b.bottom;
            return a.displayIndex < b.displayIndex;
        });
        const int colX = grid->columnViewportPosition(col);
        QFont timeFont = grid->font();
        timeFont.setWeight(QFont::DemiBold);
        const int minWidth = QFontMetrics(timeFont).horizontalAdvance("00:00") + 7 + 21;
        const auto &blocks = byCol[col];
        // Pack connected overlap groups using actual pixel extents, including minimum text height.
        for (int begin = 0; begin < blocks.size();) {
            int end = begin + 1, bottom = blocks[begin].bottom;
            while (end < blocks.size() && blocks[end].top < bottom) {
                bottom = qMax(bottom, blocks[end].bottom);
                ++end;
            }
            QList<int> laneEnds;
            for (int k = begin; k < end; ++k) {
                auto &b = byCol[col][k];
                int lane = 0;
                while (lane < laneEnds.size() && laneEnds[lane] > b.top)
                    ++lane;
                if (lane == laneEnds.size())
                    laneEnds.append(b.bottom);
                else
                    laneEnds[lane] = b.bottom;
                b.lane = lane;
            }
            // Reserve the right rail only when a deadline pill intersects this group.
            bool overlapsPill = false;
            for (const auto &pill : deadlinePills) {
                if (pill.col == col && pill.rect.top() < bottom && pill.rect.bottom() >= blocks[begin].top) {
                    overlapsPill = true;
                    break;
                }
            }
            const int available = qMax(1, grid->columnWidth(col) - 8 - (overlapsPill ? 52 : 0));
            const int laneWidth = available / qMin(2, laneEnds.size());
            if (laneEnds.size() > 2 || (laneEnds.size() > 1 && laneWidth - 3 < minWidth)) {
                QList<int> ids;
                int startMinute = 1440, endMinute = 0;
                for (int k = begin; k < end; ++k) {
                    ids.append(blocks[k].displayIndex);
                    startMinute = qMin(startMinute, blocks[k].startMin);
                    endMinute = qMax(endMinute, blocks[k].endMin);
                }
                weekBlocks.append({ids.first(), col, date, startMinute, endMinute,
                    QRect(colX + 4, blocks[begin].top, available - 3, bottom - blocks[begin].top), ids});
            } else {
                for (int k = begin; k < end; ++k) {
                    const auto &b = blocks[k];
                    weekBlocks.append({b.displayIndex, col, date, b.startMin, b.endMin,
                        QRect(colX + 4 + b.lane * laneWidth, b.top, laneWidth - 3, b.bottom - b.top), {b.displayIndex}});
                }
            }
            begin = end;
        }
        for (int row = 0; row < grid->rowCount(); ++row) {
            auto *cell = grid->item(row, col);
            if (!cell)
                continue;
            QVariantList visuals;
            for (const auto &block : weekBlocks) {
                if (block.col != col || qMin(23, block.startMin / 60) != row)
                    continue;
                QVariantList ids;
                for (int id : block.indexes)
                    ids.append(id);
                visuals.append(QVariantMap{{"rect", block.rect.translated(-grid->columnViewportPosition(col), -grid->rowViewportPosition(row))}, {"indexes", ids}});
            }
            for (const auto &pill : deadlinePills) {
                if (pill.col != col || pill.hour != row)
                    continue;
                QVariantList ids;
                for (int id : pill.indexes)
                    ids.append(id);
                visuals.append(QVariantMap{{"rect", pill.rect.translated(-grid->columnViewportPosition(col), -grid->rowViewportPosition(row))}, {"indexes", ids}});
            }
            // Avoid scheduling another paint for unchanged geometry.
            if (cell->data(WeekVisualsRole).toList() != visuals)
                cell->setData(WeekVisualsRole, visuals);
        }
    }
}

void DeadlineCalendarWidget::updateInspector() {
    if (!inspector || !inspectorListLayout)
        return;
    const QDate date = inspectedDate.isValid() ? inspectedDate : anchor;
    const QLocale zh(QLocale::Chinese);
    inspectorDateLabel->setText(zh.toString(date, "M月d日 dddd"));
    const auto alm = CalendarAlmanac::instance()->dayInfo(date);
    QString almInfo = QString("农历%1%2").arg(alm.lunarMonth, alm.lunarDay);
    if (!alm.solarTerm.isEmpty())
        almInfo += " · " + alm.solarTerm;
    if (!alm.statutoryName.isEmpty())
        almInfo += QString(" · [%1] %2").arg(alm.badge(), alm.statutoryName);
    else if (!alm.festivals.isEmpty())
        almInfo += " · " + alm.festivals.join("、");
    inspectorAlmanacLabel->setText(almInfo);

    while (inspectorListLayout->count() > 1) {
        auto *item = inspectorListLayout->takeAt(0);
        if (item->widget())
            item->widget()->deleteLater();
        delete item;
    }

    QList<TaskOccurrence> dayItems;
    for (const auto &o : displayed) {
        if (!o.deleted && o.due.isValid() && o.due.toLocalTime().date() == date && CalendarRules::matches(o, filter))
            dayItems.append(o);
    }
    if (dayItems.isEmpty()) {
        auto *empty = new QLabel("当天暂无安排");
        empty->setStyleSheet(QString("color:%1;font-size:12px;padding:12px 0;background:transparent;").arg(UiPalette::Muted.name()));
        inspectorListLayout->insertWidget(0, empty);
        return;
    }

    int idx = 0;
    for (const auto &o : dayItems) {
        auto *card = new QFrame;
        card->setObjectName("ddlInspectorCard");
        const auto border = o.done || o.paused ? UiPalette::Faint : o.isInterval() ? UiPalette::CalendarInterval : o.isLabel() ? UiPalette::CalendarLabel : o.due <= QDateTime::currentDateTime() ? UiPalette::Danger : UiPalette::CalendarDeadline;
        card->setStyleSheet(QString("QFrame#ddlInspectorCard { background:%1; border:1px solid %2; border-left:3px solid %3; border-radius:6px; }").arg(UiPalette::Surface.name(), UiPalette::Line.name(), border.name()));
        auto *cl = new QHBoxLayout(card);
        cl->setContentsMargins(10, 8, 10, 8);
        cl->setSpacing(8);

        auto *infoCol = new QVBoxLayout;
        infoCol->setSpacing(3);
        const QString timeText = o.isLabel() ? QString("全天标签")
                               : o.isInterval() ? o.start.toLocalTime().toString("HH:mm") + " — " + o.due.toLocalTime().toString("HH:mm")
                                                : o.due.toLocalTime().toString("HH:mm") + (o.done ? " · 已完成" : " 截止");
        auto *tLbl = new QLabel(timeText);
        tLbl->setStyleSheet(QString("color:%1;font-size:11px;background:transparent;border:0;").arg(UiPalette::Muted.name()));
        auto *titleLbl = new QLabel((o.priority ? "★ " : "") + o.title);
        titleLbl->setWordWrap(true);
        titleLbl->setStyleSheet(QString("color:%1;font-size:13px;font-weight:600;background:transparent;border:0;").arg((o.done ? UiPalette::Muted : UiPalette::Text).name()));
        infoCol->addWidget(tLbl);
        infoCol->addWidget(titleLbl);
        cl->addLayout(infoCol, 1);

        auto *openBtn = new QPushButton("详情");
        openBtn->setCursor(Qt::PointingHandCursor);
        openBtn->setStyleSheet(QString("QPushButton { background:%1; color:%2; border:1px solid %3; border-radius:4px; padding:3px 8px; font-size:11px; } QPushButton:hover { background:%4; }").arg(UiPalette::Raised.name(), UiPalette::Text.name(), UiPalette::Line.name(), UiPalette::tint(UiPalette::Calendar).name()));
        connect(openBtn, &QPushButton::clicked, this, [this, o] { emit detailRequested(o); });
        cl->addWidget(openBtn);

        inspectorListLayout->insertWidget(idx++, card);
    }
}

bool DeadlineCalendarWidget::eventFilter(QObject *object, QEvent *event) {
    if (object == grid->horizontalHeader()->viewport() && !monthView && event->type() == QEvent::MouseButtonDblClick) {
        auto mouse = static_cast<QMouseEvent *>(event);
        const int col = grid->horizontalHeader()->logicalIndexAt(mouse->position().toPoint());
        if (col >= 0) {
            const auto date = grid->horizontalHeaderItem(col)->data(Qt::UserRole).toDate();
            QList<int> ids;
            for (int i = 0; i < displayed.size(); ++i)
                if (displayed[i].isLabel() && displayed[i].due.toLocalTime().date() == date)
                    ids.append(i);
            if (mouse->position().y() >= 64 && !ids.isEmpty()) {
                const int row = int(mouse->position().y() - 66) / 22;
                if (row >= 0 && row < qMin(3, ids.size()) && !(row == 2 && ids.size() > 3))
                    showItems({ids[row]}, grid->horizontalHeader()->viewport()->mapToGlobal(mouse->position().toPoint()));
                else
                    showItems(ids, grid->horizontalHeader()->viewport()->mapToGlobal(mouse->position().toPoint()));
            } else {
                emit dateActivated(date);
            }
        }
        return true;
    }
    if (object == grid->viewport()) {
        if (event->type() == QEvent::ToolTip) {
            auto help = static_cast<QHelpEvent *>(event);
            if (!monthView) {
                rebuildWeekBlocks();
                for (const auto &blk : weekBlocks) {
                    if (blk.rect.contains(help->pos())) {
                        QStringList descriptions;
                        for (int id : blk.indexes) {
                            const auto &o = displayed.value(id);
                            descriptions.append((o.isInterval() ? o.start.toLocalTime().toString("HH:mm") + "–" : QString()) +
                                o.due.toLocalTime().toString("HH:mm") + " " + o.title + " · " + o.state());
                        }
                        QToolTip::showText(help->globalPos(), descriptions.join('\n'), grid->viewport(), blk.rect);
                        return true;
                    }
                }
            }
            const auto index = grid->indexAt(help->pos());
            if (index.isValid()) {
                const auto chips = monthCellLayoutForView(grid, index).chips;
                const auto titles = index.data(DetailsRole).toStringList();
                for (int i = 0; i < chips.size(); ++i)
                    if (chips[i].contains(help->pos())) {
                        QToolTip::showText(help->globalPos(), titles.value(i), grid->viewport(), chips[i]);
                        return true;
                    }
            }
        }
        if (event->type() == QEvent::Leave) {
            hoverIdentity.clear();
            highlight(selectedIdentity);
        }
        if (event->type() == QEvent::MouseButtonDblClick) {
            auto mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton) {
                if (!monthView)
                    setProperty("pendingWeekCreate", property("pendingWeekCreate").toULongLong() + 1);
                dragMode = DragNone;
                dragging = false;
                activateCell(grid->indexAt(mouse->position().toPoint()), mouse->position().toPoint());
                return true;
            }
        }
        if (event->type() == QEvent::MouseButtonPress) {
            const auto mouse = static_cast<QMouseEvent *>(event);
            const auto pos = mouse->position().toPoint();
            const auto index = grid->indexAt(pos);
            if (monthView && index.isValid()) {
                inspectedDate = index.data(DateRole).toDate();
                updateInspector();
                const auto layout = monthCellLayoutForView(grid, index);
                if (mouse->button() == Qt::LeftButton && layout.overflow.contains(pos)) {
                    activateCell(index, pos);
                    return true;
                }
            }
            QString id;
            TaskOccurrence hitItem;
            DragMode candidateMode = DragNone;
            if (!monthView) {
                rebuildWeekBlocks();
                for (const auto &pill : deadlinePills) {
                    if (mouse->button() == Qt::LeftButton && pill.rect.contains(pos)) {
                        cancelPendingWeekCreate();
                        dragMode = DragNone;
                        dragging = false;
                        showItems(pill.indexes, grid->viewport()->mapToGlobal(pos));
                        return true;
                    }
                }
                for (const auto &blk : weekBlocks) {
                    if (blk.indexes.size() != 1)
                        continue;
                    const auto item = displayed.value(blk.displayIndex);
                    if (!item.isDDL() || item.done || item.paused || item.deleted)
                        continue;
                    const QRect checkRect(blk.rect.right() - 15, blk.rect.top() + 3, 12, 12);
                    if (checkRect.contains(pos)) {
                        emit completeRequested(item);
                        return true;
                    }
                }
                for (const auto &blk : weekBlocks) {
                    if (blk.rect.contains(pos)) {
                        if (blk.indexes.size() > 1) {
                            if (mouse->button() != Qt::LeftButton)
                                return true;
                            cancelPendingWeekCreate();
                            dragMode = DragNone;
                            dragging = false;
                            selectedIdentity.clear();
                            hoverIdentity.clear();
                            highlight({});
                            showItems(blk.indexes, grid->viewport()->mapToGlobal(pos));
                            return true;
                        }
                        hitItem = displayed.value(blk.displayIndex);
                        id = hitItem.identity();
                        if (!hitItem.paused) {
                            if (hitItem.isDDL())
                                candidateMode = DragMove;
                            else if (pos.y() <= blk.rect.top() + 6)
                                candidateMode = DragResizeTop;
                            else if (pos.y() >= blk.rect.bottom() - 6)
                                candidateMode = DragResizeBottom;
                            else
                                candidateMode = DragMove;
                        }
                        break;
                    }
                }
            }
            if (id.isEmpty() && index.isValid()) {
                const auto chips = monthCellLayoutForView(grid, index).chips;
                const auto entries = index.data(EntriesRole).toList();
                for (int i = 0; i < chips.size(); ++i) {
                    if (chips[i].contains(pos)) {
                        hitItem = displayed.value(entries[i].toMap()["index"].toInt());
                        id = hitItem.identity();
                        if (!monthView && !hitItem.paused && hitItem.isDDL())
                            candidateMode = DragMove;
                        break;
                    }
                }
            }
            selectedIdentity = id;
            hoverIdentity = id;
            highlight(id.isEmpty() ? selectedIdentity : id);

            if (!monthView && mouse->button() == Qt::LeftButton) {
                dragPressPos = pos;
                dragging = false;
                int col = 0;
                const int m = minuteAtViewportPos(pos, &col);
                dragCol = col;
                dragDate = grid->horizontalHeaderItem(col) ? grid->horizontalHeaderItem(col)->data(Qt::UserRole).toDate() : anchor;
                if (candidateMode != DragNone) {
                    dragMode = candidateMode;
                    dragItem = hitItem;
                    dragStartMin = hitItem.isInterval() ? minutes(hitItem.start) : minutes(hitItem.due);
                    dragEndMin = hitItem.isInterval() ? qMax(dragStartMin + 15, minutes(hitItem.due)) : dragStartMin + 30;
                    dragDurationMin = qMax(15, dragEndMin - dragStartMin);
                    dragAnchorMin = m;
                } else if (id.isEmpty()) {
                    dragMode = DragCreate;
                    dragAnchorMin = m;
                    dragStartMin = m;
                    dragEndMin = qMin(1440, m + 30);
                } else {
                    dragMode = DragNone;
                }
            }
        }
        if (event->type() == QEvent::MouseMove) {
            const auto mouse = static_cast<QMouseEvent *>(event);
            const auto pos = mouse->position().toPoint();
            if (!monthView && (mouse->buttons() & Qt::LeftButton) && dragMode != DragNone) {
                if (!dragging && (pos - dragPressPos).manhattanLength() >= QApplication::startDragDistance())
                    dragging = true;
                if (dragging) {
                    int col = dragCol;
                    const int m = minuteAtViewportPos(pos, &col);
                    if (dragMode == DragCreate) {
                        dragStartMin = qMin(dragAnchorMin, m);
                        dragEndMin = qMax(dragAnchorMin, m);
                        if (dragEndMin - dragStartMin < 15)
                            dragEndMin = qMin(1440, dragStartMin + 15);
                    } else if (dragMode == DragResizeTop) {
                        dragStartMin = qBound(0, m, dragEndMin - 15);
                    } else if (dragMode == DragResizeBottom) {
                        dragEndMin = qBound(dragStartMin + 15, m, 1440);
                    } else if (dragMode == DragMove) {
                        dragCol = col;
                        if (grid->horizontalHeaderItem(col))
                            dragDate = grid->horizontalHeaderItem(col)->data(Qt::UserRole).toDate();
                        const int maxStart = qMax(0, 1440 - dragDurationMin);
                        dragStartMin = qBound(0, m, maxStart);
                        dragEndMin = dragStartMin + dragDurationMin;
                    }
                    grid->viewport()->update();
                    return true;
                }
            } else {
                const auto index = grid->indexAt(pos);
                QString id;
                Qt::CursorShape cursor = Qt::PointingHandCursor;
                if (!monthView) {
                    rebuildWeekBlocks();
                    for (const auto &blk : weekBlocks) {
                        if (blk.rect.contains(pos)) {
                            const auto &o = displayed.value(blk.displayIndex);
                            if (blk.indexes.size() == 1)
                                id = o.identity();
                            if (blk.indexes.size() == 1 && o.isInterval() && !o.paused && (pos.y() <= blk.rect.top() + 6 || pos.y() >= blk.rect.bottom() - 6))
                                cursor = Qt::SizeVerCursor;
                            break;
                        }
                    }
                }
                if (id.isEmpty() && index.isValid()) {
                    const auto chips = monthCellLayoutForView(grid, index).chips;
                    const auto entries = index.data(EntriesRole).toList();
                    for (int i = 0; i < chips.size(); ++i)
                        if (chips[i].contains(pos)) {
                            id = displayed.value(entries[i].toMap()["index"].toInt()).identity();
                            break;
                        }
                }
                grid->setCursor(cursor);
                hoverIdentity = id;
                highlight(id.isEmpty() ? selectedIdentity : id);
            }
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            const auto mouse = static_cast<QMouseEvent *>(event);
            if (!monthView && mouse->button() == Qt::LeftButton && dragMode != DragNone) {
                const bool wasDragging = dragging;
                const DragMode mode = dragMode;
                dragMode = DragNone;
                dragging = false;
                grid->viewport()->update();
                if (wasDragging) {
                    if (mode == DragCreate) {
                        emit intervalDraftRequested(dragDate, dragStartMin, qMin(1435, dragEndMin));
                    } else {
                        const int endMin = qMin(1439, dragEndMin);
                        const QDateTime newDue(dragDate, QTime(endMin / 60, endMin % 60));
                        const QDateTime newStart(dragDate, QTime(dragStartMin / 60, dragStartMin % 60));
                        emit rescheduleRequested(dragItem, dragItem.isInterval() ? newStart : QDateTime(), dragItem.isInterval() ? newDue : newStart);
                    }
                    return true;
                } else if (mode == DragCreate) {
                    const auto index = grid->indexAt(mouse->position().toPoint());
                    if (index.isValid()) {
                        const int minute = index.data(RowStartRole).toInt();
                        const auto date = index.data(DateRole).toDate();
                        const auto token = property("pendingWeekCreate").toULongLong() + 1;
                        setProperty("pendingWeekCreate", token);
                        QTimer::singleShot(QApplication::doubleClickInterval(), this, [this, date, minute, token] {
                            if (property("pendingWeekCreate").toULongLong() != token)
                                return;
                            if (minute == 23 * 60)
                                emit createRequested(date, 1439, "ddl");
                            else
                                emit intervalDraftRequested(date, minute, minute + 60);
                        });
                    }
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(object, event);
}

void DeadlineCalendarWidget::refresh() {
    updateInspectorVisibility();
    QDate first = monthView ? QDate(anchor.year(), anchor.month(), 1) : anchor;
    first = first.addDays(1 - first.dayOfWeek());
    const auto start = QDate(anchor.year(), anchor.month(), 1);
    const int monthRows = (start.dayOfWeek() - 1 + start.daysInMonth() + 6) / 7;
    const auto last = first.addDays(monthView ? monthRows * 7 - 1 : 6);
    const auto all = dept->occurrences(first, last);
    QByteArray signature;
    QDataStream sig(&signature, QIODevice::WriteOnly);
    sig << first << last << monthView << QDateTime::currentDateTime().toString("yyyyMMddHHmm")
        << filter.keywords << filter.tags << filter.calendarDDL << filter.calendarIntervals
        << filter.starred << filter.limitDates << filter.from << filter.to;
    sig << grid->font().toString();
    for (const auto &o : all)
        sig << o.identity() << o.title << o.note << o.tags << o.start << o.due << o.done << o.paused << o.priority << o.state();
    if (property("snapshot").toByteArray() == signature) {
        updateInspector();
        return;
    }
    setProperty("snapshot", signature);

    // Keep the time axis independent of event density and active filters.
    timeRows.clear();
    for (int hour = 0; hour < 24; ++hour)
        timeRows.append({hour * 60, (hour + 1) * 60});

    displayed.clear();
    QMap<QDate, QList<int>> byDate, labels;
    for (const auto &o : all) {
        if (!o.due.isValid() || o.deleted)
            continue;
        const int id = displayed.size();
        displayed.append(o);
        if (o.isLabel())
            labels[o.due.toLocalTime().date()].append(id);
        else
            byDate[o.due.toLocalTime().date()].append(id);
    }

    const auto selectedCell = grid->currentItem();
    const bool hadSelection = selectedCell && selectedCell->isSelected();
    const auto selectedDate = hadSelection ? selectedCell->data(DateRole).toDate() : QDate();
    const int selectedMinute = hadSelection ? selectedCell->data(RowStartRole).toInt() : -1;
    const int scroll = grid->verticalScrollBar()->value();

    grid->setUpdatesEnabled(false);
    grid->clear();
    const int rows = monthView ? monthRows : timeRows.size();
    grid->setRowCount(rows);
    grid->horizontalHeader()->setSectionsClickable(!monthView);
    grid->verticalHeader()->setVisible(!monthView);
    grid->verticalHeader()->setMinimumSectionSize(28);
    grid->verticalHeader()->setSectionResizeMode(monthView ? QHeaderView::Stretch : QHeaderView::Fixed);

    const QStringList weekdays{"周一", "周二", "周三", "周四", "周五", "周六", "周日"};
    int maxLabels = 0;
    for (int col = 0; col < 7; ++col) {
        const auto date = first.addDays(col);
        auto head = new QTableWidgetItem(monthView ? weekdays[col] : weekdays[col] + "\n" + QString::number(date.day()));
        head->setData(Qt::UserRole, date);
        QStringList texts;
        for (int id : labels[date])
            texts.append(displayed[id].title);
        head->setData(LabelsRole, texts);
        head->setToolTip(date.toString("yyyy-MM-dd") + "\n" + texts.join('\n'));
        grid->setHorizontalHeaderItem(col, head);
        maxLabels = qMax(maxLabels, qMin(3, texts.size()));
    }
    const int allDayHeight = qMax(30, 22 * qMin(3, maxLabels));
    grid->horizontalHeader()->setFixedHeight(monthView ? 38 : 66 + allDayHeight);

    const WeekLayout::Metrics metrics{qMax(22, QFontMetrics(grid->font()).height() + 6), 3, 7};
    const auto nowDt = QDateTime::currentDateTime();
    for (int row = 0; row < rows; ++row) {
        const int low = monthView ? 0 : timeRows[row].first, high = monthView ? 1440 : timeRows[row].second;
        if (!monthView) {
            const auto time = [](int minute) { return QString("%1:00").arg(minute / 60, 2, 10, QChar('0')); };
            grid->setVerticalHeaderItem(row, new QTableWidgetItem(time(low)));
        }
        struct Node {
            int id, time, endpoint;
            QString caption;
        };
        QList<Node> columns[7];
        for (int col = 0; col < 7; ++col) {
            const auto date = first.addDays(monthView ? row * 7 + col : col);
            auto &nodes = columns[col];
            for (int id : byDate[date]) {
                const auto &o = displayed[id];
                const auto prefix = (o.priority ? QString("★ ") : QString()) + (o.done ? QString("✓ ") : QString()) + o.title + (o.paused ? "（暂停）" : "");
                if (monthView) {
                    if (CalendarRules::matches(o, filter))
                        nodes.append({id, minutes(o.due), 0, prefix});
                } else if (o.isInterval()) {
                    if (minutes(o.start) >= low && minutes(o.start) < high)
                        nodes.append({id, minutes(o.start), 0, o.start.toLocalTime().toString("HH:mm") + "–" + o.due.toLocalTime().toString("HH:mm") + " · " + prefix + " · " + o.state()});
                } else if (minutes(o.due) >= low && minutes(o.due) < high) {
                    nodes.append({id, minutes(o.due), 0, o.due.toLocalTime().toString("HH:mm") + " · " + prefix});
                }
            }
            std::sort(nodes.begin(), nodes.end(), [this](const auto &a, const auto &b) {
                if (a.time != b.time)
                    return a.time < b.time;
                const auto aid = displayed[a.id].identity(), bid = displayed[b.id].identity();
                return aid == bid ? a.endpoint < b.endpoint : aid < bid;
            });
        }
        const int height = qMax(60, 2 * metrics.lineHeight + 8);
        if (!monthView)
            grid->setRowHeight(row, height);

        for (int col = 0; col < 7; ++col) {
            const auto date = first.addDays(monthView ? row * 7 + col : col);
            const auto &nodes = columns[col];
            QVector<int> nodeMinutes;
            for (const auto &node : nodes)
                nodeMinutes.append(node.time);
            const auto tops = monthView ? QVector<int>() : WeekLayout::textTops(int(nodes.size()), metrics);
            QStringList titles, details, labelTexts;
            QVariantList entries, chipStyles;
            for (int i = 0; i < nodes.size(); ++i) {
                const auto &node = nodes[i];
                const auto &o = displayed[node.id];
                if (!CalendarRules::matches(o, filter))
                    continue;
                titles.append(o.title);
                details.append(node.caption);
                const int styleCode = o.done ? 3 : o.isInterval() ? 2 : (o.isDDL() && o.due <= nowDt) ? 1 : 0;
                chipStyles.append(styleCode);
                QVariantMap entry{{"index", node.id}, {"minute", node.time}, {"endpoint", node.endpoint}, {"isInterval", o.isInterval()}};
                if (!monthView) {
                    entry["top"] = tops[i];
                    entry["height"] = metrics.lineHeight;
                }
                entries.append(entry);
            }
            for (int id : labels[date])
                labelTexts.append(displayed[id].title);

            auto cell = new QTableWidgetItem;
            cell->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            cell->setData(DateRole, date);
            cell->setData(TitlesRole, titles);
            cell->setData(DetailsRole, details);
            cell->setData(ChipStylesRole, chipStyles);
            cell->setData(CountRole, entries.size());
            cell->setData(MonthRole, monthView);
            cell->setData(EntriesRole, entries);
            cell->setData(LabelsRole, labelTexts);
            cell->setData(RowStartRole, low);
            cell->setData(RowEndRole, high);
            cell->setText(date.toString("yyyy-MM-dd") + "\n" + details.join('\n'));
            if (monthView) {
                const auto alm = CalendarAlmanac::instance()->dayInfo(date);
                cell->setData(AlmanacSubtitleRole, alm.subtitle());
                cell->setData(AlmanacHighlightRole, alm.isHighlight());
                cell->setData(AlmanacStatutoryRole, alm.statutoryState);
            }
            const auto now = QTime::currentTime();
            const int currentMinute = now.hour() * 60 + now.minute();
            if (!monthView && date == QDate::currentDate() && currentMinute >= low && currentMinute < high)
                cell->setData(NowLineRole, WeekLayout::insertionY(nodeMinutes, currentMinute, metrics));

            const bool outside = monthView && date.month() != anchor.month();
            const bool selectedMonthDate = monthView && date == selectedDate;
            const auto background = selectedMonthDate ? UiPalette::tint(UiPalette::Calendar,.08)
                                : outside ? UiPalette::Base : UiPalette::Surface;
            cell->setBackground(background);
            cell->setForeground(UiPalette::color(outside ? "#666d78" : "#d0d0d0"));
            cell->setToolTip(date.toString("yyyy-MM-dd") + "\n" + labelTexts.join('\n') + "\n" + details.join('\n') +
                             "\n双击事务查看详情；双击空白查看" + (monthView ? "该周" : "当天日程"));
            grid->setItem(row, col, cell);
            if (date == selectedDate && (monthView || (selectedMinute >= low && selectedMinute < high)))
                grid->setCurrentCell(row, col, QItemSelectionModel::ClearAndSelect);
        }
    }
    grid->setUpdatesEnabled(true);
    grid->horizontalHeader()->viewport()->update();
    rebuildWeekBlocks();
    highlight(selectedIdentity);
    updateInspector();
    if (!monthView && scrollPending) {
        const int target = qBound(0, QTime::currentTime().hour() - 1, 23);
        QTimer::singleShot(0, this, [this, target] {
            if (!monthView && target < grid->rowCount())
                grid->scrollToItem(grid->item(target, 0), QAbstractItemView::PositionAtTop);
        });
    } else {
        grid->verticalScrollBar()->setValue(scroll);
    }
    scrollPending = false;
}

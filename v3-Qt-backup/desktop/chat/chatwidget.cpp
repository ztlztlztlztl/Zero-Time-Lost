#include "chatwidget.h"

#include "cloudconnection.h"
#include "pageheader.h"
#include "uipalette.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QString briefValue(const QJsonValue &value) {
    if (value.isString())
        return value.toString().trimmed();
    if (value.isDouble())
        return QString::number(value.toDouble(), 'g', 15);
    if (value.isBool())
        return value.toBool() ? QStringLiteral("是") : QStringLiteral("否");
    return {};
}

QString briefWeatherText(const QJsonValue &value) {
    if (value.isString())
        return value.toString().trimmed();
    if (!value.isObject())
        return {};

    const auto weather = value.toObject();
    QStringList parts;
    const auto city = briefValue(weather.value("city"));
    const auto condition = briefValue(weather.value("weather"));
    const auto temperature = briefValue(weather.value("temperature"));
    const auto direction = briefValue(weather.value("winddirection"));
    const auto power = briefValue(weather.value("windpower"));
    if (!city.isEmpty())
        parts.append(city);
    if (!condition.isEmpty())
        parts.append(condition);
    if (!temperature.isEmpty())
        parts.append(temperature + QChar(0x00b0) + QLatin1String("C"));
    if (!direction.isEmpty() || !power.isEmpty())
        parts.append(direction + (direction.isEmpty() || power.isEmpty() ? QString() : QStringLiteral("风 ")) + power + QStringLiteral("级"));
    return parts.join(QStringLiteral(" · "));
}

QString briefLabelsText(const QJsonValue &value) {
    if (!value.isArray())
        return {};
    QStringList labels;
    for (const auto &label : value.toArray()) {
        const auto text = briefValue(label);
        if (text.isEmpty())
            return {};
        labels.append(text);
    }
    return labels.isEmpty() ? QStringLiteral("无") : labels.join(QStringLiteral("、"));
}

QLabel *createEmptyState(QWidget *parent) {
    auto *label = new QLabel("发送「帮助」查看可用指令", parent);
    if (CloudConnection::enabled()) {
        CloudConnection::instance()->requestMethod(
            "GET", "/v1/agent/capabilities", {},
            [guard = QPointer<QLabel>(label)](const QJsonObject &obj, const QString &error) {
                if (!guard || !error.isEmpty()) return;
                QStringList examples;
                for (const auto &value : obj.value("examples").toArray())
                    examples.append(value.toString());
                examples.append(QStringLiteral("帮助"));
                guard->setText(examples.join(QLatin1Char('\n')));
            });
    }
    label->setObjectName("chatEmptyState");
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(false);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setStyleSheet(QString("color: %1; background: transparent;").arg(UiPalette::Muted.name()));
    return label;
}

} // namespace

ChatWidget::ChatWidget(QWidget *parent) : QWidget(parent) {
    setObjectName("chatPage");
    setAttribute(Qt::WA_StyledBackground, true);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(24, 0, 24, 14);
    root->setSpacing(12);

    auto *header = new QHBoxLayout();
    auto *provider = new QLabel("DeepSeek", this);
    provider->setObjectName("chatProviderPill");
    provider->setStyleSheet(QString("color: %1; background: %2; border: 1px solid %3; border-radius: 99px; padding: 4px 10px; font-size: 12px;")
                                .arg(UiPalette::Chat.name(), UiPalette::tint(UiPalette::Chat).name(), UiPalette::tint(UiPalette::Chat, .45).name()));
    m_briefBtn = new QPushButton("每日简报", this);
    m_briefBtn->setObjectName("chatDailyBrief");
    m_clearBtn = new QPushButton("清空对话", this);
    m_clearBtn->setObjectName("chatClear");
    header->setSpacing(10);
    header->addWidget(provider);
    header->addStretch();
    header->addWidget(m_briefBtn);
    header->addWidget(m_clearBtn);
    addPageHeader(root, "Chat", header);

    auto *readingRow = new QHBoxLayout();
    readingRow->setSpacing(0);
    readingRow->addStretch();
    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName("chatScroll");
    m_scroll->setWidgetResizable(true);
    m_scroll->setMaximumWidth(760);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_listHost = new QWidget(m_scroll);
    m_listLayout = new QVBoxLayout(m_listHost);
    m_listLayout->setContentsMargins(4, 4, 4, 4);
    m_listLayout->setSpacing(8);
    m_listLayout->addWidget(createEmptyState(m_listHost));
    m_listLayout->addStretch();
    m_scroll->setWidget(m_listHost);
    readingRow->addWidget(m_scroll, 1);
    readingRow->addStretch();
    root->addLayout(readingRow, 1);

    m_cardHost = new QFrame(this);
    m_cardHost->setObjectName("pendingActionCard");
    m_cardHost->setStyleSheet(
        QString("#pendingActionCard { border: 1px solid %1; border-left: 4px solid %1; border-radius: 8px; background: %2; padding: 8px; }")
            .arg(UiPalette::Chat.name(), UiPalette::Surface.name()));
    auto *cardLayout = new QVBoxLayout(m_cardHost);
    cardLayout->setContentsMargins(12, 10, 12, 10);
    cardLayout->setSpacing(8);
    auto *cardHeading = new QLabel("待确认操作", m_cardHost);
    cardHeading->setStyleSheet(QString("color: %1; font-weight: 600;").arg(UiPalette::Chat.name()));
    m_cardSummary = new QLabel(m_cardHost);
    m_cardSummary->setObjectName("pendingActionSummary");
    m_cardSummary->setWordWrap(true);
    m_cardSummary->setStyleSheet(QString("color: %1; background: %2; border: 1px solid %3; border-radius: 6px; padding: 10px 12px;")
                                     .arg(UiPalette::Text.name(), UiPalette::tint(UiPalette::Chat).name(), UiPalette::tint(UiPalette::Chat, .45).name()));
    auto *actions = new QHBoxLayout();
    actions->addStretch();
    m_confirmBtn = new QPushButton("确认执行", m_cardHost);
    m_confirmBtn->setObjectName("chatConfirmAction");
    m_cancelBtn = new QPushButton("取消", m_cardHost);
    m_cancelBtn->setObjectName("chatCancelAction");
    actions->addWidget(m_confirmBtn);
    actions->addWidget(m_cancelBtn);
    cardLayout->addWidget(cardHeading);
    cardLayout->addWidget(m_cardSummary);
    cardLayout->addLayout(actions);
    m_cardHost->hide();
    root->addWidget(m_cardHost);

    auto *dockRow = new QHBoxLayout();
    dockRow->setSpacing(0);
    dockRow->addStretch();
    auto *dock = new QFrame(this);
    dock->setObjectName("chatInputDock");
    dock->setMaximumWidth(760);
    dock->setFrameShape(QFrame::NoFrame);
    dock->setStyleSheet(QString("#chatInputDock { background: %1; border: 1px solid %2; border-radius: 14px; }")
                            .arg(UiPalette::Surface.name(), UiPalette::Line.name()));
    auto *inputRow = new QHBoxLayout(dock);
    inputRow->setContentsMargins(10, 10, 10, 10);
    inputRow->setSpacing(6);
    m_input = new QLineEdit(dock);
    m_input->setObjectName("chatInput");
    m_input->setPlaceholderText("输入指令，例如：明天下午3点开会、记个纸条、静音 newsletter@example.com ...");
    m_input->setStyleSheet("background: transparent; border: 0; padding: 7px 11px;");
    m_sendBtn = new QPushButton("发送 ↑", dock);
    m_sendBtn->setObjectName("chatSend");
    inputRow->addWidget(m_input, 1);
    inputRow->addWidget(m_sendBtn);
    dockRow->addWidget(dock, 1);
    dockRow->addStretch();
    root->addLayout(dockRow);

    connect(CloudConnection::instance(), &CloudConnection::settingsChanged, this, &ChatWidget::resetSession);
    connect(m_sendBtn, &QPushButton::clicked, this, &ChatWidget::sendMessage);
    connect(m_input, &QLineEdit::returnPressed, this, &ChatWidget::sendMessage);
    connect(m_briefBtn, &QPushButton::clicked, this, &ChatWidget::requestDailyBrief);
    connect(m_clearBtn, &QPushButton::clicked, this, &ChatWidget::clearHistory);
    connect(m_confirmBtn, &QPushButton::clicked, this, [this]() { handleActionDecision(m_pendingActionId, true); });
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() { handleActionDecision(m_pendingActionId, false); });
}

void ChatWidget::setBusy(bool busy) {
    m_busy = busy;
    m_clearBtn->setEnabled(!busy);
    m_sendBtn->setEnabled(!busy);
    m_briefBtn->setEnabled(!busy);
    m_input->setEnabled(!busy);
    m_confirmBtn->setEnabled(!busy && !m_actionSubmitting);
    m_cancelBtn->setEnabled(!busy && !m_actionSubmitting);
}

void ChatWidget::appendBubble(const QString &role, const QString &text) {
    if (auto *emptyState = m_listHost->findChild<QLabel *>("chatEmptyState")) {
        m_listLayout->removeWidget(emptyState);
        delete emptyState;
    }
    auto *row = new QHBoxLayout();
    auto *label = new QLabel(text, m_listHost);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setMaximumWidth(720);
    if (role == "user") {
        label->setStyleSheet(QString("background: %1; color: %2; border: 1px solid %3; border-radius: 12px; padding: 12px 15px;").arg(UiPalette::tint(UiPalette::Chat).name(), UiPalette::Text.name(), UiPalette::tint(UiPalette::Chat,.45).name()));
        row->addStretch();
        row->addWidget(label);
    } else {
        label->setStyleSheet(QString("background: %1; color: %2; border-radius: 12px; padding: 12px 15px;").arg(UiPalette::Surface.name(), UiPalette::Text.name()));
        row->addWidget(label);
        row->addStretch();
    }
    const int idx = qMax(0, m_listLayout->count() - 1);
    m_listLayout->insertLayout(idx, row);
    QTimer::singleShot(10, this, [this]() {
        m_scroll->verticalScrollBar()->setValue(m_scroll->verticalScrollBar()->maximum());
    });
}

bool ChatWidget::appendBriefCard(const QJsonObject &brief) {
    const auto weather = briefWeatherText(brief.value("weather"));
    const auto labels = briefLabelsText(brief.value("labels"));
    const auto ddl = brief.value("ddl").toObject();
    const auto unread = brief.value("unreadCount");
    if (weather.isEmpty() || labels.isEmpty() || ddl.isEmpty() || !ddl.value("total").isDouble() ||
        !ddl.value("unfinished").isDouble() || !ddl.value("overdueBeforeToday").isDouble() || !unread.isDouble())
        return false;

    if (auto *emptyState = m_listHost->findChild<QLabel *>("chatEmptyState")) {
        m_listLayout->removeWidget(emptyState);
        delete emptyState;
    }

    auto *card = new QFrame(m_listHost);
    card->setObjectName("dailyBriefCard");
    card->setStyleSheet(QString("#dailyBriefCard { background: %1; border: 1px solid %2; border-radius: 11px; }")
                            .arg(UiPalette::Surface.name(), UiPalette::Line.name()));
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(16, 14, 16, 14);
    cardLayout->setSpacing(8);

    auto *heading = new QLabel(QStringLiteral("每日简报"), card);
    heading->setStyleSheet(QString("color: %1; font-weight: 600; font-size: 15px;").arg(UiPalette::Text.name()));
    cardLayout->addWidget(heading);
    const auto date = briefValue(brief.value("date"));
    if (!date.isEmpty()) {
        auto *dateLabel = new QLabel(date, card);
        dateLabel->setStyleSheet(QString("color: %1; font-size: 12px;").arg(UiPalette::Muted.name()));
        cardLayout->addWidget(dateLabel);
    }

    const auto total = QString::number(ddl.value("total").toInt());
    const auto unfinished = QString::number(ddl.value("unfinished").toInt());
    const auto overdue = QString::number(ddl.value("overdueBeforeToday").toInt());
    const QStringList values{
        weather,
        labels,
        QStringLiteral("今日共 %1 个，未完成 %2 个，另有 %3 个往日逾期").arg(total, unfinished, overdue),
        QStringLiteral("还有 %1 封非静音未读邮件").arg(QString::number(unread.toInt()))};
    const QColor colors[]{UiPalette::Home, UiPalette::Note, UiPalette::Calendar, UiPalette::Mail};
    const QStringList names{QStringLiteral("天气"), QStringLiteral("今日标签"), QStringLiteral("DDL"), QStringLiteral("邮件")};
    for (int i = 0; i < values.size(); ++i) {
        auto *row = new QHBoxLayout();
        row->setSpacing(8);
        auto *name = new QLabel(QStringLiteral("●  ") + names.at(i), card);
        name->setFixedWidth(76);
        name->setStyleSheet(QString("color: %1;").arg(colors[i].name()));
        auto *value = new QLabel(values.at(i), card);
        value->setWordWrap(true);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        value->setStyleSheet(QString("color: %1;").arg(UiPalette::Text.name()));
        row->addWidget(name, 0, Qt::AlignTop);
        row->addWidget(value, 1);
        cardLayout->addLayout(row);
    }

    const int idx = qMax(0, m_listLayout->count() - 1);
    m_listLayout->insertWidget(idx, card);
    QTimer::singleShot(10, this, [this]() {
        m_scroll->verticalScrollBar()->setValue(m_scroll->verticalScrollBar()->maximum());
    });
    return true;
}

void ChatWidget::showPendingCard(const QJsonObject &action) {
    ++m_pendingRevision;
    m_pendingActionId = action.value("id").toString();
    m_cardSummary->setText(action.value("summary").toString());
    m_cardHost->setVisible(!m_pendingActionId.isEmpty());
}

void ChatWidget::clearPendingCard() {
    ++m_pendingRevision;
    m_pendingActionId.clear();
    m_cardHost->hide();
}

void ChatWidget::renderMessages() {
    while (m_listLayout->count() > 1) {
        auto *item = m_listLayout->takeAt(0);
        if (item->widget()) delete item->widget();
        else if (item->layout()) {
            while (auto *child = item->layout()->takeAt(0)) { delete child->widget(); delete child; }
        }
        delete item;
    }
    for (const auto &value : m_messages) {
        const auto msg = value.toObject();
        if (!appendBriefCard(msg.value("brief").toObject()))
            appendBubble(msg.value("role").toString(), msg.value("content").toString());
    }
    if (m_messages.isEmpty()) m_listLayout->insertWidget(0, createEmptyState(m_listHost));
}

void ChatWidget::upsertMessage(const QJsonObject &message) {
    const auto id = message.value("id").toString();
    for (int i = 0; !id.isEmpty() && i < m_messages.size(); ++i) {
        if (m_messages.at(i).toObject().value("id").toString() == id) {
            m_messages.replace(i, message); return;
        }
    }
    m_messages.append(message);
}

void ChatWidget::resetSession() {
    ++m_session; ++m_historyRequest; ++m_pendingRevision; ++m_operation;
    m_actionSubmitting = false;
    setBusy(false);
    clearPendingCard();
    m_messages = {};
    renderMessages();
}

void ChatWidget::refreshPendingAction() {
    if (m_actionSubmitting)
        return;
    const quint64 revision = ++m_pendingRevision, session = m_session;
    CloudConnection::instance()->requestMethod(
        "GET", "/v1/agent/actions/pending", {},
        [guard = QPointer<ChatWidget>(this), revision, session](const QJsonObject &obj, const QString &error) {
            if (!guard || guard->m_session != session || !error.isEmpty() || guard->m_pendingRevision != revision || guard->m_actionSubmitting)
                return;
            const auto pending = obj.value("pendingAction");
            if (pending.isNull())
                guard->clearPendingCard();
            else if (pending.isObject() && !pending.toObject().value("id").toString().isEmpty())
                guard->showPendingCard(pending.toObject());
        });
}

void ChatWidget::refreshHistory() {
    if (!CloudConnection::enabled())
        return;
    refreshPendingAction();
    const auto session = m_session, request = ++m_historyRequest;
    const QJsonArray before = m_messages;
    CloudConnection::instance()->requestMethod(
        "GET", "/v1/agent/history?limit=50", {},
        [guard = QPointer<ChatWidget>(this), session, request, before](const QJsonObject &obj, const QString &error) {
            if (!guard || guard->m_session != session || guard->m_historyRequest != request) return;
            if (!error.isEmpty()) return;
            const auto current = guard->m_messages;
            guard->m_messages = obj.value("messages").toArray();
            for (const auto &value : current) {
                const auto msg = value.toObject();
                const auto id = msg.value("id").toString();
                bool existed = false;
                for (const auto &old : before) if (old.toObject().value("id").toString() == id) { existed = true; break; }
                if (!existed || id.startsWith("local:")) guard->upsertMessage(msg);
            }
            guard->renderMessages();
        });
}

void ChatWidget::sendMessage() {
    const QString text = m_input->text().trimmed();
    if (text.isEmpty() || m_busy)
        return;
    if (!CloudConnection::enabled()) {
        appendBubble("assistant", "请先在设置 -> 云端同步中启用并配置个人云端。");
        return;
    }
    m_input->clear();
    const QString localId = QString("local:%1").arg(++m_localId);
    upsertMessage(QJsonObject{{"id", localId}, {"role", "user"}, {"content", text}});
    renderMessages();
    setBusy(true);
    const auto session = m_session, operation = ++m_operation;
    const quint64 revision = ++m_pendingRevision;
    CloudConnection::instance()->requestMethod(
        "POST", "/v1/agent/chat", QJsonObject{{"message", text}},
        [guard = QPointer<ChatWidget>(this), revision, session, operation, localId](const QJsonObject &obj, const QString &error) {
            if (!guard || guard->m_session != session || guard->m_operation != operation) return;
            guard->setBusy(false);
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "请求失败：" + error);
                return;
            }
            for (int i = 0; i < guard->m_messages.size(); ++i)
                if (guard->m_messages.at(i).toObject().value("id").toString() == localId) { guard->m_messages.removeAt(i); break; }
            guard->upsertMessage(obj.value("userMessage").toObject());
            guard->upsertMessage(obj.value("assistantMessage").toObject());
            guard->renderMessages();
            if (guard->m_pendingRevision != revision)
                return;
            const auto pending = obj.value("pendingAction").toObject();
            if (!pending.isEmpty())
                guard->showPendingCard(pending);
            else
                guard->refreshPendingAction();
        });
}

void ChatWidget::handleActionDecision(const QString &actionId, bool confirm) {
    if (actionId.isEmpty() || !CloudConnection::enabled() || m_busy)
        return;
    const QString path = QString("/v1/agent/actions/%1/%2").arg(actionId, confirm ? "confirm" : "cancel");
    m_actionSubmitting = true;
    setBusy(true);
    const auto session = m_session, operation = ++m_operation;
    m_confirmBtn->setEnabled(false);
    m_cancelBtn->setEnabled(false);
    const quint64 revision = ++m_pendingRevision;
    CloudConnection::instance()->requestMethod(
        "POST", path, QJsonObject{},
        [guard = QPointer<ChatWidget>(this), revision, session, operation](const QJsonObject &obj, const QString &error) {
            if (!guard || guard->m_session != session || guard->m_operation != operation) return;
            guard->m_actionSubmitting = false;
            guard->setBusy(false);
            guard->m_confirmBtn->setEnabled(true);
            guard->m_cancelBtn->setEnabled(true);
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "操作失败：" + error);
                if (guard->m_pendingRevision == revision)
                    guard->refreshPendingAction();
                return;
            }
            const QString status = obj.value("status").toString();
            if (status == "confirmed" || status == "cancelled") {
                guard->appendBubble("assistant", (status == "confirmed" ? "已确认并执行：" : "已取消：") + obj.value("summary").toString());
                if (guard->m_pendingRevision == revision)
                    guard->clearPendingCard();
                if (status == "confirmed")
                    emit CloudConnection::instance()->syncRequested();
            } else {
                guard->appendBubble("assistant", "操作结果无效，请刷新后重试。");
                if (guard->m_pendingRevision == revision)
                    guard->refreshPendingAction();
            }
        });
}

void ChatWidget::requestDailyBrief() {
    if (m_busy) return;
    if (!CloudConnection::enabled()) {
        appendBubble("assistant", "请先在设置 -> 云端同步中启用并配置个人云端。");
        return;
    }
    setBusy(true);
    const auto session = m_session, operation = ++m_operation;
    CloudConnection::instance()->requestMethod(
        "POST", "/v1/agent/daily-brief", QJsonObject{},
        [guard = QPointer<ChatWidget>(this), session, operation](const QJsonObject &obj, const QString &error) {
            if (!guard || guard->m_session != session || guard->m_operation != operation) return;
            guard->setBusy(false);
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "生成每日简报失败：" + error);
                return;
            }
            if (obj.value("message").isObject()) {
                guard->upsertMessage(obj.value("message").toObject());
                guard->renderMessages();
            } else if (!guard->appendBriefCard(obj.value("brief").toObject())) {
                guard->appendBubble("assistant", obj.value("content").toString(obj.value("brief").toString()));
            }
        });
}

void ChatWidget::clearHistory() {
    if (!CloudConnection::enabled() || m_busy)
        return;
    if (QMessageBox::question(this, "清空聊天历史", "确定清空所有设备的聊天历史？待确认操作会保留。",
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    if (m_busy) return;
    ++m_session; ++m_historyRequest; ++m_pendingRevision;
    const auto session = m_session, operation = ++m_operation;
    setBusy(true);
    CloudConnection::instance()->requestMethod(
        "DELETE", "/v1/agent/history", QJsonObject{},
        [guard = QPointer<ChatWidget>(this), session, operation](const QJsonObject &, const QString &error) {
            if (!guard || guard->m_session != session || guard->m_operation != operation) return;
            guard->setBusy(false);
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "清空聊天历史失败：" + error);
                return;
            }
            guard->m_messages = {};
            guard->renderMessages();
            guard->refreshHistory();
        });
}

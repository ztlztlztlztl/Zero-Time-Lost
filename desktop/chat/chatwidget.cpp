#include "chatwidget.h"

#include "cloudconnection.h"
#include "pageheader.h"
#include "uipalette.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QLabel *createEmptyState(QWidget *parent) {
    auto *label = new QLabel(
        "明天下午五点前交报告\n"
        "周五两点到三点开组会\n"
        "记一条纸条，标题是读书清单\n"
        "收藏网址 https://example.org\n"
        "静音来自 news@example.org 的邮件\n"
        "联网查一下今天的科技新闻\\n"
        "帮助",
        parent);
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

    connect(m_sendBtn, &QPushButton::clicked, this, &ChatWidget::sendMessage);
    connect(m_input, &QLineEdit::returnPressed, this, &ChatWidget::sendMessage);
    connect(m_briefBtn, &QPushButton::clicked, this, &ChatWidget::requestDailyBrief);
    connect(m_clearBtn, &QPushButton::clicked, this, &ChatWidget::clearHistory);
    connect(m_confirmBtn, &QPushButton::clicked, this, [this]() { handleActionDecision(m_pendingActionId, true); });
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() { handleActionDecision(m_pendingActionId, false); });
}

void ChatWidget::setBusy(bool busy) {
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

void ChatWidget::refreshPendingAction() {
    if (m_actionSubmitting)
        return;
    const quint64 revision = ++m_pendingRevision;
    CloudConnection::instance()->requestMethod(
        "GET", "/v1/agent/actions/pending", {},
        [guard = QPointer<ChatWidget>(this), revision](const QJsonObject &obj, const QString &error) {
            if (!guard || !error.isEmpty() || guard->m_pendingRevision != revision || guard->m_actionSubmitting)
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
    CloudConnection::instance()->requestMethod(
        "GET", "/v1/agent/history?limit=50", {},
        [guard = QPointer<ChatWidget>(this)](const QJsonObject &obj, const QString &error) {
            if (!guard)
                return;
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "刷新聊天历史失败：" + error);
                return;
            }
            while (guard->m_listLayout->count() > 1) {
                auto *item = guard->m_listLayout->takeAt(0);
                if (item->widget()) {
                    delete item->widget();
                } else if (item->layout()) {
                    while (auto *child = item->layout()->takeAt(0)) {
                        delete child->widget();
                        delete child;
                    }
                }
                delete item;
            }
            const auto messages = obj.value("messages").toArray();
            for (const auto &v : messages) {
                const auto msg = v.toObject();
                guard->appendBubble(msg.value("role").toString(), msg.value("content").toString());
            }
            if (messages.isEmpty())
                guard->m_listLayout->insertWidget(0, createEmptyState(guard->m_listHost));
        });
}

void ChatWidget::sendMessage() {
    const QString text = m_input->text().trimmed();
    if (text.isEmpty())
        return;
    if (!CloudConnection::enabled()) {
        appendBubble("assistant", "请先在设置 -> 云端同步中启用并配置个人云端。");
        return;
    }
    m_input->clear();
    appendBubble("user", text);
    setBusy(true);
    const quint64 revision = ++m_pendingRevision;
    CloudConnection::instance()->requestMethod(
        "POST", "/v1/agent/chat", QJsonObject{{"message", text}},
        [guard = QPointer<ChatWidget>(this), revision](const QJsonObject &obj, const QString &error) {
            if (!guard)
                return;
            guard->setBusy(false);
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "请求失败：" + error);
                return;
            }
            const auto bot = obj.value("assistantMessage").toObject();
            guard->appendBubble("assistant", bot.value("content").toString());
            if (guard->m_pendingRevision != revision)
                return;
            const auto pending = obj.value("pendingAction").toObject();
            if (!pending.isEmpty())
                guard->showPendingCard(pending);
            else
                guard->clearPendingCard();
        });
}

void ChatWidget::handleActionDecision(const QString &actionId, bool confirm) {
    if (actionId.isEmpty() || !CloudConnection::enabled() || m_actionSubmitting)
        return;
    const QString path = QString("/v1/agent/actions/%1/%2").arg(actionId, confirm ? "confirm" : "cancel");
    m_actionSubmitting = true;
    m_confirmBtn->setEnabled(false);
    m_cancelBtn->setEnabled(false);
    const quint64 revision = ++m_pendingRevision;
    CloudConnection::instance()->requestMethod(
        "POST", path, QJsonObject{},
        [guard = QPointer<ChatWidget>(this), revision](const QJsonObject &obj, const QString &error) {
            if (!guard)
                return;
            guard->m_actionSubmitting = false;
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
    if (!CloudConnection::enabled()) {
        appendBubble("assistant", "请先在设置 -> 云端同步中启用并配置个人云端。");
        return;
    }
    setBusy(true);
    CloudConnection::instance()->requestMethod(
        "POST", "/v1/agent/daily-brief", QJsonObject{},
        [guard = QPointer<ChatWidget>(this)](const QJsonObject &obj, const QString &error) {
            if (!guard)
                return;
            guard->setBusy(false);
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "生成每日简报失败：" + error);
                return;
            }
            guard->appendBubble("assistant", obj.value("brief").toString());
        });
}

void ChatWidget::clearHistory() {
    if (!CloudConnection::enabled())
        return;
    const quint64 revision = ++m_pendingRevision;
    CloudConnection::instance()->requestMethod(
        "DELETE", "/v1/agent/history", QJsonObject{},
        [guard = QPointer<ChatWidget>(this), revision](const QJsonObject &, const QString &error) {
            if (!guard)
                return;
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "清空聊天历史失败：" + error);
                return;
            }
            if (guard->m_pendingRevision == revision)
                guard->clearPendingCard();
            guard->refreshHistory();
        });
}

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

ChatWidget::ChatWidget(QWidget *parent) : QWidget(parent) {
    setObjectName("chatPage");
    setAttribute(Qt::WA_StyledBackground, true);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(24, 16, 24, 14);
    root->setSpacing(12);
    addPageHeader(root, "Chat");

    auto *header = new QHBoxLayout();
    m_briefBtn = new QPushButton("每日简报", this);
    m_briefBtn->setObjectName("chatDailyBrief");
    m_clearBtn = new QPushButton("清空对话", this);
    m_clearBtn->setObjectName("chatClear");
    header->addStretch();
    header->addWidget(m_briefBtn);
    header->addWidget(m_clearBtn);
    root->addLayout(header);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName("chatScroll");
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_listHost = new QWidget(m_scroll);
    m_listLayout = new QVBoxLayout(m_listHost);
    m_listLayout->setContentsMargins(4, 4, 4, 4);
    m_listLayout->setSpacing(8);
    m_listLayout->addStretch();
    m_scroll->setWidget(m_listHost);
    root->addWidget(m_scroll, 1);

    m_cardHost = new QFrame(this);
    m_cardHost->setObjectName("pendingActionCard");
    m_cardHost->setStyleSheet(
        QString("#pendingActionCard { border: 1px solid %1; border-radius: 8px; background: %2; padding: 8px; }").arg(UiPalette::Chat.name(), UiPalette::tint(UiPalette::Chat).name()));
    auto *cardLayout = new QHBoxLayout(m_cardHost);
    m_cardSummary = new QLabel(m_cardHost);
    m_cardSummary->setWordWrap(true);
    m_confirmBtn = new QPushButton("确认执行", m_cardHost);
    m_confirmBtn->setObjectName("chatConfirmAction");
    m_cancelBtn = new QPushButton("取消", m_cardHost);
    m_cancelBtn->setObjectName("chatCancelAction");
    cardLayout->addWidget(m_cardSummary, 1);
    cardLayout->addWidget(m_confirmBtn);
    cardLayout->addWidget(m_cancelBtn);
    m_cardHost->hide();
    root->addWidget(m_cardHost);

    auto *inputRow = new QHBoxLayout();
    m_input = new QLineEdit(this);
    m_input->setObjectName("chatInput");
    m_input->setPlaceholderText("输入指令，例如：明天下午3点开会、记个纸条、静音 newsletter@example.com ...");
    m_sendBtn = new QPushButton("发送", this);
    m_sendBtn->setObjectName("chatSend");
    m_sendBtn->setDefault(true);
    inputRow->addWidget(m_input, 1);
    inputRow->addWidget(m_sendBtn);
    root->addLayout(inputRow);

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
}

void ChatWidget::appendBubble(const QString &role, const QString &text) {
    auto *row = new QHBoxLayout();
    auto *label = new QLabel(text, m_listHost);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setMaximumWidth(560);
    if (role == "user") {
        label->setStyleSheet(QString("background: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 8px 12px;").arg(UiPalette::tint(UiPalette::Chat).name(), UiPalette::Text.name(), UiPalette::tint(UiPalette::Chat,.45).name()));
        row->addStretch();
        row->addWidget(label);
    } else {
        label->setStyleSheet(QString("background: %1; color: %2; border-radius: 10px; padding: 8px 12px;").arg(UiPalette::Surface.name(), UiPalette::Text.name()));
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
    m_pendingActionId = action.value("id").toString();
    m_cardSummary->setText("待确认操作：" + action.value("summary").toString());
    m_cardHost->setVisible(!m_pendingActionId.isEmpty());
}

void ChatWidget::clearPendingCard() {
    m_pendingActionId.clear();
    m_cardHost->hide();
}

void ChatWidget::refreshHistory() {
    if (!CloudConnection::enabled())
        return;
    CloudConnection::instance()->requestMethod(
        "GET", "/v1/agent/history?limit=50", {},
        [guard = QPointer<ChatWidget>(this)](const QJsonObject &obj, const QString &error) {
            if (!guard || !error.isEmpty())
                return;
            while (guard->m_listLayout->count() > 1) {
                auto *item = guard->m_listLayout->takeAt(0);
                if (item->layout()) {
                    while (auto *child = item->layout()->takeAt(0)) {
                        delete child->widget();
                        delete child;
                    }
                }
                delete item;
            }
            for (const auto &v : obj.value("messages").toArray()) {
                const auto msg = v.toObject();
                guard->appendBubble(msg.value("role").toString(), msg.value("content").toString());
            }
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
    CloudConnection::instance()->requestMethod(
        "POST", "/v1/agent/chat", QJsonObject{{"message", text}},
        [guard = QPointer<ChatWidget>(this)](const QJsonObject &obj, const QString &error) {
            if (!guard)
                return;
            guard->setBusy(false);
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "请求失败：" + error);
                return;
            }
            const auto bot = obj.value("assistantMessage").toObject();
            guard->appendBubble("assistant", bot.value("content").toString());
            const auto pending = obj.value("pendingAction").toObject();
            if (!pending.isEmpty())
                guard->showPendingCard(pending);
            else
                guard->clearPendingCard();
        });
}

void ChatWidget::handleActionDecision(const QString &actionId, bool confirm) {
    if (actionId.isEmpty() || !CloudConnection::enabled())
        return;
    const QString path = QString("/v1/agent/actions/%1/%2").arg(actionId, confirm ? "confirm" : "cancel");
    clearPendingCard();
    CloudConnection::instance()->requestMethod(
        "POST", path, QJsonObject{},
        [guard = QPointer<ChatWidget>(this), confirm](const QJsonObject &obj, const QString &error) {
            if (!guard)
                return;
            if (!error.isEmpty()) {
                guard->appendBubble("assistant", "操作失败：" + error);
                return;
            }
            guard->appendBubble("assistant", (confirm ? "已确认并执行：" : "已取消：") + obj.value("summary").toString());
            if (confirm)
                emit CloudConnection::instance()->syncRequested();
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
    CloudConnection::instance()->requestMethod(
        "DELETE", "/v1/agent/history", QJsonObject{},
        [guard = QPointer<ChatWidget>(this)](const QJsonObject &, const QString &error) {
            if (!guard || !error.isEmpty())
                return;
            guard->clearPendingCard();
            guard->refreshHistory();
        });
}

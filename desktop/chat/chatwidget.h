#pragma once

#include <QJsonObject>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

class ChatWidget : public QWidget {
    Q_OBJECT
  public:
    explicit ChatWidget(QWidget *parent = nullptr);
    void refreshHistory();

  private slots:
    void sendMessage();
    void requestDailyBrief();
    void clearHistory();

  private:
    void appendBubble(const QString &role, const QString &text);
    bool appendBriefCard(const QJsonObject &brief);
    void showPendingCard(const QJsonObject &action);
    void clearPendingCard();
    void refreshPendingAction();
    void handleActionDecision(const QString &actionId, bool confirm);
    void setBusy(bool busy);

    QScrollArea *m_scroll = nullptr;
    QWidget *m_listHost = nullptr;
    QVBoxLayout *m_listLayout = nullptr;
    QWidget *m_cardHost = nullptr;
    QLabel *m_cardSummary = nullptr;
    QPushButton *m_confirmBtn = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    QLineEdit *m_input = nullptr;
    QPushButton *m_sendBtn = nullptr;
    QPushButton *m_briefBtn = nullptr;
    QPushButton *m_clearBtn = nullptr;
    QString m_pendingActionId;
    quint64 m_pendingRevision = 0;
    bool m_actionSubmitting = false;
};

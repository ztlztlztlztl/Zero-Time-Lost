#pragma once
#include <QWidget>
#include <QVariantAnimation>
class QAbstractButton;
class QLabel;

class NavigationRail : public QWidget {
    Q_OBJECT
  public:
    explicit NavigationRail(QWidget *parent = nullptr);
    void setCurrent(int page);
    void setCompact(bool compact);
    bool isCompact() const { return compact; }
    void setSummaryCounts(int unread, int pending);
    void setCloudStatus(const QString &message = {});
    int currentPage() const { return current; }
  signals:
    void pageRequested(int page);
    void compactToggled(bool compact);
  protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void hideEvent(QHideEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;
  private:
    void arrange();
    void settle();
    void settleWidth();
    QList<QAbstractButton *> buttons;
    QAbstractButton *toggleButton = nullptr;
    QLabel *brand, *cloud;
    QVariantAnimation motion;
    QVariantAnimation widthMotion;
    qreal selectionY = 108;
    int current = 0;
    bool compact = false;
    enum class CloudState { Disabled, Waiting, Healthy, Conflict, Error };
    CloudState cloudState = CloudState::Waiting;
    QString cloudMessage;
};

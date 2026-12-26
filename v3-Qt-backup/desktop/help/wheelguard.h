#pragma once
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QScrollBar>
#include <QWheelEvent>

class WheelGuard : public QObject {
  public:
    static void install(QCoreApplication *app) {
        if (!app || app->property("ztlWheelGuard").toBool())
            return;
        app->setProperty("ztlWheelGuard", true);
        app->installEventFilter(new WheelGuard(app));
    }

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        const auto type = event->type();
        if (type == QEvent::Polish || type == QEvent::Show || type == QEvent::ChildPolished) {
            if (auto *combo = qobject_cast<QComboBox *>(watched)) {
                if (combo->focusPolicy() == Qt::WheelFocus)
                    combo->setFocusPolicy(Qt::StrongFocus);
            } else if (auto *spin = qobject_cast<QAbstractSpinBox *>(watched)) {
                if (spin->focusPolicy() == Qt::WheelFocus)
                    spin->setFocusPolicy(Qt::StrongFocus);
            }
            return false;
        }
        if (type != QEvent::Wheel)
            return false;
        auto *widget = qobject_cast<QWidget *>(watched);
        if (!widget)
            return false;
        if (auto *window = widget->window(); window && window->windowType() == Qt::Popup)
            return false;
        for (QWidget *cur = widget; cur; cur = cur->parentWidget()) {
            if (qobject_cast<QComboBox *>(cur) || qobject_cast<QAbstractSpinBox *>(cur)) {
                if (cur->focusPolicy() == Qt::WheelFocus)
                    cur->setFocusPolicy(Qt::StrongFocus);
                auto *wheel = static_cast<QWheelEvent *>(event);
                for (QWidget *ancestor = cur->parentWidget(); ancestor; ancestor = ancestor->parentWidget()) {
                    if (auto *scrollArea = qobject_cast<QAbstractScrollArea *>(ancestor)) {
                        forwardWheel(scrollArea, wheel);
                        break;
                    }
                }
                wheel->ignore();
                return true;
            }
            if (qobject_cast<QAbstractScrollArea *>(cur))
                break;
        }
        QAbstractScrollArea *inner = qobject_cast<QAbstractScrollArea *>(widget);
        if (!inner) {
            if (auto *parent = qobject_cast<QAbstractScrollArea *>(widget->parentWidget());
                parent && parent->viewport() == widget)
                inner = parent;
        }
        if (!inner)
            return false;
        bool nested = false;
        for (QWidget *anc = inner->parentWidget(); anc; anc = anc->parentWidget()) {
            if (qobject_cast<QAbstractScrollArea *>(anc)) {
                nested = true;
                break;
            }
        }
        if (!nested)
            return false;
        auto *wheel = static_cast<QWheelEvent *>(event);
        const int dy = wheel->angleDelta().y() != 0 ? wheel->angleDelta().y() : wheel->pixelDelta().y();
        if (dy == 0)
            return false;
        auto *bar = inner->verticalScrollBar();
        if (!bar)
            return false;
        if ((dy > 0 && bar->value() <= bar->minimum()) || (dy < 0 && bar->value() >= bar->maximum())) {
            for (QWidget *ancestor = inner->parentWidget(); ancestor; ancestor = ancestor->parentWidget()) {
                if (auto *outer = qobject_cast<QAbstractScrollArea *>(ancestor)) {
                    forwardWheel(outer, wheel);
                    return true;
                }
            }
            return false;
        }
        return false;
    }

  private:
    explicit WheelGuard(QObject *parent) : QObject(parent) {}

    static void forwardWheel(QAbstractScrollArea *scrollArea, const QWheelEvent *wheel) {
        QWheelEvent forwarded(scrollArea->viewport()->mapFromGlobal(wheel->globalPosition().toPoint()),
                              wheel->globalPosition(), wheel->pixelDelta(), wheel->angleDelta(), wheel->buttons(),
                              wheel->modifiers(), wheel->phase(), wheel->inverted(), wheel->source());
        QCoreApplication::sendEvent(scrollArea->viewport(), &forwarded);
    }
};

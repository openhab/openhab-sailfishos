#ifndef NOTIFICATIONHINTS_H
#define NOTIFICATIONHINTS_H

#include <QObject>
#include <QString>
#include <QVariant>

#include <nemonotifications-qt5/notification.h>

/**
 * Sets lipstick hints (e.g. "x-nemo-display-on") on a QML Notification.
 * Notification::setHintValue() is not invokable from QML, so this hands
 * the call through.
 */
class NotificationHints : public QObject
{
    Q_OBJECT
public:
    explicit NotificationHints(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE bool set(QObject *notification, const QString &hint, const QVariant &value)
    {
        Notification *n = qobject_cast<Notification *>(notification);
        if (!n) return false;
        n->setHintValue(hint, value);
        return true;
    }
};

#endif // NOTIFICATIONHINTS_H

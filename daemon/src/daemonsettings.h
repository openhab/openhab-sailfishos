#ifndef DAEMONSETTINGS_H
#define DAEMONSETTINGS_H

#include <QObject>
#include <QString>
#include <QVariant>

class MGConfItem;

/**
 * The app's settings (dconf /apps/harbour-openhab, written by Settings.qml),
 * read only. Emits changed() when one of them changes, so the service follows
 * the settings page without a restart.
 */
class DaemonSettings : public QObject
{
    Q_OBJECT
public:
    explicit DaemonSettings(QObject *parent = nullptr);

    /** Source "openHAB add-on UnifiedPush" selected, token set, no demo mode. */
    bool pushWanted() const;

    QString token() const;
    QString localUrl() const;
    QString localUser() const;
    QString localPassword() const;
    bool remoteEnabled() const;
    QString remoteUrl() const;
    QString remoteUser() const;
    QString remotePassword() const;

    /** Passwords and token are stored as "b64:<base64>" (or plain, older). */
    static QString decodeSecret(const QString &stored);

signals:
    void changed();

private:
    QVariant value(const QString &key, const QVariant &fallback = QVariant()) const;

    QList<MGConfItem *> m_items;
};

#endif // DAEMONSETTINGS_H

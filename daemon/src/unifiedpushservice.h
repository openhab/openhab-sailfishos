#ifndef UNIFIEDPUSHSERVICE_H
#define UNIFIEDPUSHSERVICE_H

#include <QDBusAbstractAdaptor>
#include <QJsonObject>
#include <QObject>
#include <QVariantMap>

#include "cloud/notificationstore.h"
#include "pushstate.h"

class CloudMessage;
class ConnectionManager;
class DaemonSettings;
class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

/**
 * UnifiedPush connector for a distributor on the session bus (Foghorn), and
 * the device registration at the openHAB add-on UnifiedPush.
 *
 * 1. Claims org.unifiedpush.Connector.harbour-openhab and serves
 *    org.unifiedpush.Connector2 at /org/unifiedpush/Connector.
 * 2. When the app's settings select the add-on: gets the add-on's VAPID key,
 *    registers at the distributor, and sends each endpoint it gets with this
 *    device's Web Push keys to the add-on (POST /rest/unifiedpush/devices).
 * 3. Decrypts every push, adds it to the app's notification history and
 *    shows it, or closes shown ones for a hide message.
 */
class UnifiedPushService : public QObject
{
    Q_OBJECT
public:
    static const QString kBusName;

    UnifiedPushService(DaemonSettings *settings, QObject *parent = nullptr);

    /** Claims the bus name and starts. false if the name is taken. */
    bool start();

    /** Marks the service as stopped for the app (on SIGTERM / quit). */
    void stop();

    /**
     * Removes the registration at the distributor and the device at the
     * add-on, then emits finished(). For tests from the command line.
     */
    void unregisterAll();

    // org.unifiedpush.Connector2, called through ConnectorAdaptor.
    QVariantMap onNewEndpoint(const QVariantMap &args);
    QVariantMap onMessage(const QVariantMap &args);
    QVariantMap onUnregistered(const QVariantMap &args);

signals:
    void finished();

private:
    void reconsider();
    void dropRegistration();
    void fetchVapidKey();
    void registerAtDistributor();
    void sendDevice();
    void handlePayload(const QByteArray &json);

    QString pickDistributor() const;
    QNetworkReply *request(const QByteArray &verb, const QString &path,
                           const QJsonObject &body = QJsonObject());
    QString storeAccount() const;

    /**
     * What the settings page shows: off, noServer, noAddon, noDistributor,
     * registering, active, unauthorized, error, stopped. Written to
     * CloudConfig::kDaemonStatusFile in the app's data directory.
     */
    void setStatus(const QString &state, const QString &detail = QString());
    void retry();
    void writeStatus();

    static void showNotification(const CloudMessage &m);
    static int closeNotifications(const QString &referenceId, const QString &tag);

    DaemonSettings *m_settings;
    ConnectionManager *m_connection;
    QNetworkAccessManager *m_nam;
    PushState m_state;
    NotificationStore m_store;
    QTimer *m_settleTimer;
    QTimer *m_retryTimer;       // after a failed registration
    int m_retryAttempt = 0;
    bool m_retryAfterProbe = false;

    QString m_status;
    QString m_statusDetail;
    qint64 m_lastPush = 0;

    QString m_configured;       // settings the connection was configured with
    QString m_server;           // address the current registration ran against
    bool m_registering = false;
    bool m_registered = false;  // device sent to the add-on since the last change
};

/** The D-Bus face of UnifiedPushService: method names as the spec has them. */
class ConnectorAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.unifiedpush.Connector2")
public:
    explicit ConnectorAdaptor(UnifiedPushService *service)
        : QDBusAbstractAdaptor(service), m_service(service) {}

public slots:
    QVariantMap NewEndpoint(const QVariantMap &args) { return m_service->onNewEndpoint(args); }
    QVariantMap Message(const QVariantMap &args) { return m_service->onMessage(args); }
    QVariantMap Unregistered(const QVariantMap &args) { return m_service->onUnregistered(args); }

private:
    UnifiedPushService *m_service;
};

#endif // UNIFIEDPUSHSERVICE_H

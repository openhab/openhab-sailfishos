#include "unifiedpushservice.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>

#include <nemonotifications-qt5/notification.h>

#include "cloud/cloudconfig.h"
#include "cloud/cloudmessage.h"
#include "cloud/connectionmanager.h"
#include "daemonsettings.h"

const QString UnifiedPushService::kBusName =
        QStringLiteral("org.unifiedpush.Connector.harbour-openhab");

namespace {

const QString kConnectorPath = QStringLiteral("/org/unifiedpush/Connector");
const QString kDistributorPrefix = QStringLiteral("org.unifiedpush.Distributor.");
const QString kDistributorPath = QStringLiteral("/org/unifiedpush/Distributor");
const QString kDistributorIface = QStringLiteral("org.unifiedpush.Distributor2");

// Retries after a failed registration, growing, then every 15 minutes.
const int kRetryDelaysSec[] = { 60, 120, 300, 600, 900 };

// The app's (Sailjail) data directory, where its notification history lives.
QString appDataDir()
{
    return QDir::homePath() + QStringLiteral("/.local/share/org.openhab/harbour-openhab");
}

// The endpoint is a secret (anyone holding it can push): logged as host only.
QString hostOf(const QString &url)
{
    return QUrl(url).host();
}

// "ay" inside an a{sv} usually arrives as QByteArray, but may come wrapped.
QByteArray bytesOf(const QVariant &value)
{
    if (value.userType() == qMetaTypeId<QDBusArgument>()) {
        QByteArray bytes;
        value.value<QDBusArgument>() >> bytes;
        return bytes;
    }
    return value.toByteArray();
}

} // namespace

UnifiedPushService::UnifiedPushService(DaemonSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_connection(new ConnectionManager(this))
    , m_nam(new QNetworkAccessManager(this))
    , m_store(appDataDir())
    , m_settleTimer(new QTimer(this))
    , m_retryTimer(new QTimer(this))
{
    // The settings page writes its keys one by one: act on the last one.
    m_settleTimer->setSingleShot(true);
    m_settleTimer->setInterval(1000);
    connect(m_settleTimer, &QTimer::timeout, this, &UnifiedPushService::reconsider);
    m_retryTimer->setSingleShot(true);
    connect(m_retryTimer, &QTimer::timeout, this, &UnifiedPushService::retry);
}

bool UnifiedPushService::start()
{
    QString library;
    QString error;
    if (!WebPush::cryptoAvailable(&library, &error)) {
        qWarning() << "[Push] cannot decrypt pushes:" << error;
        setStatus(QStringLiteral("error"), error);
        return false;
    }
    qDebug() << "[Push] using" << library;
    if (!m_state.load()) {
        qWarning() << "[Push] cannot create or read" << PushState::defaultPath();
        setStatus(QStringLiteral("error"), QStringLiteral("cannot write ") + PushState::defaultPath());
        return false;
    }

    // Name and object first: the distributor gives every call 8 seconds,
    // activation included.
    new ConnectorAdaptor(this);
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qWarning() << "[Push] no session bus:" << bus.lastError().message();
        return false;
    }
    if (!bus.registerObject(kConnectorPath, this)) {
        qWarning() << "[Push] cannot export" << kConnectorPath << bus.lastError().message();
        return false;
    }
    if (!bus.registerService(kBusName)) {
        // Not written to the status file: that belongs to the running copy.
        qWarning() << "[Push] cannot own" << kBusName << "- already running?"
                   << bus.lastError().message();
        return false;
    }
    qDebug() << "[Push] connector ready as" << kBusName;
    setStatus(QStringLiteral("starting"));

    connect(m_settings, &DaemonSettings::changed, m_settleTimer,
            static_cast<void (QTimer::*)()>(&QTimer::start));
    connect(m_connection, &ConnectionManager::activeChanged, this, &UnifiedPushService::reconsider);
    connect(m_connection, &ConnectionManager::checkingChanged, this, [this]() {
        if (!m_retryAfterProbe || m_connection->checking()) return;
        m_retryAfterProbe = false;
        reconsider();
    });
    // Foghorn started after us (or restarted): register again.
    connect(bus.interface(), &QDBusConnectionInterface::serviceRegistered, this,
            [this](const QString &name) {
        if (!name.startsWith(kDistributorPrefix)) return;
        qDebug() << "[Push] distributor appeared:" << name;
        m_registered = false;
        reconsider();
    });
    connect(bus.interface(), &QDBusConnectionInterface::serviceUnregistered, this,
            [this](const QString &name) {
        if (name != m_state.distributor || !m_settings->pushWanted()) return;
        qWarning() << "[Push] distributor stopped:" << name;
        m_registered = false;
        setStatus(QStringLiteral("noDistributor"), name);
    });
    reconsider();
    return true;
}

void UnifiedPushService::stop()
{
    setStatus(QStringLiteral("stopped"));
}

void UnifiedPushService::setStatus(const QString &state, const QString &detail)
{
    // Failures that may go away by themselves: try again later. Login
    // failures wait for new settings.
    static const QStringList transient = { QStringLiteral("noServer"), QStringLiteral("error"),
                                           QStringLiteral("noAddon"), QStringLiteral("noDistributor") };
    if (transient.contains(state) && m_settings->pushWanted()) {
        if (!m_retryTimer->isActive()) {
            const int count = int(sizeof(kRetryDelaysSec) / sizeof(kRetryDelaysSec[0]));
            const int delay = kRetryDelaysSec[qMin(m_retryAttempt, count - 1)];
            ++m_retryAttempt;
            qDebug() << "[Push] next try in" << delay << "seconds";
            m_retryTimer->start(delay * 1000);
        }
    } else if (state != QLatin1String("registering") && state != QLatin1String("starting")) {
        m_retryTimer->stop();
        m_retryAttempt = 0;
    }

    if (state == m_status && detail == m_statusDetail) return;
    m_status = state;
    m_statusDetail = detail;
    writeStatus();
}

void UnifiedPushService::retry()
{
    if (!m_settings->pushWanted() || m_registering) return;
    m_registered = false;
    if (m_connection->type() == QLatin1String("none") || m_connection->baseUrl().isEmpty()) {
        // No server known: probe first, then try (checkingChanged).
        m_retryAfterProbe = true;
        m_connection->refresh();
        // In case the probe does not report back.
        QTimer::singleShot(2 * CloudConfig::kRequestTimeoutMs, this, [this]() {
            if (!m_retryAfterProbe) return;
            m_retryAfterProbe = false;
            reconsider();
        });
        return;
    }
    reconsider();
}

void UnifiedPushService::writeStatus()
{
    QJsonObject obj;
    obj.insert(QStringLiteral("state"), m_status);
    obj.insert(QStringLiteral("detail"), m_statusDetail);
    obj.insert(QStringLiteral("version"), QStringLiteral(APP_VERSION));
    obj.insert(QStringLiteral("distributor"), m_state.distributor);
    // The sandboxed app cannot see the D-Bus service files; told from here.
    obj.insert(QStringLiteral("distributorInstalled"),
               !QDir(QStringLiteral("/usr/share/dbus-1/services")).entryList(
                   { kDistributorPrefix + QStringLiteral("*.service") }, QDir::Files).isEmpty());
    obj.insert(QStringLiteral("updated"), QDateTime::currentMSecsSinceEpoch());
    if (m_lastPush > 0) obj.insert(QStringLiteral("lastPush"), m_lastPush);

    QDir().mkpath(appDataDir());
    QSaveFile file(appDataDir() + QLatin1Char('/') + QLatin1String(CloudConfig::kDaemonStatusFile));
    if (!file.open(QIODevice::WriteOnly)
            || file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact)) < 0
            || !file.commit()) {
        qWarning() << "[Push] cannot write status:" << file.errorString();
    }
}

void UnifiedPushService::reconsider()
{
    if (!m_settings->pushWanted()) {
        if (!m_configured.isEmpty() || m_registered) {
            qDebug() << "[Push] source UnifiedPush not selected in the app (or no token), idle";
        }
        m_configured.clear();
        m_registered = false;
        setStatus(QStringLiteral("off"));
        if (!m_state.endpoint.isEmpty()) dropRegistration();
        return;
    }

    const QString config = QStringList({
        m_settings->localUrl(), m_settings->localUser(), m_settings->localPassword(),
        m_settings->remoteEnabled() ? QStringLiteral("1") : QStringLiteral("0"),
        m_settings->remoteUrl(), m_settings->remoteUser(), m_settings->remotePassword(),
        m_settings->token() }).join(QLatin1Char('\n'));
    if (config != m_configured) {
        qDebug() << "[Push] settings loaded, local server" << m_settings->localUrl();
        m_configured = config;
        m_registered = false;
        m_store.setAccount(storeAccount());
        m_connection->configure(m_settings->localUrl(), m_settings->localUser(),
                                m_settings->localPassword(), m_settings->remoteEnabled(),
                                m_settings->remoteUrl(), m_settings->remoteUser(),
                                m_settings->remotePassword());
        m_connection->refresh();
    }

    if (m_connection->type() == QLatin1String("none") || m_connection->baseUrl().isEmpty()) {
        qDebug() << "[Push] waiting for a reachable openHAB server";
        if (!m_registered) setStatus(QStringLiteral("noServer"));
        return;
    }
    if (m_registered || m_registering) return;
    fetchVapidKey();
}

QString UnifiedPushService::storeAccount() const
{
    // Same key as the app's NotificationPoller::configureUnifiedPush().
    return NotificationStore::accountKey(
                ConnectionManager::normalizeUrl(m_settings->localUrl())
                + QStringLiteral("/rest/unifiedpush"),
                QStringLiteral("unifiedpush"));
}

QNetworkReply *UnifiedPushService::request(const QByteArray &verb, const QString &path,
                                           const QJsonObject &body)
{
    const QString base = ConnectionManager::normalizeUrl(m_connection->baseUrl().isEmpty()
                                                         ? m_settings->localUrl()
                                                         : m_connection->baseUrl());
    const QString user = m_connection->baseUrl().isEmpty() ? m_settings->localUser()
                                                           : m_connection->username();
    const QString password = m_connection->baseUrl().isEmpty() ? m_settings->localPassword()
                                                               : m_connection->password();

    m_nam->setNetworkAccessible(QNetworkAccessManager::Accessible);
    QNetworkRequest req(QUrl(base + path));
    req.setRawHeader("Accept", "application/json");
    if (!user.isEmpty() || !password.isEmpty()) {
        req.setRawHeader("Authorization", ConnectionManager::basicAuth(user, password));
    }
    // Through the cloud, Authorization carries the cloud login; openHAB
    // reads its API token from this header.
    req.setRawHeader("X-OPENHAB-TOKEN", m_settings->token().toUtf8());

    QNetworkReply *reply = nullptr;
    if (verb == "POST") {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        reply = m_nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    } else if (verb == "DELETE") {
        reply = m_nam->deleteResource(req);
    } else {
        reply = m_nam->get(req);
    }
    QTimer::singleShot(CloudConfig::kRequestTimeoutMs, reply, [reply]() {
        if (reply->isRunning()) reply->abort();
    });
    return reply;
}

void UnifiedPushService::dropRegistration()
{
    // Source switched away in the app: stop the pushes at both ends, else
    // they keep coming. A new registration starts from scratch.
    qDebug() << "[Push] removing the registration";
    if (!m_state.distributor.isEmpty()) {
        QDBusMessage call = QDBusMessage::createMethodCall(
                    m_state.distributor, kDistributorPath, kDistributorIface,
                    QStringLiteral("Unregister"));
        call << QVariantMap({ { QStringLiteral("token"), m_state.token } });
        QDBusConnection::sessionBus().asyncCall(call);
    }
    m_state.endpoint.clear();
    m_state.save();
    if (m_settings->localUrl().isEmpty()) return;
    QNetworkReply *reply = request("DELETE",
                                   QStringLiteral("/rest/unifiedpush/devices/") + m_state.deviceId);
    connect(reply, &QNetworkReply::finished, this, [reply]() {
        reply->deleteLater();
        qDebug() << "[Push] device removed at the add-on:"
                 << reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()
                 << reply->errorString();
    });
}

void UnifiedPushService::fetchVapidKey()
{
    m_registering = true;
    setStatus(QStringLiteral("registering"));
    m_server = m_connection->baseUrl();
    qDebug() << "[Push] asking the add-on at" << m_server << "for its key";
    QNetworkReply *reply = request("GET", QStringLiteral("/rest/unifiedpush/vapid"));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 404) {
            qWarning() << "[Push] the add-on UnifiedPush is not installed on" << m_server;
            m_registering = false;
            setStatus(QStringLiteral("noAddon"));
            return;
        }
        if (status != 200) {
            qWarning() << "[Push] add-on not reachable:" << status << reply->errorString();
            m_registering = false;
            setStatus(QStringLiteral("error"), status ? QStringLiteral("HTTP %1").arg(status)
                                                      : reply->errorString());
            return;
        }
        const QString key = QJsonDocument::fromJson(reply->readAll()).object()
                .value(QStringLiteral("publicKey")).toString();
        if (key.isEmpty()) {
            qWarning() << "[Push] unexpected answer from /vapid";
            m_registering = false;
            setStatus(QStringLiteral("error"), QStringLiteral("unexpected answer from the add-on"));
            return;
        }
        if (!m_state.vapidKey.isEmpty() && m_state.vapidKey != key) {
            // The distributor's subscription is bound to the old key.
            qDebug() << "[Push] the add-on's key changed, registering anew";
            if (!m_state.distributor.isEmpty()) {
                QDBusMessage call = QDBusMessage::createMethodCall(
                            m_state.distributor, kDistributorPath, kDistributorIface,
                            QStringLiteral("Unregister"));
                call << QVariantMap({ { QStringLiteral("token"), m_state.token } });
                QDBusConnection::sessionBus().asyncCall(call);
            }
            m_state.renew();
        }
        m_state.vapidKey = key;
        registerAtDistributor();
    });
}

QString UnifiedPushService::pickDistributor() const
{
    QStringList found;
    const QStringList names = QDBusConnection::sessionBus().interface()->registeredServiceNames();
    for (const QString &name : names) {
        if (name.startsWith(kDistributorPrefix)) found.append(name);
    }
    if (found.contains(m_state.distributor)) return m_state.distributor;
    for (const QString &name : found) {
        if (name.endsWith(QLatin1String(".Foghorn"))) return name;
    }
    return found.value(0);
}

void UnifiedPushService::registerAtDistributor()
{
    const QString distributor = pickDistributor();
    if (distributor.isEmpty()) {
        qWarning() << "[Push] no UnifiedPush distributor running (install and start Foghorn)";
        m_registering = false;
        setStatus(QStringLiteral("noDistributor"));
        return;
    }
    m_state.distributor = distributor;
    // On disk before Register: the distributor calls NewEndpoint before it
    // answers.
    QString saveError;
    if (!m_state.save(&saveError)) {
        m_registering = false;
        setStatus(QStringLiteral("error"), saveError);
        return;
    }

    QDBusMessage call = QDBusMessage::createMethodCall(distributor, kDistributorPath,
                                                       kDistributorIface,
                                                       QStringLiteral("Register"));
    QVariantMap args;
    args.insert(QStringLiteral("service"), kBusName);
    args.insert(QStringLiteral("token"), m_state.token);
    args.insert(QStringLiteral("description"), QStringLiteral("openHAB"));
    args.insert(QStringLiteral("vapid"), m_state.vapidKey);
    call << args;
    qDebug() << "[Push] registering at" << distributor;

    // Asynchronous: NewEndpoint comes in on this connection meanwhile.
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
                QDBusConnection::sessionBus().asyncCall(call, 25000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, distributor](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_registering = false;
        QDBusPendingReply<QVariantMap> reply = *w;
        if (reply.isError()) {
            qWarning() << "[Push] Register failed:" << reply.error().message();
            setStatus(QStringLiteral("error"), reply.error().message());
            return;
        }
        const QVariantMap result = reply.value();
        if (result.value(QStringLiteral("success")).toString()
                != QLatin1String("REGISTRATION_SUCCEEDED")) {
            const QString reason = result.value(QStringLiteral("reason")).toString();
            qWarning() << "[Push] registration refused by" << distributor << ":" << reason;
            setStatus(QStringLiteral("error"), distributor + QStringLiteral(": ") + reason);
            return;
        }
        qDebug() << "[Push] registered at" << distributor;
    });
}

QVariantMap UnifiedPushService::onNewEndpoint(const QVariantMap &args)
{
    if (args.value(QStringLiteral("token")).toString() != m_state.token) {
        qWarning() << "[Push] NewEndpoint for an unknown token, ignored";
        return QVariantMap();
    }
    const QString endpoint = args.value(QStringLiteral("endpoint")).toString();
    qDebug() << "[Push] new endpoint at" << hostOf(endpoint);
    m_state.endpoint = endpoint;
    m_state.save();
    // Answer the distributor first, then tell the add-on.
    QTimer::singleShot(0, this, &UnifiedPushService::sendDevice);
    return QVariantMap();
}

void UnifiedPushService::sendDevice()
{
    if (m_state.endpoint.isEmpty() || !m_settings->pushWanted()) return;

    QJsonObject body;
    body.insert(QStringLiteral("deviceId"), m_state.deviceId);
    body.insert(QStringLiteral("endpoint"), m_state.endpoint);
    body.insert(QStringLiteral("p256dh"), QString::fromLatin1(WebPush::toBase64Url(m_state.keys.publicKey)));
    body.insert(QStringLiteral("auth"), QString::fromLatin1(WebPush::toBase64Url(m_state.keys.authSecret)));
    body.insert(QStringLiteral("deviceName"),
                QStringLiteral("Sailfish OS (%1)").arg(QSysInfo::machineHostName()));
    body.insert(QStringLiteral("platform"), QStringLiteral("sailfishos"));

    QNetworkReply *reply = request("POST", QStringLiteral("/rest/unifiedpush/devices"), body);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 200 && status < 300) {
            m_registered = true;
            qDebug() << "[Push] device" << m_state.deviceId << "registered at the add-on";
            setStatus(QStringLiteral("active"));
            return;
        }
        // openHAB's error answers carry no secrets, they help here.
        qWarning() << "[Push] add-on refused the device:" << status << reply->errorString()
                   << reply->readAll().left(300);
        if (status == 401 || status == 403) {
            setStatus(QStringLiteral("unauthorized"));
        } else if (status == 404) {
            setStatus(QStringLiteral("noAddon"));
        } else {
            setStatus(QStringLiteral("error"), status ? QStringLiteral("HTTP %1").arg(status)
                                                      : reply->errorString());
        }
    });
}

QVariantMap UnifiedPushService::onMessage(const QVariantMap &args)
{
    if (args.value(QStringLiteral("token")).toString() != m_state.token) {
        qWarning() << "[Push] message for an unknown token, ignored";
        return QVariantMap();
    }
    if (!m_settings->pushWanted()) {
        qDebug() << "[Push] push ignored, source UnifiedPush not selected in the app";
        return QVariantMap();
    }
    m_lastPush = QDateTime::currentMSecsSinceEpoch();
    writeStatus();
    const QByteArray body = bytesOf(args.value(QStringLiteral("message")));
    QString error;
    const QByteArray json = WebPush::decrypt(body, m_state.keys, &error);
    if (json.isEmpty()) {
        // Answered anyway: delivering it again would not help.
        qWarning() << "[Push] cannot decrypt push of" << body.size() << "bytes:" << error;
        return QVariantMap();
    }
    handlePayload(json);
    return QVariantMap();
}

void UnifiedPushService::handlePayload(const QByteArray &json)
{
    const QJsonObject obj = QJsonDocument::fromJson(json).object();
    const CloudMessage m = CloudMessage::fromCloudJson(obj);
    if (!m.isValid()) {
        qWarning() << "[Push] unexpected payload:" << json.left(200);
        return;
    }
    if (obj.value(QStringLiteral("truncated")).toBool()) {
        qDebug() << "[Push] push" << m.id << "was shortened by the add-on";
    }

    // Into the app's history; also tells which entries are new (a push the
    // app already fetched is not shown twice).
    const bool hadBaseline = m_store.hasBaseline();
    QString error;
    QList<CloudMessage> fresh = m_store.commit({ m }, QStringLiteral("daemon"), &error);
    if (!error.isEmpty()) qWarning() << "[Push] history:" << error;
    if (fresh.isEmpty() && !hadBaseline) fresh.append(m);

    qDebug() << "[Push] received" << CloudMessage::typeName(m.type) << m.id
             << (fresh.isEmpty() ? "(already known)" : "");
    for (const CloudMessage &entry : fresh) {
        if (entry.type == CloudMessage::Hide) {
            closeNotifications(entry.referenceId, entry.tag);
        } else {
            showNotification(entry);
        }
    }
}

QVariantMap UnifiedPushService::onUnregistered(const QVariantMap &args)
{
    if (args.value(QStringLiteral("token")).toString() != m_state.token) return QVariantMap();
    qWarning() << "[Push] the distributor removed the registration";
    m_state.endpoint.clear();
    m_state.save();
    m_registered = false;
    setStatus(QStringLiteral("error"), QStringLiteral("registration removed by the distributor"));
    return QVariantMap();
}

void UnifiedPushService::showNotification(const CloudMessage &m)
{
    // Like the app's NotificationManager.qml, so both look the same and the
    // tap goes to the same place.
    Notification n;
    const QString summary = m.title.isEmpty() ? QStringLiteral("openHAB") : m.title;
    n.setAppName(QStringLiteral("openHAB"));
    n.setAppIcon(QStringLiteral("harbour-openhab"));
    n.setCategory(QStringLiteral("x-nemo.generic"));
    n.setSummary(summary);
    n.setBody(m.message);
    n.setPreviewSummary(summary);
    n.setPreviewBody(m.message);
    n.setUrgency(m.isCritical() ? Notification::Critical : Notification::Normal);
    n.setHintValue(QStringLiteral("x-nemo-display-on"), true);
    n.setHintValue(QStringLiteral("x-nemo-priority"), 120);
    n.setHintValue(QStringLiteral("x-nemo-feedback"), QStringLiteral("chat"));
    n.setHintValue(QStringLiteral("x-openhab-reference-id"), m.referenceId);
    n.setHintValue(QStringLiteral("x-openhab-tag"), m.tag);

    const bool target = !m.onClick.isEmpty();
    n.setRemoteActions(QVariantList() << Notification::remoteAction(
                           QStringLiteral("default"), QString(),
                           QStringLiteral("org.openhab.harbour-openhab"),
                           QStringLiteral("/org/openhab/harbouropenhab"),
                           QStringLiteral("org.openhab.harbouropenhab"),
                           target ? QStringLiteral("openTarget") : QStringLiteral("activate"),
                           target ? QVariantList() << m.onClick : QVariantList()));

    // Same reference id: takes the place of the shown one.
    if (!m.referenceId.isEmpty()) {
        const QList<QObject *> shown = Notification::notifications();
        for (QObject *object : shown) {
            Notification *old = qobject_cast<Notification *>(object);
            if (old && old->hintValue(QStringLiteral("x-openhab-reference-id")).toString()
                    == m.referenceId) {
                n.setReplacesId(old->replacesId());
                break;
            }
        }
        qDeleteAll(shown);
    }
    n.publish();
}

int UnifiedPushService::closeNotifications(const QString &referenceId, const QString &tag)
{
    int closed = 0;
    const QList<QObject *> shown = Notification::notifications();
    for (QObject *object : shown) {
        Notification *n = qobject_cast<Notification *>(object);
        if (!n) continue;
        const bool match = !referenceId.isEmpty()
                ? n->hintValue(QStringLiteral("x-openhab-reference-id")).toString() == referenceId
                : !tag.isEmpty() && n->hintValue(QStringLiteral("x-openhab-tag")).toString() == tag;
        if (match) {
            n->close();
            ++closed;
        }
    }
    qDeleteAll(shown);
    qDebug() << "[Push] closed" << closed << "notification(s)";
    return closed;
}

void UnifiedPushService::unregisterAll()
{
    m_state.load();
    // The distributor confirms with Unregistered on our name; owning it here
    // keeps D-Bus from starting a second copy of the service for that.
    new ConnectorAdaptor(this);
    QDBusConnection::sessionBus().registerObject(kConnectorPath, this);
    QDBusConnection::sessionBus().registerService(kBusName);
    if (!m_state.distributor.isEmpty()) {
        QDBusMessage call = QDBusMessage::createMethodCall(m_state.distributor, kDistributorPath,
                                                           kDistributorIface,
                                                           QStringLiteral("Unregister"));
        call << QVariantMap({ { QStringLiteral("token"), m_state.token } });
        const QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 10000);
        qDebug() << "[Push] unregistered at" << m_state.distributor
                 << (reply.type() == QDBusMessage::ErrorMessage ? reply.errorMessage() : QString());
    }
    m_state.endpoint.clear();
    m_state.save();

    // Directly at the local server: no connection check for a one-off call.
    QNetworkReply *reply = request("DELETE",
                                   QStringLiteral("/rest/unifiedpush/devices/") + m_state.deviceId);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        qDebug() << "[Push] device removed at the add-on:"
                 << reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()
                 << reply->errorString();
        emit finished();
    });
}

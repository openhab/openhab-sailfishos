#include "notificationpoller.h"

#include <QDebug>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

#include "cloudconfig.h"
#include "cloudmessage.h"
#include "notificationstore.h"

namespace {

QString normalized(const QString &url)
{
    QString result = url.trimmed();
    static const QRegularExpression singleSlash(QStringLiteral("^(https?):/([^/])"));
    result.replace(singleSlash, QStringLiteral("\\1://\\2"));
    while (result.endsWith(QLatin1Char('/'))) result.chop(1);
    return result;
}

} // namespace

NotificationPoller::NotificationPoller(NotificationStore *store, QObject *parent)
    : QObject(parent)
    , m_store(store)
    , m_nam(new QNetworkAccessManager(this))
{
}

int NotificationPoller::pollIntervalSec() const
{
    return CloudConfig::kPollIntervalSec;
}

int NotificationPoller::intervalSec() const
{
    const int regular = m_batterySaving ? CloudConfig::kPollIntervalLowBatterySec
                                        : CloudConfig::kPollIntervalSec;
    return m_failures > 0 ? qMax(backoffSec(m_failures), regular) : regular;
}

int NotificationPoller::lowBatteryPercent() const
{
    return CloudConfig::kLowBatteryPercent;
}

void NotificationPoller::setBatterySaving(bool saving)
{
    if (saving == m_batterySaving) return;
    m_batterySaving = saving;
    qDebug() << "[NotificationPoller] battery saving" << (saving ? "on" : "off")
             << "- every" << intervalSec() << "s";
    emit stateChanged();
}

bool NotificationPoller::polling() const
{
    // A missing add-on may be installed or started meanwhile: checked again
    // on the next occasion (app start, foreground, "Refresh").
    return m_state == QLatin1String("active") || m_state == QLatin1String("error")
            || (m_addon && m_state == QLatin1String("noAddon"));
}

int NotificationPoller::backoffSec(int failures)
{
    if (failures <= 0) return CloudConfig::kPollIntervalSec;
    const int index = qMin(failures, CloudConfig::kBackoffSteps) - 1;
    return CloudConfig::kBackoffSec[index];
}

bool NotificationPoller::scheduled() const
{
    // The add-on is not polled: a few retries after an error, then it waits
    // for the next occasion.
    if (m_addon) {
        return m_state == QLatin1String("error") && m_failures <= CloudConfig::kBackoffSteps;
    }
    return polling();
}

void NotificationPoller::configure(bool enabled, const QString &cloudUrl,
                                   const QString &user, const QString &password)
{
    const QString url = normalized(cloudUrl);
    apply(false, enabled, url, user, password, QString(),
          NotificationStore::accountKey(url, user));
}

void NotificationPoller::configureUnifiedPush(bool enabled, const QString &serverUrl,
                                              const QString &user, const QString &password,
                                              const QString &token, const QString &accountUrl)
{
    // The add-on does not tell whose token it is: one history per server.
    apply(true, enabled, normalized(serverUrl), user, password, token.trimmed(),
          NotificationStore::accountKey(normalized(accountUrl) + QStringLiteral("/rest/unifiedpush"),
                                        QStringLiteral("unifiedpush")));
}

void NotificationPoller::apply(bool addon, bool enabled, const QString &url,
                               const QString &user, const QString &password,
                               const QString &token, const QString &account)
{
    if (addon == m_addon && enabled == m_enabled && url == m_url && user == m_user
            && password == m_password && token == m_token
            && m_state != QLatin1String("off")) {
        return;
    }
    m_addon = addon;
    m_enabled = enabled;
    m_url = url;
    m_user = user;
    m_password = password;
    m_token = token;

    // Another source, cloud or user: its own history and starting point, so
    // the old account's entries and timestamps never mix into the new one.
    if (account != m_store->account()) {
        m_store->setAccount(account);
        emit historyChanged();
    }

    // New settings: forget errors and the cloud check, cancel a running poll.
    ++m_generation;
    const bool wasBusy = busy();
    m_step = Idle;
    m_fullWanted = false;
    m_fullRunning = false;
    m_cloudChecked = false;
    m_failures = 0;
    if (wasBusy) {
        emit busyChanged();
        emit pollFinished();
    }

    if (!m_enabled) {
        setState(QStringLiteral("off"));
        return;
    }
    if (m_addon && m_token.isEmpty()) {
        setState(QStringLiteral("noToken"));
        return;
    }
    if (m_addon && m_url.isEmpty()) {
        // Waits for a reachable server (configure again with its address).
        setState(QStringLiteral("noServer"));
        return;
    }
    if (!m_addon && (m_url.isEmpty() || m_user.isEmpty() || m_password.isEmpty())) {
        setState(QStringLiteral("noRemote"));
        return;
    }
    if (m_addon) {
        qDebug() << "[NotificationPoller] catching up from UnifiedPush add-on at" << m_url;
    } else {
        qDebug() << "[NotificationPoller] polling" << m_url << "every"
                 << CloudConfig::kPollIntervalSec << "s";
    }
    setState(QStringLiteral("active"));
    pollNow();
}

void NotificationPoller::pollNow()
{
    if (busy()) return;     // the running poll answers with pollFinished()
    if (!polling()) {
        m_fullWanted = false;
        emit pollFinished();
        return;
    }
    m_fullRunning = m_fullWanted;
    m_fullWanted = false;
    if (m_state == QLatin1String("noAddon")) {
        qDebug() << "[NotificationPoller] checking again for the UnifiedPush add-on";
        m_cloudChecked = false;
    }
    startStep(!m_cloudChecked ? CheckCloud : m_fullRunning ? FetchList : FetchNewest);
    emit busyChanged();
}

void NotificationPoller::refresh()
{
    m_fullWanted = true;
    pollNow();      // busy: finish() starts it afterwards
}

void NotificationPoller::startStep(Step step)
{
    m_step = step;
    const QString notifications = m_addon ? QStringLiteral("/rest/unifiedpush/notifications")
                                          : QStringLiteral("/api/v1/notifications");
    QString path;
    switch (step) {
    case CheckCloud:
        // 404 here: the remote server is plain openHAB, not a cloud; or the
        // add-on is not installed. The add-on's key needs no login.
        path = m_addon ? QStringLiteral("/rest/unifiedpush/vapid")
                       : QStringLiteral("/api/v1/settings/notifications");
        break;
    case FetchNewest:
        path = notifications + QStringLiteral("?limit=1");
        break;
    case FetchList:
        path = notifications + QStringLiteral("?limit=%1")
                .arg(m_fullRunning ? CloudConfig::kHistoryLimit : CloudConfig::kFetchLimit);
        break;
    case Idle:
        return;
    }

    // Qt 5.6 marks the manager "not accessible" after network changes and
    // then fails every request until told otherwise.
    m_nam->setNetworkAccessible(QNetworkAccessManager::Accessible);
    QNetworkRequest request(QUrl(m_url + path));
    request.setRawHeader("Accept", "application/json");
    if (!m_user.isEmpty() || !m_password.isEmpty()) {
        request.setRawHeader("Authorization",
                             "Basic " + (m_user + QLatin1Char(':') + m_password).toUtf8().toBase64());
    }
    // openHAB reads the API token from this header, also through the cloud,
    // where Authorization carries the cloud login.
    if (!m_token.isEmpty()) request.setRawHeader("X-OPENHAB-TOKEN", m_token.toUtf8());
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                         QNetworkRequest::AlwaysNetwork);
    QNetworkReply *reply = m_nam->get(request);
    QTimer::singleShot(CloudConfig::kRequestTimeoutMs, reply, [reply]() {
        if (reply->isRunning()) reply->abort();
    });
    const int generation = m_generation;
    connect(reply, &QNetworkReply::finished, this, [this, reply, step, generation]() {
        reply->deleteLater();
        onReply(reply, step, generation);
    });
}

void NotificationPoller::onReply(QNetworkReply *reply, Step step, int generation)
{
    if (generation != m_generation || step != m_step) return;   // settings changed meanwhile

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 401 || status == 403) {
        // Wrong credentials: asking again would only fail again (and may
        // lock the account). Waits for new settings.
        stop(QStringLiteral("unauthorized"));
        return;
    }
    if (status == 0) {
        fail(reply->errorString(), true);
        return;
    }
    if (step == CheckCloud && status == 404) {
        stop(m_addon ? QStringLiteral("noAddon") : QStringLiteral("notCloud"));
        return;
    }
    if (m_addon && status == 404) {
        // Add-on stopped or removed since the check.
        m_cloudChecked = false;
        stop(QStringLiteral("noAddon"));
        return;
    }
    if (status < 200 || status >= 300) {
        fail(QStringLiteral("HTTP %1").arg(status), false);
        return;
    }

    const QByteArray body = reply->readAll();
    if (step == CheckCloud) {
        m_cloudChecked = true;
        startStep(m_fullRunning ? FetchList : FetchNewest);
        return;
    }

    bool ok = false;
    const QList<CloudMessage> list = CloudMessage::listFromCloudJson(body, &ok);
    if (!ok) {
        fail(QStringLiteral("unexpected answer"), false);
        return;
    }

    if (step == FetchNewest && !list.isEmpty() && m_store->isNewest(list.first().id)) {
        succeed();
        return;
    }
    if (step == FetchNewest && !list.isEmpty()) {
        startStep(FetchList);
        return;
    }

    // FetchList, or an empty cloud list (nothing there yet).
    QString error;
    bool changed = false;
    const QList<CloudMessage> fresh = m_store->commit(list, QStringLiteral("app"), &error,
                                                      &changed);
    if (!error.isEmpty()) {
        fail(error, false);
        return;
    }
    if (changed) emit historyChanged();
    if (!fresh.isEmpty()) {
        qDebug() << "[NotificationPoller]" << fresh.size() << "new notification(s)";
        QVariantList maps;
        for (const CloudMessage &m : fresh) maps.append(m.toVariantMap());
        emit notificationsReceived(maps);
    }
    succeed();
}

void NotificationPoller::succeed()
{
    const bool changed = m_failures > 0 || m_state != QLatin1String("active");
    m_failures = 0;
    if (changed) {
        qDebug() << "[NotificationPoller] active again (was" << m_state << ")";
        m_store->setLastError(QString());
        setState(QStringLiteral("active"));
    }
    finish();
}

void NotificationPoller::fail(const QString &reason, bool renewNetwork)
{
    ++m_failures;
    qWarning() << "[NotificationPoller] poll failed:" << reason
               << "- next try in" << backoffSec(m_failures) << "s";
    if (renewNetwork) {
        // A manager bound to a network session that is gone keeps failing.
        m_nam->deleteLater();
        m_nam = new QNetworkAccessManager(this);
    }
    m_store->setLastError(reason);
    setState(QStringLiteral("error"), reason);
    finish();
}

void NotificationPoller::stop(const QString &state)
{
    qWarning() << "[NotificationPoller] stopped:" << state;
    m_store->setLastError(state);
    setState(state);
    finish();
}

void NotificationPoller::setState(const QString &state, const QString &error)
{
    // Emitted even when unchanged: the interval may have grown (one more failure).
    m_state = state;
    m_lastError = error;
    emit stateChanged();
}

void NotificationPoller::finish()
{
    m_step = Idle;
    m_fullRunning = false;
    emit busyChanged();
    emit pollFinished();
    // refresh() came while a normal poll was running.
    if (m_fullWanted) QTimer::singleShot(0, this, &NotificationPoller::pollNow);
}

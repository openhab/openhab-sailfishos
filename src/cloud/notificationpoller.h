#ifndef NOTIFICATIONPOLLER_H
#define NOTIFICATIONPOLLER_H

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QVariantList>

class NotificationStore;
class QNetworkReply;

/**
 * Fetches notifications from one of two sources:
 *
 * - the openHAB Cloud (GET /api/v1/notifications), always from the cloud URL:
 *   the local server has no such endpoint. Polled every `intervalSec`.
 * - the openHAB add-on UnifiedPush (GET /rest/unifiedpush/notifications) on
 *   the connection in use, local or through the cloud, with an API token.
 *   Only to catch up (app start, foreground, "Refresh"): the add-on is not
 *   meant to be polled, the push itself comes through the background service.
 *
 * It does not keep time itself. Whoever drives it calls pollNow(): in the
 * app a Nemo.KeepAlive BackgroundJob every `intervalSec` (which also wakes
 * the device from suspend), plus once when the app comes to the foreground.
 * After a failure `intervalSec` grows (backoff), so the caller slows down;
 * with `batterySaving` set (battery low, power saving) it is longer as well.
 *
 * A poll first asks for the newest entry only (a few hundred bytes) and loads
 * the last 20 just when that one is new.
 */
class NotificationPoller : public QObject
{
    Q_OBJECT
    // "off" | "noRemote" | "noToken" | "noServer" | "active" | "error"
    // | "unauthorized" | "notCloud" | "noAddon"
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // Short reason for "error", e.g. "HTTP 502" or the network error.
    Q_PROPERTY(QString lastError READ lastError NOTIFY stateChanged)
    // Seconds until the next poll should run (backoff included).
    Q_PROPERTY(int intervalSec READ intervalSec NOTIFY stateChanged)
    // Regular interval, for texts in the UI.
    Q_PROPERTY(int pollIntervalSec READ pollIntervalSec CONSTANT)
    // Battery low or power saving: polls every kPollIntervalLowBatterySec.
    Q_PROPERTY(bool batterySaving READ batterySaving WRITE setBatterySaving NOTIFY stateChanged)
    // Battery level (percent) below which batterySaving is set.
    Q_PROPERTY(int lowBatteryPercent READ lowBatteryPercent CONSTANT)
    // true while the poller wants to be called (active or retrying).
    Q_PROPERTY(bool polling READ polling NOTIFY stateChanged)
    // true while the caller should call pollNow() every intervalSec: always
    // for the cloud, for the add-on only for a few retries after an error.
    Q_PROPERTY(bool scheduled READ scheduled NOTIFY stateChanged)
    // "cloud" | "unifiedpush"
    Q_PROPERTY(QString source READ source NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    explicit NotificationPoller(NotificationStore *store, QObject *parent = nullptr);

    QString state() const { return m_state; }
    QString lastError() const { return m_lastError; }
    int intervalSec() const;
    int pollIntervalSec() const;
    bool polling() const;
    bool scheduled() const;
    QString source() const { return m_addon ? QStringLiteral("unifiedpush") : QStringLiteral("cloud"); }
    bool busy() const { return m_step != Idle; }
    bool batterySaving() const { return m_batterySaving; }
    void setBatterySaving(bool saving);
    int lowBatteryPercent() const;

    /**
     * Plain-text password. Starts a poll right away when switched on.
     * Another cloud address or user switches the store to that account's
     * history (historyChanged).
     */
    Q_INVOKABLE void configure(bool enabled, const QString &cloudUrl,
                               const QString &user, const QString &password);

    /**
     * Source UnifiedPush add-on. `serverUrl`, `user`, `password`: the
     * connection in use (Basic auth: local login or cloud login through the
     * proxy; empty if none). `token`: openHAB API token. `accountUrl`: the
     * local server address; it names the history and stays the same when
     * the connection switches between local and remote.
     */
    Q_INVOKABLE void configureUnifiedPush(bool enabled, const QString &serverUrl,
                                          const QString &user, const QString &password,
                                          const QString &token, const QString &accountUrl);

    /** One poll. Always answered with pollFinished(), unless one is running. */
    Q_INVOKABLE void pollNow();

    /**
     * Loads the last 50 entries into the history ("Refresh" on the history
     * page). Runs after a poll that is under way.
     */
    Q_INVOKABLE void refresh();

    /** Wait after failure number `failures` (1-based). */
    static int backoffSec(int failures);

signals:
    void stateChanged();
    void busyChanged();
    /** New entries, oldest first; maps as CloudMessage::toVariantMap(). */
    void notificationsReceived(const QVariantList &messages);
    void pollFinished();
    /** The history changed (new, older or greyed-out entries, other account). */
    void historyChanged();

private:
    enum Step { Idle, CheckCloud, FetchNewest, FetchList };

    void startStep(Step step);
    void onReply(QNetworkReply *reply, Step step, int generation);
    void succeed();
    void fail(const QString &reason, bool renewNetwork);
    void stop(const QString &state);
    void setState(const QString &state, const QString &error = QString());
    void finish();
    void apply(bool addon, bool enabled, const QString &url, const QString &user,
               const QString &password, const QString &token, const QString &account);

    NotificationStore *m_store;
    QNetworkAccessManager *m_nam;

    bool m_enabled = false;
    QString m_url;
    QString m_user;
    QString m_password;
    QString m_token;
    bool m_addon = false;

    QString m_state = QStringLiteral("off");
    QString m_lastError;
    bool m_cloudChecked = false;
    int m_failures = 0;
    Step m_step = Idle;
    int m_generation = 0;
    bool m_fullWanted = false;     // refresh() asked for the long list
    bool m_fullRunning = false;    // this poll fetches the long list
    bool m_batterySaving = false;
};

#endif // NOTIFICATIONPOLLER_H

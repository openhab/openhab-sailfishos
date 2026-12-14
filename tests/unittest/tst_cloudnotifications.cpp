/*
 * Unit tests for the openHAB Cloud notifications: parser and deduplication
 * (CloudMessage), history file (NotificationStore) and polling
 * (NotificationPoller).
 *
 * The poller tests run against a small HTTP server on 127.0.0.1, so they need
 * no internet access. Should the build host refuse even loopback requests,
 * they are skipped instead of failing the build.
 */

#include <QtTest>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include "cloud/cloudconfig.h"
#include "cloud/cloudmessage.h"
#include "cloud/notificationhistorymodel.h"
#include "cloud/notificationpoller.h"
#include "cloud/notificationstore.h"

// ── Minimal HTTP server ─────────────────────────────────────────────

class MockHttpServer : public QObject
{
    Q_OBJECT
public:
    struct Response { int status = 404; QByteArray body; };

    explicit MockHttpServer(QObject *parent = nullptr) : QObject(parent)
    {
        connect(&m_server, &QTcpServer::newConnection, this, &MockHttpServer::onNewConnection);
        m_server.listen(QHostAddress::LocalHost, 0);
    }

    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort()); }

    // `path` includes the query, e.g. "/api/v1/notifications?limit=1".
    void on(const QString &path, int status, const QByteArray &body = QByteArray())
    {
        Response r; r.status = status; r.body = body;
        m_routes.insert(path, r);
    }

    QHash<QString, int> hits;
    QHash<QString, QByteArray> authByPath;
    QHash<QString, QByteArray> tokenByPath;

private slots:
    void onNewConnection()
    {
        while (QTcpSocket *socket = m_server.nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
                m_buffers[socket] += socket->readAll();
                const QByteArray buf = m_buffers.value(socket);
                if (!buf.contains("\r\n\r\n")) return;
                // Dropped right away: a later socket may get the same address
                // and must not see this request again.
                m_buffers.remove(socket);
                handle(socket, buf);
            });
            connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
                m_buffers.remove(socket);
                socket->deleteLater();
            });
        }
    }

private:
    void handle(QTcpSocket *socket, const QByteArray &request)
    {
        const QList<QByteArray> lines = request.split('\n');
        const QString path = QString::fromLatin1(lines.value(0).trimmed().split(' ').value(1));
        for (const QByteArray &line : lines) {
            if (line.toLower().startsWith("authorization:")) {
                authByPath.insert(path, line.mid(14).trimmed());
            }
            if (line.toLower().startsWith("x-openhab-token:")) {
                tokenByPath.insert(path, line.mid(16).trimmed());
            }
        }
        hits[path] += 1;
        const Response r = m_routes.value(path);
        socket->write("HTTP/1.1 " + QByteArray::number(r.status) + " X\r\n"
                      "Content-Type: application/json\r\n"
                      "Content-Length: " + QByteArray::number(r.body.size()) + "\r\n"
                      "Connection: close\r\n\r\n" + r.body);
        socket->disconnectFromHost();
    }

    QTcpServer m_server;
    QHash<QString, Response> m_routes;
    QHash<QTcpSocket *, QByteArray> m_buffers;
};

// ── Test data ───────────────────────────────────────────────────────

static QByteArray entry(const QString &id, const QString &created, const QString &message,
                        const QString &extraPayload = QString())
{
    return QStringLiteral(
        "{\"_id\":\"%1\",\"message\":\"%3\",\"severity\":\"info\",\"created\":\"%2\","
        "\"payload\":{\"type\":\"notification\",\"message\":\"%3\"%4}}")
            .arg(id, created, message, extraPayload.isEmpty() ? QString() : "," + extraPayload)
            .toUtf8();
}

static QByteArray hideEntry(const QString &id, const QString &created, const QString &refId)
{
    return QStringLiteral(
        "{\"_id\":\"%1\",\"created\":\"%2\","
        "\"payload\":{\"type\":\"hideNotification\",\"reference-id\":\"%3\"}}")
            .arg(id, created, refId).toUtf8();
}

static QByteArray array(const QList<QByteArray> &entries)
{
    QByteArray out = "[";
    for (int i = 0; i < entries.size(); ++i) {
        if (i > 0) out += ",";
        out += entries.at(i);
    }
    return out + "]";
}

static QList<CloudMessage> parse(const QByteArray &body)
{
    bool ok = false;
    const QList<CloudMessage> list = CloudMessage::listFromCloudJson(body, &ok);
    Q_ASSERT(ok);
    return list;
}

static const char *kLimit1 = "/api/v1/notifications?limit=1";
static const char *kLimitAll = "/api/v1/notifications?limit=20";
static const char *kSettings = "/api/v1/settings/notifications";
static const char *kVapid = "/rest/unifiedpush/vapid";
static const char *kAddonLimit1 = "/rest/unifiedpush/notifications?limit=1";
static const char *kAddonLimitAll = "/rest/unifiedpush/notifications?limit=20";

class tst_CloudNotifications : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // CloudMessage
    void parse_fullEntry();
    void parse_oldEntryWithoutPayloadType();
    void parse_hide();
    void parse_actions();
    void parse_invalid();
    void critical_data();
    void critical();
    void newSince_afterLastSeen();
    void newSince_lastSeenGone_usesTime();
    void newSince_nothingKnown_returnsAll();
    void storeJson_roundTrip();

    // NotificationStore
    void store_firstCommitFillsHistoryAsRead();
    void store_reportsOnlyNew();
    void store_hideGreysOut();
    void store_limitsHistory();
    void store_brokenFileStartsOver();
    void store_emptyCloudSetsBaseline();
    void store_olderEntriesAddedAsRead();
    void store_hideOnlyGreysOutEarlier();
    void store_markAllRead();
    void store_removedStaysRemoved();
    void store_clearedStaysCleared();
    void store_accountKey();
    void store_accountsKeptApart();
    void store_historyWithoutAccountRemoved();
    void model_rolesAndUnread();

    // NotificationPoller
    void backoff();
    void batterySaving_slowsDown();
    void poller_offAndNoRemote();
    void poller_firstPollThenNewMessage();
    void poller_newestKnown_skipsFullFetch();
    void poller_notCloud();
    void poller_unauthorizedStops();
    void poller_serverError_backsOff();
    void poller_sendsCredentials();
    void poller_refreshFetchesHistory();
    void poller_accountChangeSwitchesHistory();
    void addon_catchesUpWithToken();
    void addon_states();

private:
    bool m_networkUsable = false;
};

void tst_CloudNotifications::initTestCase()
{
    MockHttpServer server;
    server.on("/ping", 200, "{}");
    QNetworkAccessManager nam;
    QNetworkReply *reply = nam.get(QNetworkRequest(QUrl(server.url() + "/ping")));
    QSignalSpy spy(reply, &QNetworkReply::finished);
    spy.wait(3000);
    m_networkUsable = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
    reply->deleteLater();
    if (!m_networkUsable) {
        qWarning("Loopback HTTP not usable here - poller tests will be skipped");
    }
}

#define REQUIRE_NETWORK() \
    if (!m_networkUsable) QSKIP("loopback HTTP not available on this host")

// ── CloudMessage ────────────────────────────────────────────────────

void tst_CloudNotifications::parse_fullEntry()
{
    const QByteArray body = "[{\"_id\":\"a1\",\"message\":\"Window open\",\"icon\":\"window\","
            "\"severity\":\"warning\",\"created\":\"2026-11-25T10:12:00.000Z\","
            "\"payload\":{\"type\":\"notification\",\"message\":\"Window open\","
            "\"title\":\"Living room\",\"tag\":\"Windows\",\"reference-id\":\"win-lr\","
            "\"on-click\":\"ui:/page/windows\",\"media-attachment-url\":\"item:Cam\"}}]";
    const QList<CloudMessage> list = parse(body);
    QCOMPARE(list.size(), 1);
    const CloudMessage &m = list.first();
    QCOMPARE(m.id, QString("a1"));
    QCOMPARE(m.type, CloudMessage::Notification);
    QCOMPARE(m.title, QString("Living room"));
    QCOMPARE(m.message, QString("Window open"));
    QCOMPARE(m.icon, QString("window"));
    QCOMPARE(m.severity, QString("warning"));
    QCOMPARE(m.tag, QString("Windows"));
    QCOMPARE(m.referenceId, QString("win-lr"));
    QCOMPARE(m.onClick, QString("ui:/page/windows"));
    QCOMPARE(m.mediaUrl, QString("item:Cam"));
    QCOMPARE(m.created, QDateTime(QDate(2026, 11, 25), QTime(10, 12), Qt::UTC));
}

void tst_CloudNotifications::parse_oldEntryWithoutPayloadType()
{
    const QList<CloudMessage> list = parse(
        "[{\"_id\":\"a1\",\"message\":\"Hello\",\"severity\":\"alarm\","
        "\"created\":\"2020-01-01T00:00:00.000Z\"}]");
    QCOMPARE(list.size(), 1);
    QCOMPARE(list.first().type, CloudMessage::Notification);
    QCOMPARE(list.first().message, QString("Hello"));
    // No payload tag: severity stands in.
    QCOMPARE(list.first().tag, QString("alarm"));
    QVERIFY(list.first().title.isEmpty());
}

void tst_CloudNotifications::parse_hide()
{
    const QList<CloudMessage> list = parse(array({ hideEntry("h1", "2026-11-25T10:00:00.000Z", "win-lr") }));
    QCOMPARE(list.size(), 1);
    QCOMPARE(list.first().type, CloudMessage::Hide);
    QCOMPARE(list.first().referenceId, QString("win-lr"));
    QCOMPARE(list.first().toVariantMap().value("type").toString(), QString("hideNotification"));
}

void tst_CloudNotifications::parse_actions()
{
    const QList<CloudMessage> list = parse(array({ entry("a1", "2026-11-25T10:00:00.000Z", "x",
        "\"actions\":[\"Close=command:Window:CLOSE\",{\"title\":\"Open\",\"action\":\"ui:/page/w\"},\"broken\"]") }));
    QCOMPARE(list.first().actions.size(), 2);
    QCOMPARE(list.first().actions.at(0).label, QString("Close"));
    QCOMPARE(list.first().actions.at(0).action, QString("command:Window:CLOSE"));
    QCOMPARE(list.first().actions.at(1).label, QString("Open"));
}

void tst_CloudNotifications::parse_invalid()
{
    bool ok = true;
    CloudMessage::listFromCloudJson("{\"error\":\"x\"}", &ok);
    QVERIFY(!ok);
    CloudMessage::listFromCloudJson("<html>", &ok);
    QVERIFY(!ok);
    // Entries without _id are dropped.
    const QList<CloudMessage> list = CloudMessage::listFromCloudJson("[{\"message\":\"x\"}]", &ok);
    QVERIFY(ok);
    QVERIFY(list.isEmpty());
}

void tst_CloudNotifications::critical_data()
{
    QTest::addColumn<QString>("severity");
    QTest::addColumn<QString>("tag");
    QTest::addColumn<bool>("critical");
    QTest::newRow("info") << "info" << "info" << false;
    QTest::newRow("severity critical") << "CRITICAL" << "" << true;
    QTest::newRow("tag alarm") << "" << "Alarm" << true;
    QTest::newRow("other tag") << "warning" << "Windows" << false;
}

void tst_CloudNotifications::critical()
{
    QFETCH(QString, severity);
    QFETCH(QString, tag);
    QFETCH(bool, critical);
    CloudMessage m;
    m.severity = severity;
    m.tag = tag;
    QCOMPARE(m.isCritical(), critical);
}

void tst_CloudNotifications::newSince_afterLastSeen()
{
    const QList<CloudMessage> list = parse(array({
        entry("c", "2026-11-25T10:03:00.000Z", "3"),
        entry("b", "2026-11-25T10:02:00.000Z", "2"),
        entry("a", "2026-11-25T10:01:00.000Z", "1") }));
    const QList<CloudMessage> fresh = CloudMessage::newSince(list, "a", QDateTime());
    QCOMPARE(fresh.size(), 2);
    // Oldest first.
    QCOMPARE(fresh.at(0).id, QString("b"));
    QCOMPARE(fresh.at(1).id, QString("c"));
    QVERIFY(CloudMessage::newSince(list, "c", QDateTime()).isEmpty());
}

void tst_CloudNotifications::newSince_lastSeenGone_usesTime()
{
    const QList<CloudMessage> list = parse(array({
        entry("c", "2026-11-25T10:03:00.000Z", "3"),
        entry("b", "2026-11-25T10:02:00.000Z", "2") }));
    const QDateTime seen(QDate(2026, 11, 25), QTime(10, 2), Qt::UTC);
    const QList<CloudMessage> fresh = CloudMessage::newSince(list, "gone", seen);
    QCOMPARE(fresh.size(), 1);
    QCOMPARE(fresh.first().id, QString("c"));
}

void tst_CloudNotifications::newSince_nothingKnown_returnsAll()
{
    const QList<CloudMessage> list = parse(array({
        entry("b", "2026-11-25T10:02:00.000Z", "2"),
        entry("a", "2026-11-25T10:01:00.000Z", "1") }));
    const QList<CloudMessage> fresh = CloudMessage::newSince(list, QString(), QDateTime());
    QCOMPARE(fresh.size(), 2);
    QCOMPARE(fresh.first().id, QString("a"));
}

void tst_CloudNotifications::storeJson_roundTrip()
{
    const CloudMessage m = parse(array({ entry("a1", "2026-11-25T10:00:00.123Z", "Hi",
        "\"title\":\"T\",\"reference-id\":\"r\",\"actions\":[\"A=command:X:ON\"]") })).first();
    const CloudMessage back = CloudMessage::fromStoreJson(m.toStoreJson());
    QCOMPARE(back.id, m.id);
    QCOMPARE(back.created, m.created);
    QCOMPARE(back.title, m.title);
    QCOMPARE(back.message, m.message);
    QCOMPARE(back.referenceId, m.referenceId);
    QCOMPARE(back.actions.size(), 1);
    QCOMPARE(back.actions.first().action, QString("command:X:ON"));
}

// ── NotificationStore ───────────────────────────────────────────────

void tst_CloudNotifications::store_firstCommitFillsHistoryAsRead()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    QVERIFY(!store.hasBaseline());
    const QList<CloudMessage> list = parse(array({
        entry("b", "2026-11-25T10:02:00.000Z", "2"),
        entry("a", "2026-11-25T10:01:00.000Z", "1") }));
    bool changed = false;
    // No system notifications for the old messages ...
    QVERIFY(store.commit(list, "app", nullptr, &changed).isEmpty());
    QVERIFY(changed);
    QVERIFY(store.hasBaseline());
    QVERIFY(store.isNewest("b"));
    // ... but they are in the history, already read.
    const QList<NotificationStore::Entry> entries = store.entries();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.first().message.id, QString("b"));
    QVERIFY(entries.at(0).read && entries.at(1).read);
}

void tst_CloudNotifications::store_reportsOnlyNew()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    store.commit(parse(array({ entry("a", "2026-11-25T10:01:00.000Z", "1") })), "app");

    const QList<CloudMessage> second = parse(array({
        entry("c", "2026-11-25T10:03:00.000Z", "3"),
        entry("b", "2026-11-25T10:02:00.000Z", "2"),
        entry("a", "2026-11-25T10:01:00.000Z", "1") }));
    const QList<CloudMessage> fresh = store.commit(second, "app");
    QCOMPARE(fresh.size(), 2);
    QCOMPARE(fresh.first().id, QString("b"));
    // The same answer again: nothing new (e.g. the other process was faster).
    bool changed = true;
    QVERIFY(store.commit(second, "daemon", nullptr, &changed).isEmpty());
    QVERIFY(!changed);
    const QList<NotificationStore::Entry> entries = store.entries();
    QCOMPARE(entries.size(), 3);
    QCOMPARE(entries.first().message.id, QString("c"));
    // New ones unread, the starting point read.
    QVERIFY(!entries.at(0).read && !entries.at(1).read && entries.at(2).read);
    QVERIFY(store.isNewest("c"));
}

void tst_CloudNotifications::store_hideGreysOut()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    store.commit(QList<CloudMessage>(), "app");
    const QList<CloudMessage> fresh = store.commit(parse(array({
        hideEntry("h", "2026-11-25T10:02:00.000Z", "win"),
        entry("a", "2026-11-25T10:01:00.000Z", "Window open", "\"reference-id\":\"win\"") })), "app");
    // Both reported (the hide closes the shown notification), only one kept.
    QCOMPARE(fresh.size(), 2);
    QCOMPARE(fresh.last().type, CloudMessage::Hide);
    QCOMPARE(store.notifications().size(), 1);

    QFile file(store.filePath());
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    QVERIFY(root.value("notifications").toArray().first().toObject().value("hidden").toBool());
}

void tst_CloudNotifications::store_limitsHistory()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    store.commit(QList<CloudMessage>(), "app");
    for (int round = 0; round < 3; ++round) {
        QList<QByteArray> entries;
        for (int i = 29; i >= 0; --i) {
            const int n = round * 30 + i;
            entries << entry(QString::number(n), QDateTime(QDate(2026, 11, 25), QTime(0, 0), Qt::UTC)
                             .addSecs(n).toString(Qt::ISODate), "m");
        }
        store.commit(parse(array(entries)), "app");
    }
    QCOMPARE(store.notifications().size(), CloudConfig::kHistoryLimit);
    QCOMPARE(store.notifications().first().id, QString("89"));
}

void tst_CloudNotifications::store_brokenFileStartsOver()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    QFile file(store.filePath());
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{ broken");
    file.close();
    // Read as empty, the broken file is kept aside.
    QVERIFY(!store.hasBaseline());
    QVERIFY(QFile::exists(store.filePath() + ".corrupt"));
    QVERIFY(store.commit(parse(array({ entry("a", "2026-11-25T10:01:00.000Z", "1") })), "app").isEmpty());
    QVERIFY(store.isNewest("a"));
}

void tst_CloudNotifications::store_emptyCloudSetsBaseline()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    store.commit(QList<CloudMessage>(), "app");
    QVERIFY(store.hasBaseline());
    // The first message ever is new, not the starting point.
    const QList<CloudMessage> fresh = store.commit(
        parse(array({ entry("a", "2026-11-25T10:01:00.000Z", "1") })), "app");
    QCOMPARE(fresh.size(), 1);
}

void tst_CloudNotifications::store_olderEntriesAddedAsRead()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    store.commit(parse(array({ entry("c", "2026-11-25T10:03:00.000Z", "3") })), "app");
    // A longer list ("Refresh") brings older entries: added, sorted, read,
    // but not reported as new.
    QVERIFY(store.commit(parse(array({
        entry("c", "2026-11-25T10:03:00.000Z", "3"),
        entry("b", "2026-11-25T10:02:00.000Z", "2"),
        entry("a", "2026-11-25T10:01:00.000Z", "1") })), "app").isEmpty());
    const QList<NotificationStore::Entry> entries = store.entries();
    QCOMPARE(entries.size(), 3);
    QCOMPARE(entries.at(1).message.id, QString("b"));
    QCOMPARE(entries.last().message.id, QString("a"));
    QVERIFY(entries.last().read);
}

void tst_CloudNotifications::store_hideOnlyGreysOutEarlier()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    // Show, hide, show again with the same reference id.
    store.commit(parse(array({
        entry("b", "2026-11-25T10:03:00.000Z", "again", "\"reference-id\":\"win\""),
        hideEntry("h", "2026-11-25T10:02:00.000Z", "win"),
        entry("a", "2026-11-25T10:01:00.000Z", "open", "\"reference-id\":\"win\"") })), "app");
    const QList<NotificationStore::Entry> entries = store.entries();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.first().message.id, QString("b"));
    QVERIFY(!entries.first().hidden);
    QVERIFY(entries.last().hidden);
}

void tst_CloudNotifications::store_markAllRead()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    store.commit(QList<CloudMessage>(), "app");
    store.commit(parse(array({ entry("a", "2026-11-25T10:01:00.000Z", "1") })), "app");
    QVERIFY(!store.entries().first().read);
    QVERIFY(store.markAllRead());
    QVERIFY(store.entries().first().read);
    QVERIFY(!store.markAllRead());
}

void tst_CloudNotifications::store_removedStaysRemoved()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    const QList<CloudMessage> list = parse(array({
        entry("b", "2026-11-25T10:02:00.000Z", "2"),
        entry("a", "2026-11-25T10:01:00.000Z", "1") }));
    store.commit(list, "app");
    QVERIFY(store.remove("a"));
    QVERIFY(!store.remove("a"));
    store.commit(list, "app");      // e.g. "Refresh": a stays gone
    QCOMPARE(store.entries().size(), 1);
    QCOMPARE(store.entries().first().message.id, QString("b"));
}

void tst_CloudNotifications::store_clearedStaysCleared()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    const QList<CloudMessage> list = parse(array({
        entry("b", "2026-11-25T10:02:00.000Z", "2"),
        entry("a", "2026-11-25T10:01:00.000Z", "1") }));
    store.commit(list, "app");
    QVERIFY(store.clear());
    store.commit(list, "app");
    QVERIFY(store.entries().isEmpty());
    // Newer messages still arrive.
    QList<CloudMessage> next = parse(array({ entry("c", "2026-11-25T10:03:00.000Z", "3") }));
    next.append(list);
    QCOMPARE(store.commit(next, "app").size(), 1);
    QCOMPARE(store.entries().size(), 1);
}

void tst_CloudNotifications::store_accountKey()
{
    const QString key = NotificationStore::accountKey("https://myopenhab.org", "me@x");
    QVERIFY(!key.isEmpty());
    // Another spelling of the same cloud: same account.
    QCOMPARE(NotificationStore::accountKey("HTTPS://MyOpenHAB.org/", "me@x"), key);
    QVERIFY(NotificationStore::accountKey("https://myopenhab.org", "other@x") != key);
    QVERIFY(NotificationStore::accountKey("https://home.example", "me@x") != key);
    QVERIFY(NotificationStore::accountKey("https://myopenhab.org:8443", "me@x") != key);
    QVERIFY(NotificationStore::accountKey("https://myopenhab.org", "").isEmpty());
    QVERIFY(NotificationStore::accountKey("", "me@x").isEmpty());
}

void tst_CloudNotifications::store_accountsKeptApart()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "one");
    const QList<CloudMessage> list = parse(array({
        entry("b", "2026-11-25T10:02:00.000Z", "2"),
        entry("a", "2026-11-25T10:01:00.000Z", "1") }));
    store.commit(list, "app");
    QVERIFY(store.clear());

    // Another account: no entries, no starting point, not the cleared time.
    store.setAccount("two");
    QVERIFY(store.entries().isEmpty());
    QVERIFY(!store.hasBaseline());
    store.commit(list, "app");
    QCOMPARE(store.entries().size(), 2);

    // Back: the first account's history as it was.
    store.setAccount("one");
    QVERIFY(store.entries().isEmpty());
    QVERIFY(store.hasBaseline());

    // No account: nothing is read or written.
    store.setAccount(QString());
    QVERIFY(store.filePath().isEmpty());
    QVERIFY(store.entries().isEmpty());
    QString error;
    QVERIFY(store.commit(list, "app", &error).isEmpty());
    QVERIFY(!error.isEmpty());
}

void tst_CloudNotifications::store_historyWithoutAccountRemoved()
{
    QTemporaryDir dir;
    QFile old(QDir(dir.path()).filePath("notifications.json"));
    QVERIFY(old.open(QIODevice::WriteOnly));
    old.write("{\"baseline\":true}");
    old.close();
    NotificationStore store(dir.path());
    QVERIFY(old.exists());      // no account yet: left alone
    store.setAccount("one");
    QVERIFY(!old.exists());
    QVERIFY(!store.hasBaseline());
}

void tst_CloudNotifications::model_rolesAndUnread()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    store.commit(parse(array({ entry("a", "2026-11-25T10:01:00.000Z", "old") })), "app");
    store.commit(parse(array({
        entry("b", "2026-11-25T10:02:00.000Z", "new", "\"title\":\"Door\""),
        entry("a", "2026-11-25T10:01:00.000Z", "old") })), "app");
    NotificationHistoryModel model(&store);
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.unreadCount(), 1);
    QCOMPARE(model.unreadIds(), QStringList() << "b");
    const QHash<int, QByteArray> roles = model.roleNames();
    const QModelIndex first = model.index(0);
    QCOMPARE(model.data(first, roles.key("title")).toString(), QString("Door"));
    QCOMPARE(model.data(first, roles.key("notificationId")).toString(), QString("b"));
    QVERIFY(!model.data(first, roles.key("read")).toBool());

    QSignalSpy counted(&model, &NotificationHistoryModel::countChanged);
    model.markAllRead();
    QCOMPARE(counted.count(), 1);
    QCOMPARE(model.unreadCount(), 0);
    model.remove("a");
    QCOMPARE(model.count(), 1);
    model.clear();
    QCOMPARE(model.count(), 0);
}

// ── NotificationPoller ──────────────────────────────────────────────

void tst_CloudNotifications::backoff()
{
    QCOMPARE(NotificationPoller::backoffSec(0), CloudConfig::kPollIntervalSec);
    QCOMPARE(NotificationPoller::backoffSec(1), 60);
    QCOMPARE(NotificationPoller::backoffSec(2), 120);
    QCOMPARE(NotificationPoller::backoffSec(4), 900);
    QCOMPARE(NotificationPoller::backoffSec(10), 900);
}

void tst_CloudNotifications::batterySaving_slowsDown()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    NotificationPoller poller(&store);
    QSignalSpy changed(&poller, &NotificationPoller::stateChanged);
    QCOMPARE(poller.intervalSec(), CloudConfig::kPollIntervalSec);
    poller.setBatterySaving(true);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(poller.intervalSec(), CloudConfig::kPollIntervalLowBatterySec);
    poller.setBatterySaving(true);      // unchanged: no signal
    QCOMPARE(changed.count(), 1);
    poller.setBatterySaving(false);
    QCOMPARE(poller.intervalSec(), CloudConfig::kPollIntervalSec);
}

void tst_CloudNotifications::poller_offAndNoRemote()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    NotificationPoller poller(&store);
    QCOMPARE(poller.state(), QString("off"));
    poller.configure(true, "https://example.invalid", "", "");
    QCOMPARE(poller.state(), QString("noRemote"));
    QVERIFY(!poller.polling());
    // Not polling, but still answers, so a BackgroundJob can finish.
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    poller.pollNow();
    QCOMPARE(finished.count(), 1);
    poller.configure(false, "https://example.invalid", "u", "p");
    QCOMPARE(poller.state(), QString("off"));
}

void tst_CloudNotifications::poller_firstPollThenNewMessage()
{
    REQUIRE_NETWORK();
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    MockHttpServer cloud;
    cloud.on(kSettings, 200, "{}");
    cloud.on(kLimit1, 200, array({ entry("a", "2026-11-25T10:01:00.000Z", "old") }));
    cloud.on(kLimitAll, 200, array({ entry("a", "2026-11-25T10:01:00.000Z", "old") }));

    NotificationPoller poller(&store);
    QSignalSpy received(&poller, &NotificationPoller::notificationsReceived);
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    poller.configure(true, cloud.url(), "u@x", "p");
    QVERIFY(finished.wait(5000));
    // First poll: only the starting point, no old messages.
    QCOMPARE(received.count(), 0);
    QCOMPARE(poller.state(), QString("active"));
    QVERIFY(store.isNewest("a"));

    cloud.on(kLimit1, 200, array({ entry("b", "2026-11-25T10:02:00.000Z", "new") }));
    cloud.on(kLimitAll, 200, array({
        entry("b", "2026-11-25T10:02:00.000Z", "new", "\"title\":\"Door\""),
        entry("a", "2026-11-25T10:01:00.000Z", "old") }));
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    QCOMPARE(received.count(), 1);
    const QVariantList messages = received.first().first().toList();
    QCOMPARE(messages.size(), 1);
    QCOMPARE(messages.first().toMap().value("title").toString(), QString("Door"));
    QCOMPARE(messages.first().toMap().value("message").toString(), QString("new"));
    // The cloud check runs once per configuration.
    QCOMPARE(cloud.hits.value(kSettings), 1);
}

void tst_CloudNotifications::poller_newestKnown_skipsFullFetch()
{
    REQUIRE_NETWORK();
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    MockHttpServer cloud;
    cloud.on(kSettings, 200, "{}");
    cloud.on(kLimit1, 200, array({ entry("a", "2026-11-25T10:01:00.000Z", "x") }));
    cloud.on(kLimitAll, 200, array({ entry("a", "2026-11-25T10:01:00.000Z", "x") }));

    NotificationPoller poller(&store);
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    poller.configure(true, cloud.url(), "u", "p");
    QVERIFY(finished.wait(5000));
    QCOMPARE(cloud.hits.value(kLimitAll), 1);
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    QCOMPARE(cloud.hits.value(kLimit1), 3);
    QCOMPARE(cloud.hits.value(kLimitAll), 1);
}

void tst_CloudNotifications::poller_notCloud()
{
    REQUIRE_NETWORK();
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    MockHttpServer server;     // plain openHAB: no /api/v1/... at all
    NotificationPoller poller(&store);
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    poller.configure(true, server.url(), "u", "p");
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("notCloud"));
    QVERIFY(!poller.polling());
    QCOMPARE(server.hits.value(kLimit1), 0);
}

void tst_CloudNotifications::poller_unauthorizedStops()
{
    REQUIRE_NETWORK();
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    MockHttpServer cloud;
    cloud.on(kSettings, 401);
    NotificationPoller poller(&store);
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    poller.configure(true, cloud.url(), "u", "wrong");
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("unauthorized"));
    poller.pollNow();
    QCOMPARE(cloud.hits.value(kSettings), 1);

    // New password: tries again.
    cloud.on(kSettings, 200, "{}");
    cloud.on(kLimit1, 200, "[]");
    poller.configure(true, cloud.url(), "u", "right");
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("active"));
}

void tst_CloudNotifications::poller_serverError_backsOff()
{
    REQUIRE_NETWORK();
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    MockHttpServer cloud;
    cloud.on(kSettings, 200, "{}");
    cloud.on(kLimit1, 502);
    NotificationPoller poller(&store);
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    poller.configure(true, cloud.url(), "u", "p");
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("error"));
    QCOMPARE(poller.lastError(), QString("HTTP 502"));
    QVERIFY(poller.polling());
    QCOMPARE(poller.intervalSec(), 60);
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.intervalSec(), 120);

    cloud.on(kLimit1, 200, "[]");
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("active"));
    QCOMPARE(poller.intervalSec(), CloudConfig::kPollIntervalSec);
}

void tst_CloudNotifications::poller_sendsCredentials()
{
    REQUIRE_NETWORK();
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    MockHttpServer cloud;
    cloud.on(kSettings, 200, "{}");
    cloud.on(kLimit1, 200, "[]");
    NotificationPoller poller(&store);
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    poller.configure(true, cloud.url() + "/", "me@example.org", "secret");
    QVERIFY(finished.wait(5000));
    const QByteArray expected = "Basic " + QByteArray("me@example.org:secret").toBase64();
    QCOMPARE(cloud.authByPath.value(kLimit1), expected);
}

void tst_CloudNotifications::poller_refreshFetchesHistory()
{
    REQUIRE_NETWORK();
    QTemporaryDir dir;
    NotificationStore store(dir.path(), "test");
    MockHttpServer cloud;
    const char *limit50 = "/api/v1/notifications?limit=50";
    cloud.on(kSettings, 200, "{}");
    cloud.on(kLimit1, 200, array({ entry("b", "2026-11-25T10:02:00.000Z", "2") }));
    cloud.on(kLimitAll, 200, array({ entry("b", "2026-11-25T10:02:00.000Z", "2") }));
    cloud.on(limit50, 200, array({
        entry("b", "2026-11-25T10:02:00.000Z", "2"),
        entry("a", "2026-11-25T10:01:00.000Z", "1") }));

    NotificationPoller poller(&store);
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    QSignalSpy history(&poller, &NotificationPoller::historyChanged);
    poller.configure(true, cloud.url(), "u", "p");
    // Asked while the first poll runs: comes right after it.
    poller.refresh();
    QVERIFY(finished.wait(5000));
    if (cloud.hits.value(limit50) == 0) QVERIFY(finished.wait(5000));
    QCOMPARE(cloud.hits.value(limit50), 1);
    QCOMPARE(store.entries().size(), 2);
    QVERIFY(history.count() >= 1);

    // Idle: starts at once, without the cloud check or limit=1.
    poller.refresh();
    QVERIFY(finished.wait(5000));
    QCOMPARE(cloud.hits.value(limit50), 2);
    QCOMPARE(cloud.hits.value(kSettings), 1);
    QCOMPARE(cloud.hits.value(kLimit1), 1);
}

void tst_CloudNotifications::poller_accountChangeSwitchesHistory()
{
    QTemporaryDir dir;
    NotificationStore store(dir.path());
    NotificationPoller poller(&store);
    QSignalSpy history(&poller, &NotificationPoller::historyChanged);
    // Switched off, so no network: the account is set all the same.
    poller.configure(false, "https://cloud.example", "u1", "p");
    QCOMPARE(history.count(), 1);
    QCOMPARE(store.account(), NotificationStore::accountKey("https://cloud.example", "u1"));
    store.commit(parse(array({ entry("a", "2026-11-25T10:01:00.000Z", "1") })), "app");

    // New password only: same account, history stays.
    poller.configure(false, "https://cloud.example", "u1", "p2");
    QCOMPARE(history.count(), 1);
    QCOMPARE(store.entries().size(), 1);

    poller.configure(false, "https://cloud.example", "u2", "p2");
    QCOMPARE(history.count(), 2);
    QVERIFY(store.entries().isEmpty());
    QVERIFY(!store.hasBaseline());

    poller.configure(false, "https://other.example", "u1", "p");
    QCOMPARE(history.count(), 3);
    QVERIFY(store.entries().isEmpty());

    poller.configure(false, "https://cloud.example/", "u1", "p");
    QCOMPARE(history.count(), 4);
    QCOMPARE(store.entries().size(), 1);

    // Remote removed: no account, empty history.
    poller.configure(false, "", "", "");
    QCOMPARE(history.count(), 5);
    QVERIFY(store.account().isEmpty());
    QVERIFY(store.entries().isEmpty());
}

QTEST_MAIN(tst_CloudNotifications)
void tst_CloudNotifications::addon_catchesUpWithToken()
{
    REQUIRE_NETWORK();
    QTemporaryDir dir;
    NotificationStore store(dir.path());
    MockHttpServer server;
    server.on(kVapid, 200, "{\"publicKey\":\"x\"}");
    server.on(kAddonLimit1, 200, array({ entry("a", "2026-12-14T10:01:00.000Z", "old") }));
    server.on(kAddonLimitAll, 200, array({ entry("a", "2026-12-14T10:01:00.000Z", "old") }));

    NotificationPoller poller(&store);
    QSignalSpy received(&poller, &NotificationPoller::notificationsReceived);
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    poller.configureUnifiedPush(true, server.url(), "", "", "oh.token", "http://192.168.1.2:8080");
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("active"));
    QCOMPARE(poller.source(), QString("unifiedpush"));
    // Catching up only, no timer.
    QVERIFY(poller.polling());
    QVERIFY(!poller.scheduled());
    QCOMPARE(server.tokenByPath.value(kAddonLimit1), QByteArray("oh.token"));
    QVERIFY(!server.authByPath.contains(kAddonLimit1));
    QVERIFY(store.isNewest("a"));

    server.on(kAddonLimit1, 200, array({ entry("b", "2026-12-14T10:02:00.000Z", "new") }));
    server.on(kAddonLimitAll, 200, array({
        entry("b", "2026-12-14T10:02:00.000Z", "new"),
        entry("a", "2026-12-14T10:01:00.000Z", "old") }));
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    QCOMPARE(received.count(), 1);
    QCOMPARE(received.first().first().toList().size(), 1);

    // Through the cloud: Basic auth with the cloud login plus the token. The
    // history stays the same, it belongs to the local server address.
    const QString account = store.account();
    poller.configureUnifiedPush(true, server.url() + "/", "u@x", "p", "oh.token",
                                "http://192.168.1.2:8080/");
    QVERIFY(finished.wait(5000));
    QCOMPARE(store.account(), account);
    QVERIFY(server.authByPath.value(kAddonLimit1).startsWith("Basic "));
    QCOMPARE(server.tokenByPath.value(kAddonLimit1), QByteArray("oh.token"));

    // Retries after an error run on the timer.
    server.on(kAddonLimit1, 502);
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("error"));
    QVERIFY(poller.scheduled());
}

void tst_CloudNotifications::addon_states()
{
    REQUIRE_NETWORK();
    QTemporaryDir dir;
    NotificationStore store(dir.path());
    NotificationPoller poller(&store);
    poller.configureUnifiedPush(true, "http://192.168.1.2:8080", "", "", "", "http://192.168.1.2:8080");
    QCOMPARE(poller.state(), QString("noToken"));
    poller.configureUnifiedPush(true, "", "", "", "t", "http://192.168.1.2:8080");
    QCOMPARE(poller.state(), QString("noServer"));
    QVERIFY(!poller.polling());

    MockHttpServer server;     // openHAB without the add-on
    QSignalSpy finished(&poller, &NotificationPoller::pollFinished);
    poller.configureUnifiedPush(true, server.url(), "", "", "t", "http://192.168.1.2:8080");
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("noAddon"));
    QVERIFY(!poller.scheduled());
    QCOMPARE(server.hits.value(kAddonLimit1), 0);

    // Installed meanwhile: the next occasion checks again.
    server.on(kVapid, 200, "{}");
    server.on(kAddonLimit1, 200, "[]");
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("active"));

    // Stopped while active: no retries on the timer.
    server.on(kVapid, 404);
    server.on(kAddonLimit1, 404);
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("noAddon"));
    QVERIFY(!poller.scheduled());

    // Server errors: a few retries, then it waits for the next occasion.
    server.on(kVapid, 200, "{}");
    server.on(kAddonLimit1, 502);
    for (int i = 1; i <= CloudConfig::kBackoffSteps; ++i) {
        poller.pollNow();
        QVERIFY(finished.wait(5000));
        QCOMPARE(poller.state(), QString("error"));
        QVERIFY(poller.scheduled());
    }
    poller.pollNow();
    QVERIFY(finished.wait(5000));
    QVERIFY(!poller.scheduled());
    QVERIFY(poller.polling());

    server.on(kAddonLimit1, 401);
    poller.configureUnifiedPush(true, server.url(), "", "", "wrong", "http://192.168.1.2:8080");
    QVERIFY(finished.wait(5000));
    QCOMPARE(poller.state(), QString("unauthorized"));
}

#include "tst_cloudnotifications.moc"

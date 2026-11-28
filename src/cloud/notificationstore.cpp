#include "notificationstore.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>

#include "cloudconfig.h"

namespace {

const int kSchemaVersion = 1;
const int kLockTimeoutMs = 3000;

QString formatTime(const QDateTime &time)
{
    return time.isValid() ? time.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ"))
                          : QString();
}

QDateTime parseTime(const QString &text)
{
    QDateTime time = QDateTime::fromString(text, Qt::ISODate);
    return time.isValid() ? time.toUTC() : QDateTime();
}

// A hide request greys out what it names: by reference id, else by tag.
bool hideMatches(const CloudMessage &hide, const CloudMessage &shown)
{
    if (!hide.referenceId.isEmpty()) return shown.referenceId == hide.referenceId;
    if (!hide.tag.isEmpty()) return shown.tag == hide.tag;
    return false;
}

} // namespace

NotificationStore::NotificationStore(const QString &directory)
    : m_directory(directory)
{
}

QString NotificationStore::filePath() const
{
    return QDir(m_directory).filePath(QStringLiteral("notifications.json"));
}

bool NotificationStore::load(State *state) const
{
    *state = State();
    QFile file(filePath());
    if (!file.exists()) return true;
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "[NotificationStore] cannot read" << file.fileName() << file.errorString();
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        // Never block the app on a broken file: keep it aside, start over.
        const QString aside = filePath() + QStringLiteral(".corrupt");
        QFile::remove(aside);
        QFile::rename(filePath(), aside);
        qWarning() << "[NotificationStore] broken file moved to" << aside;
        return true;
    }

    const QJsonObject root = doc.object();
    state->baseline = root.value(QStringLiteral("baseline")).toBool();
    state->lastSeenId = root.value(QStringLiteral("lastSeenId")).toString();
    state->lastSeenCreated = parseTime(root.value(QStringLiteral("lastSeenCreated")).toString());
    state->lastPoll = parseTime(root.value(QStringLiteral("lastPoll")).toString());
    state->lastPollBy = root.value(QStringLiteral("lastPollBy")).toString();
    state->lastError = root.value(QStringLiteral("lastError")).toString();
    for (const QJsonValue &value : root.value(QStringLiteral("notifications")).toArray()) {
        const QJsonObject obj = value.toObject();
        State::Entry entry;
        entry.message = CloudMessage::fromStoreJson(obj);
        if (!entry.message.isValid()) continue;
        entry.read = obj.value(QStringLiteral("read")).toBool();
        entry.hidden = obj.value(QStringLiteral("hidden")).toBool();
        state->entries.append(entry);
    }
    return true;
}

bool NotificationStore::save(const State &state, QString *error) const
{
    QJsonArray list;
    for (const State::Entry &entry : state.entries) {
        QJsonObject obj = entry.message.toStoreJson();
        obj.insert(QStringLiteral("read"), entry.read);
        obj.insert(QStringLiteral("hidden"), entry.hidden);
        list.append(obj);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), kSchemaVersion);
    root.insert(QStringLiteral("baseline"), state.baseline);
    root.insert(QStringLiteral("lastSeenId"), state.lastSeenId);
    root.insert(QStringLiteral("lastSeenCreated"), formatTime(state.lastSeenCreated));
    root.insert(QStringLiteral("lastPoll"), formatTime(state.lastPoll));
    root.insert(QStringLiteral("lastPollBy"), state.lastPollBy);
    root.insert(QStringLiteral("lastError"), state.lastError);
    root.insert(QStringLiteral("notifications"), list);

    QSaveFile file(filePath());
    if (!file.open(QIODevice::WriteOnly)
            || file.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) < 0
            || !file.commit()) {
        if (error) *error = file.errorString();
        qWarning() << "[NotificationStore] cannot write" << filePath() << file.errorString();
        return false;
    }
    return true;
}

QList<CloudMessage> NotificationStore::commit(const QList<CloudMessage> &newestFirst,
                                              const QString &by, QString *error)
{
    QList<CloudMessage> fresh;
    if (!QDir().mkpath(m_directory)) {
        if (error) *error = QStringLiteral("cannot create ") + m_directory;
        return fresh;
    }
    QLockFile lock(QDir(m_directory).filePath(QStringLiteral("notifications.lock")));
    if (!lock.tryLock(kLockTimeoutMs)) {
        if (error) *error = QStringLiteral("history is locked");
        return fresh;
    }

    State state;
    if (!load(&state)) {
        if (error) *error = QStringLiteral("cannot read history");
        return fresh;
    }

    if (state.baseline) {
        // Read again under the lock: another process may have stored some
        // of these already.
        fresh = CloudMessage::newSince(newestFirst, state.lastSeenId, state.lastSeenCreated);
        for (const CloudMessage &m : fresh) {
            if (m.type == CloudMessage::Hide) {
                for (State::Entry &entry : state.entries) {
                    if (hideMatches(m, entry.message)) entry.hidden = true;
                }
                continue;
            }
            State::Entry entry;
            entry.message = m;
            state.entries.prepend(entry);
        }
        while (state.entries.size() > CloudConfig::kHistoryLimit) state.entries.removeLast();
    }

    state.baseline = true;
    if (!newestFirst.isEmpty()) {
        state.lastSeenId = newestFirst.first().id;
        state.lastSeenCreated = newestFirst.first().created;
    }
    state.lastPoll = QDateTime::currentDateTimeUtc();
    state.lastPollBy = by;
    state.lastError.clear();
    if (!save(state, error)) fresh.clear();
    return fresh;
}

bool NotificationStore::isNewest(const QString &id) const
{
    State state;
    return load(&state) && state.baseline && !id.isEmpty() && state.lastSeenId == id;
}

bool NotificationStore::hasBaseline() const
{
    State state;
    return load(&state) && state.baseline;
}

void NotificationStore::setLastError(const QString &message)
{
    if (!QDir(m_directory).exists()) return;
    QLockFile lock(QDir(m_directory).filePath(QStringLiteral("notifications.lock")));
    if (!lock.tryLock(kLockTimeoutMs)) return;
    State state;
    if (!load(&state) || state.lastError == message) return;
    state.lastError = message;
    save(state, nullptr);
}

QList<CloudMessage> NotificationStore::notifications() const
{
    State state;
    load(&state);
    QList<CloudMessage> list;
    for (const State::Entry &entry : state.entries) list.append(entry.message);
    return list;
}

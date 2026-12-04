#include "notificationstore.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QUrl>

#include <algorithm>

#include "cloudconfig.h"

namespace {

const int kSchemaVersion = 1;
const int kLockTimeoutMs = 3000;
// Enough to cover what a poll (20) or a refresh (50) can bring back.
const int kRemovedIdsLimit = 100;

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

NotificationStore::NotificationStore(const QString &directory, const QString &account)
    : m_directory(directory)
{
    setAccount(account);
}

QString NotificationStore::accountKey(const QString &cloudUrl, const QString &user)
{
    const QString name = user.trimmed();
    const QUrl url(cloudUrl.trimmed());
    if (name.isEmpty() || !url.isValid() || url.host().isEmpty()) return QString();
    QString path = url.path();
    while (path.endsWith(QLatin1Char('/'))) path.chop(1);
    const QString identity = url.scheme().toLower() + QStringLiteral("://") + url.host().toLower()
            + QLatin1Char(':') + QString::number(url.port(-1)) + path
            + QLatin1Char('\n') + name;
    return QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(),
                                                        QCryptographicHash::Sha1)
                               .toHex().left(16));
}

void NotificationStore::setAccount(const QString &account)
{
    m_account = account;
    if (m_account.isEmpty()) return;
    // The history before it was kept per account (one file for every
    // account) cannot be assigned to one, so it goes.
    QDir dir(m_directory);
    if (dir.exists(QStringLiteral("notifications.json"))) {
        dir.remove(QStringLiteral("notifications.json"));
        dir.remove(QStringLiteral("notifications.lock"));
        qDebug() << "[NotificationStore] removed history without account";
    }
}

QString NotificationStore::filePath() const
{
    if (m_account.isEmpty()) return QString();
    return QDir(m_directory).filePath(QStringLiteral("notifications-%1.json").arg(m_account));
}

QString NotificationStore::lockPath() const
{
    return QDir(m_directory).filePath(QStringLiteral("notifications-%1.lock").arg(m_account));
}

bool NotificationStore::load(State *state) const
{
    *state = State();
    if (m_account.isEmpty()) return true;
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
    state->clearedBefore = parseTime(root.value(QStringLiteral("clearedBefore")).toString());
    for (const QJsonValue &value : root.value(QStringLiteral("removedIds")).toArray()) {
        state->removedIds.append(value.toString());
    }
    for (const QJsonValue &value : root.value(QStringLiteral("notifications")).toArray()) {
        const QJsonObject obj = value.toObject();
        Entry entry;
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
    for (const Entry &entry : state.entries) {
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
    root.insert(QStringLiteral("clearedBefore"), formatTime(state.clearedBefore));
    root.insert(QStringLiteral("removedIds"), QJsonArray::fromStringList(state.removedIds));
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

bool NotificationStore::modify(const std::function<bool(State &)> &change, QString *error)
{
    if (m_account.isEmpty()) {
        if (error) *error = QStringLiteral("no cloud account");
        return false;
    }
    if (!QDir().mkpath(m_directory)) {
        if (error) *error = QStringLiteral("cannot create ") + m_directory;
        return false;
    }
    QLockFile lock(lockPath());
    if (!lock.tryLock(kLockTimeoutMs)) {
        if (error) *error = QStringLiteral("history is locked");
        return false;
    }
    // Read again under the lock: another process may have changed it.
    State state;
    if (!load(&state)) {
        if (error) *error = QStringLiteral("cannot read history");
        return false;
    }
    if (!change(state)) return true;
    return save(state, error);
}

QList<CloudMessage> NotificationStore::commit(const QList<CloudMessage> &newestFirst,
                                              const QString &by, QString *error,
                                              bool *changed)
{
    QList<CloudMessage> fresh;
    bool historyChanged = false;
    const bool ok = modify([&](State &state) {
        if (state.baseline) {
            fresh = CloudMessage::newSince(newestFirst, state.lastSeenId, state.lastSeenCreated);
        }
        QSet<QString> freshIds;
        for (const CloudMessage &m : fresh) freshIds.insert(m.id);
        QSet<QString> known = QSet<QString>::fromList(state.removedIds);
        for (const Entry &entry : state.entries) known.insert(entry.message.id);

        for (const CloudMessage &m : newestFirst) {
            if (m.type == CloudMessage::Hide || known.contains(m.id)) continue;
            if (state.clearedBefore.isValid() && m.created.isValid()
                    && m.created <= state.clearedBefore) {
                continue;
            }
            Entry entry;
            entry.message = m;
            entry.read = !freshIds.contains(m.id);
            state.entries.append(entry);
            historyChanged = true;
        }
        // A hide greys out what came before it, not a later entry that
        // reuses the reference id.
        for (const CloudMessage &hide : newestFirst) {
            if (hide.type != CloudMessage::Hide) continue;
            for (Entry &entry : state.entries) {
                if (entry.hidden || !hideMatches(hide, entry.message)) continue;
                if (hide.created.isValid() && entry.message.created.isValid()
                        && entry.message.created > hide.created) {
                    continue;
                }
                entry.hidden = true;
                historyChanged = true;
            }
        }
        std::stable_sort(state.entries.begin(), state.entries.end(),
                         [](const Entry &a, const Entry &b) {
            return a.message.created > b.message.created;
        });
        while (state.entries.size() > CloudConfig::kHistoryLimit) state.entries.removeLast();

        state.baseline = true;
        if (!newestFirst.isEmpty()) {
            state.lastSeenId = newestFirst.first().id;
            state.lastSeenCreated = newestFirst.first().created;
        }
        state.lastPoll = QDateTime::currentDateTimeUtc();
        state.lastPollBy = by;
        state.lastError.clear();
        return true;
    }, error);
    if (!ok) {
        fresh.clear();
        historyChanged = false;
    }
    if (changed) *changed = historyChanged;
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
    if (m_account.isEmpty() || !QDir(m_directory).exists()) return;
    modify([&](State &state) {
        if (state.lastError == message) return false;
        state.lastError = message;
        return true;
    }, nullptr);
}

QList<NotificationStore::Entry> NotificationStore::entries() const
{
    State state;
    load(&state);
    return state.entries;
}

QList<CloudMessage> NotificationStore::notifications() const
{
    QList<CloudMessage> list;
    for (const Entry &entry : entries()) list.append(entry.message);
    return list;
}

bool NotificationStore::markAllRead()
{
    bool changed = false;
    modify([&](State &state) {
        for (Entry &entry : state.entries) {
            if (entry.read) continue;
            entry.read = true;
            changed = true;
        }
        return changed;
    }, nullptr);
    return changed;
}

bool NotificationStore::remove(const QString &id)
{
    bool changed = false;
    modify([&](State &state) {
        for (int i = 0; i < state.entries.size(); ++i) {
            if (state.entries.at(i).message.id != id) continue;
            state.entries.removeAt(i);
            state.removedIds.append(id);
            while (state.removedIds.size() > kRemovedIdsLimit) state.removedIds.removeFirst();
            changed = true;
            break;
        }
        return changed;
    }, nullptr);
    return changed;
}

bool NotificationStore::clear()
{
    bool changed = false;
    modify([&](State &state) {
        QDateTime newest = state.lastSeenCreated;
        for (const Entry &entry : state.entries) {
            if (!newest.isValid() || entry.message.created > newest) newest = entry.message.created;
        }
        changed = !state.entries.isEmpty();
        state.entries.clear();
        state.removedIds.clear();
        if (newest.isValid()) state.clearedBefore = newest;
        return true;
    }, nullptr);
    return changed;
}

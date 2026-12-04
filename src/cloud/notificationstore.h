#ifndef NOTIFICATIONSTORE_H
#define NOTIFICATIONSTORE_H

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

#include "cloudmessage.h"

/**
 * History of received cloud notifications, one file per cloud account
 * (notifications-<key>.json in the app's data directory, key from cloud
 * address and username, see accountKey()). Also remembers the newest entry
 * seen, so a poll only reports what is new. Without an account the history
 * is empty and nothing is written.
 *
 * The file is meant to be shared with the background service later: every
 * change is a read-modify-write under a lock file, written atomically
 * (QSaveFile), so two processes never see half a file or lose an entry.
 *
 * No QtNetwork, no QObject: usable from the unit tests and the service.
 */
class NotificationStore
{
public:
    struct Entry {
        CloudMessage message;
        bool read = false;
        bool hidden = false;    // closed by a hideNotification
    };

    explicit NotificationStore(const QString &directory, const QString &account = QString());

    /**
     * Account of a cloud address and username (empty if either is empty).
     * Same cloud and user give the same key, also with another spelling of
     * the address (case of scheme and host, trailing slash).
     */
    static QString accountKey(const QString &cloudUrl, const QString &user);

    /** Switches to the history of `account` (accountKey()); empty: none. */
    void setAccount(const QString &account);
    QString account() const { return m_account; }

    /** Empty without an account. */
    QString filePath() const;

    /**
     * Takes the answer of a poll (newest first) and returns the entries that
     * are new, oldest first, for system notifications.
     *
     * Everything in the answer that the history lacks is added: new entries
     * unread, older ones (first poll, a gap, "Refresh") as read. Hide
     * requests only grey out the entries they match. The very first poll
     * returns nothing; otherwise the user would get the last 20 messages at
     * once. `changed` tells whether the history itself changed.
     * `by` ("app" / "daemon") is written for diagnosis.
     */
    QList<CloudMessage> commit(const QList<CloudMessage> &newestFirst, const QString &by,
                               QString *error = nullptr, bool *changed = nullptr);

    /** true if `id` is the newest entry already handled (no full fetch needed). */
    bool isNewest(const QString &id) const;
    /** true once a first poll set the starting point. */
    bool hasBaseline() const;

    /** Notes a failed poll in the file (empty clears it). */
    void setLastError(const QString &message);

    /** History, newest first. */
    QList<Entry> entries() const;
    QList<CloudMessage> notifications() const;

    /** These return true if the history changed. Only local, never the cloud. */
    bool markAllRead();
    /** Removed entries do not come back with a later poll. */
    bool remove(const QString &id);
    /** Also keeps everything up to now from coming back. */
    bool clear();

private:
    struct State {
        bool baseline = false;
        QString lastSeenId;
        QDateTime lastSeenCreated;
        QDateTime lastPoll;
        QString lastPollBy;
        QString lastError;
        // Not added again by a poll: cleared up to this time, removed ids.
        QDateTime clearedBefore;
        QStringList removedIds;
        QList<Entry> entries;   // newest first
    };

    bool load(State *state) const;
    bool save(const State &state, QString *error) const;
    /** Lock, load, change (returns whether to save), save. */
    bool modify(const std::function<bool(State &)> &change, QString *error);

    QString lockPath() const;

    QString m_directory;
    QString m_account;
};

#endif // NOTIFICATIONSTORE_H

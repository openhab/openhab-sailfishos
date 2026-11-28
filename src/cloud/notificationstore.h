#ifndef NOTIFICATIONSTORE_H
#define NOTIFICATIONSTORE_H

#include <QDateTime>
#include <QList>
#include <QString>

#include "cloudmessage.h"

/**
 * History of received cloud notifications, notifications.json in the app's
 * data directory. Also remembers the newest entry seen, so a poll only
 * reports what is new.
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
    explicit NotificationStore(const QString &directory);

    QString filePath() const;

    /**
     * Takes the answer of a poll (newest first) and returns the entries that
     * are new, oldest first. They are added to the history (hide requests
     * only grey out the entries they match).
     *
     * The very first poll only remembers where the list stands and returns
     * nothing; otherwise the user would get the last 20 messages at once.
     * `by` ("app" / "daemon") is written for diagnosis.
     */
    QList<CloudMessage> commit(const QList<CloudMessage> &newestFirst, const QString &by,
                               QString *error = nullptr);

    /** true if `id` is the newest entry already handled (no full fetch needed). */
    bool isNewest(const QString &id) const;
    /** true once a first poll set the starting point. */
    bool hasBaseline() const;

    /** Notes a failed poll in the file (empty clears it). */
    void setLastError(const QString &message);

    /** History, newest first. */
    QList<CloudMessage> notifications() const;

private:
    struct State {
        bool baseline = false;
        QString lastSeenId;
        QDateTime lastSeenCreated;
        QDateTime lastPoll;
        QString lastPollBy;
        QString lastError;
        struct Entry {
            CloudMessage message;
            bool read = false;
            bool hidden = false;
        };
        QList<Entry> entries;   // newest first
    };

    bool load(State *state) const;
    bool save(const State &state, QString *error) const;

    QString m_directory;
};

#endif // NOTIFICATIONSTORE_H

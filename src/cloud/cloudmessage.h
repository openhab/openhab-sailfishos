#ifndef CLOUDMESSAGE_H
#define CLOUDMESSAGE_H

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantMap>

/** A button of a notification, e.g. "Close" -> "command:Window:CLOSE". */
struct CloudAction
{
    QString label;
    QString action;
};

/**
 * One entry of GET /api/v1/notifications of the openHAB Cloud.
 *
 * Pure data plus JSON conversion, no QtNetwork: also used by the history file
 * and the unit tests.
 */
class CloudMessage
{
public:
    enum Type {
        Notification,
        // hideNotificationByReferenceId / ...ByTag from a rule: closes shown
        // notifications instead of showing one.
        Hide
    };

    QString id;             // cloud _id, used for deduplication
    QDateTime created;      // UTC
    Type type = Notification;
    QString title;
    QString message;
    QString icon;
    QString severity;
    QString tag;
    QString referenceId;
    QString onClick;
    QString mediaUrl;
    QList<CloudAction> actions;

    bool isValid() const { return !id.isEmpty(); }
    /** severity/tag "critical" or "alarm". */
    bool isCritical() const;

    /** One entry as the cloud sends it. */
    static CloudMessage fromCloudJson(const QJsonObject &obj);
    /** The whole answer (a JSON array, newest first). ok=false if it is none. */
    static QList<CloudMessage> listFromCloudJson(const QByteArray &body, bool *ok);

    /** Format of the local history file. */
    QJsonObject toStoreJson() const;
    static CloudMessage fromStoreJson(const QJsonObject &obj);

    /** For QML. */
    QVariantMap toVariantMap() const;

    static QString typeName(Type type);

    /**
     * The entries of `newestFirst` that came after the last one seen, oldest
     * first (so a later hide can close an earlier notification).
     *
     * Found lastSeenId: everything before it. Otherwise everything created
     * after lastSeenCreated, or everything if that is unknown too.
     */
    static QList<CloudMessage> newSince(const QList<CloudMessage> &newestFirst,
                                        const QString &lastSeenId,
                                        const QDateTime &lastSeenCreated);
};

#endif // CLOUDMESSAGE_H

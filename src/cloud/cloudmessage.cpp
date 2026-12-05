#include "cloudmessage.h"

#include <QJsonArray>
#include <QJsonDocument>

namespace {

QDateTime parseTime(const QString &text)
{
    if (text.isEmpty()) return QDateTime();
    // "2026-11-25T10:12:00.000Z"; Qt::ISODate also reads the milliseconds.
    QDateTime time = QDateTime::fromString(text, Qt::ISODate);
    if (time.isValid()) time = time.toUTC();
    return time;
}

QString formatTime(const QDateTime &time)
{
    return time.isValid() ? time.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ"))
                          : QString();
}

// Strings "Label=action" (openHAB's format) or objects {label|title, action}.
QList<CloudAction> parseActions(const QJsonValue &value)
{
    QList<CloudAction> actions;
    for (const QJsonValue &entry : value.toArray()) {
        CloudAction action;
        if (entry.isString()) {
            const QString raw = entry.toString();
            const int split = raw.indexOf(QLatin1Char('='));
            if (split <= 0) continue;
            action.label = raw.left(split).trimmed();
            action.action = raw.mid(split + 1).trimmed();
        } else if (entry.isObject()) {
            const QJsonObject obj = entry.toObject();
            action.label = obj.value(QStringLiteral("label")).toString(
                        obj.value(QStringLiteral("title")).toString());
            action.action = obj.value(QStringLiteral("action")).toString();
        }
        if (!action.label.isEmpty() && !action.action.isEmpty()) actions.append(action);
    }
    return actions;
}

QString firstNonEmpty(const QString &a, const QString &b)
{
    return a.isEmpty() ? b : a;
}

} // namespace

bool CloudMessage::isCritical() const
{
    for (const QString &value : { severity, tag }) {
        const QString lower = value.toLower();
        if (lower == QLatin1String("critical") || lower == QLatin1String("alarm")) return true;
    }
    return false;
}

QString CloudMessage::typeName(Type type)
{
    return type == Hide ? QStringLiteral("hideNotification") : QStringLiteral("notification");
}

CloudMessage CloudMessage::fromCloudJson(const QJsonObject &obj)
{
    CloudMessage m;
    const QJsonObject payload = obj.value(QStringLiteral("payload")).toObject();

    m.id = obj.value(QStringLiteral("_id")).toString();
    m.created = parseTime(obj.value(QStringLiteral("created")).toString());
    // Older entries have no payload type.
    m.type = payload.value(QStringLiteral("type")).toString() == QLatin1String("hideNotification")
            ? Hide : Notification;
    m.title = payload.value(QStringLiteral("title")).toString();
    m.message = firstNonEmpty(obj.value(QStringLiteral("message")).toString(),
                              payload.value(QStringLiteral("message")).toString());
    m.icon = firstNonEmpty(obj.value(QStringLiteral("icon")).toString(),
                           payload.value(QStringLiteral("icon")).toString());
    m.severity = obj.value(QStringLiteral("severity")).toString();
    m.tag = firstNonEmpty(payload.value(QStringLiteral("tag")).toString(), m.severity);
    m.referenceId = payload.value(QStringLiteral("reference-id")).toString();
    m.onClick = payload.value(QStringLiteral("on-click")).toString();
    m.mediaUrl = payload.value(QStringLiteral("media-attachment-url")).toString();
    m.actions = parseActions(payload.value(QStringLiteral("actions")));
    return m;
}

QList<CloudMessage> CloudMessage::listFromCloudJson(const QByteArray &body, bool *ok)
{
    QList<CloudMessage> list;
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &error);
    if (error.error != QJsonParseError::NoError || !doc.isArray()) {
        if (ok) *ok = false;
        return list;
    }
    for (const QJsonValue &value : doc.array()) {
        const CloudMessage m = fromCloudJson(value.toObject());
        if (m.isValid()) list.append(m);
    }
    if (ok) *ok = true;
    return list;
}

QJsonObject CloudMessage::toStoreJson() const
{
    QJsonArray actionArray;
    for (const CloudAction &action : actions) {
        QJsonObject a;
        a.insert(QStringLiteral("label"), action.label);
        a.insert(QStringLiteral("action"), action.action);
        actionArray.append(a);
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), id);
    obj.insert(QStringLiteral("created"), formatTime(created));
    obj.insert(QStringLiteral("title"), title);
    obj.insert(QStringLiteral("message"), message);
    obj.insert(QStringLiteral("icon"), icon);
    obj.insert(QStringLiteral("severity"), severity);
    obj.insert(QStringLiteral("tag"), tag);
    obj.insert(QStringLiteral("referenceId"), referenceId);
    obj.insert(QStringLiteral("onClick"), onClick);
    obj.insert(QStringLiteral("mediaUrl"), mediaUrl);
    obj.insert(QStringLiteral("actions"), actionArray);
    return obj;
}

CloudMessage CloudMessage::fromStoreJson(const QJsonObject &obj)
{
    CloudMessage m;
    m.id = obj.value(QStringLiteral("id")).toString();
    m.created = parseTime(obj.value(QStringLiteral("created")).toString());
    m.title = obj.value(QStringLiteral("title")).toString();
    m.message = obj.value(QStringLiteral("message")).toString();
    m.icon = obj.value(QStringLiteral("icon")).toString();
    m.severity = obj.value(QStringLiteral("severity")).toString();
    m.tag = obj.value(QStringLiteral("tag")).toString();
    m.referenceId = obj.value(QStringLiteral("referenceId")).toString();
    m.onClick = obj.value(QStringLiteral("onClick")).toString();
    m.mediaUrl = obj.value(QStringLiteral("mediaUrl")).toString();
    m.actions = parseActions(obj.value(QStringLiteral("actions")));
    return m;
}

QVariantMap CloudMessage::toVariantMap() const
{
    QVariantList actionList;
    for (const CloudAction &action : actions) {
        QVariantMap a;
        a.insert(QStringLiteral("label"), action.label);
        a.insert(QStringLiteral("action"), action.action);
        actionList.append(a);
    }
    QVariantMap map;
    map.insert(QStringLiteral("id"), id);
    map.insert(QStringLiteral("created"), formatTime(created));
    map.insert(QStringLiteral("type"), typeName(type));
    map.insert(QStringLiteral("title"), title);
    map.insert(QStringLiteral("message"), message);
    map.insert(QStringLiteral("icon"), icon);
    map.insert(QStringLiteral("severity"), severity);
    map.insert(QStringLiteral("tag"), tag);
    map.insert(QStringLiteral("referenceId"), referenceId);
    map.insert(QStringLiteral("onClick"), onClick);
    map.insert(QStringLiteral("mediaUrl"), mediaUrl);
    map.insert(QStringLiteral("actions"), actionList);
    map.insert(QStringLiteral("critical"), isCritical());
    return map;
}

QList<CloudMessage> CloudMessage::newSince(const QList<CloudMessage> &newestFirst,
                                           const QString &lastSeenId,
                                           const QDateTime &lastSeenCreated)
{
    int end = newestFirst.size();
    bool found = false;
    if (!lastSeenId.isEmpty()) {
        for (int i = 0; i < newestFirst.size(); ++i) {
            if (newestFirst.at(i).id == lastSeenId) {
                end = i;
                found = true;
                break;
            }
        }
    }

    QList<CloudMessage> fresh;
    for (int i = end - 1; i >= 0; --i) {
        const CloudMessage &m = newestFirst.at(i);
        // The last one seen fell out of the list: go by time instead.
        if (!found && lastSeenCreated.isValid() && m.created.isValid()
                && m.created <= lastSeenCreated) {
            continue;
        }
        fresh.append(m);
    }
    return fresh;
}

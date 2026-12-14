#include "daemonsettings.h"

#include <MGConfItem>

namespace {

const QString kPath = QStringLiteral("/apps/harbour-openhab/");

const char *const kKeys[] = {
    "demoMode", "notification_source", "unifiedpush_token",
    "base_url", "username_local", "password_local",
    "remote_enabled", "remote_url", "username_remote", "password_remote",
};

} // namespace

DaemonSettings::DaemonSettings(QObject *parent)
    : QObject(parent)
{
    for (const char *key : kKeys) {
        MGConfItem *entry = new MGConfItem(kPath + QLatin1String(key), this);
        connect(entry, &MGConfItem::valueChanged, this, &DaemonSettings::changed);
        m_items.append(entry);
    }
}

QVariant DaemonSettings::value(const QString &key, const QVariant &fallback) const
{
    for (MGConfItem *entry : m_items) {
        if (entry->key() == kPath + key) return entry->value(fallback);
    }
    return fallback;
}

QString DaemonSettings::decodeSecret(const QString &stored)
{
    if (!stored.startsWith(QLatin1String("b64:"))) return stored;
    return QString::fromUtf8(QByteArray::fromBase64(stored.mid(4).toLatin1()));
}

bool DaemonSettings::pushWanted() const
{
    // Settings.qml defaults demoMode to true until the user turns it off.
    return !value(QStringLiteral("demoMode"), true).toBool()
            && value(QStringLiteral("notification_source")).toString() == QLatin1String("unifiedpush")
            && !token().isEmpty() && !localUrl().isEmpty();
}

QString DaemonSettings::token() const
{
    return decodeSecret(value(QStringLiteral("unifiedpush_token")).toString()).trimmed();
}

QString DaemonSettings::localUrl() const
{
    return value(QStringLiteral("base_url")).toString();
}

QString DaemonSettings::localUser() const
{
    return value(QStringLiteral("username_local")).toString();
}

QString DaemonSettings::localPassword() const
{
    return decodeSecret(value(QStringLiteral("password_local")).toString());
}

bool DaemonSettings::remoteEnabled() const
{
    return value(QStringLiteral("remote_enabled"), false).toBool();
}

QString DaemonSettings::remoteUrl() const
{
    return value(QStringLiteral("remote_url"), QStringLiteral("https://myopenhab.org")).toString();
}

QString DaemonSettings::remoteUser() const
{
    return value(QStringLiteral("username_remote")).toString();
}

QString DaemonSettings::remotePassword() const
{
    return decodeSecret(value(QStringLiteral("password_remote")).toString());
}

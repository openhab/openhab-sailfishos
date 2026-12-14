#include "pushstate.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

namespace {

QString newId()
{
    return QUuid::createUuid().toString().remove(QLatin1Char('{')).remove(QLatin1Char('}'));
}

} // namespace

QString PushState::defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
            + QStringLiteral("/harbour-openhab-daemon/push.json");
}

bool PushState::load(const QString &path)
{
    m_path = path;
    QFile file(path);
    bool loaded = false;
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        token = obj.value(QStringLiteral("token")).toString();
        deviceId = obj.value(QStringLiteral("deviceId")).toString();
        keys.privateKey = WebPush::fromBase64Url(obj.value(QStringLiteral("privateKey")).toString().toLatin1());
        keys.publicKey = WebPush::publicKeyOf(keys.privateKey);
        keys.authSecret = WebPush::fromBase64Url(obj.value(QStringLiteral("auth")).toString().toLatin1());
        distributor = obj.value(QStringLiteral("distributor")).toString();
        vapidKey = obj.value(QStringLiteral("vapidKey")).toString();
        endpoint = obj.value(QStringLiteral("endpoint")).toString();
        loaded = true;
    }

    bool changed = false;
    if (deviceId.isEmpty()) {
        deviceId = newId();
        changed = true;
    }
    if (token.isEmpty() || !keys.isValid()) {
        if (loaded) qWarning() << "[PushState] token or keys missing, creating new ones";
        renew();
        changed = true;
    }
    if (!keys.isValid()) return false;
    return changed ? save() : true;
}

void PushState::renew()
{
    token = newId();
    keys = WebPush::generateKeys();
    vapidKey.clear();
    endpoint.clear();
}

bool PushState::save(QString *error) const
{
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QJsonObject obj;
    obj.insert(QStringLiteral("token"), token);
    obj.insert(QStringLiteral("deviceId"), deviceId);
    obj.insert(QStringLiteral("privateKey"), QString::fromLatin1(WebPush::toBase64Url(keys.privateKey)));
    obj.insert(QStringLiteral("auth"), QString::fromLatin1(WebPush::toBase64Url(keys.authSecret)));
    obj.insert(QStringLiteral("distributor"), distributor);
    obj.insert(QStringLiteral("vapidKey"), vapidKey);
    obj.insert(QStringLiteral("endpoint"), endpoint);

    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = file.errorString();
        qWarning() << "[PushState] cannot write" << m_path << file.errorString();
        return false;
    }
    file.write(QJsonDocument(obj).toJson());
    if (!file.commit()) {
        if (error) *error = file.errorString();
        qWarning() << "[PushState] cannot write" << m_path << file.errorString();
        return false;
    }
    // Holds the private key.
    QFile::setPermissions(m_path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

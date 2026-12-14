#ifndef PUSHSTATE_H
#define PUSHSTATE_H

#include <QString>

#include "webpushcrypto.h"

/**
 * What the service must keep across restarts, in one JSON file
 * (~/.config/harbour-openhab-daemon/push.json, mode 0600):
 *
 * - the token that identifies this connector at the distributor (Foghorn),
 * - the device id under which the add-on knows this phone,
 * - the Web Push keys. Losing them breaks every push to the endpoint the
 *   add-on already has, so they are created once and then kept.
 */
class PushState
{
public:
    QString token;          // connector token for the distributor
    QString deviceId;       // device id at the openHAB add-on
    WebPush::Keys keys;
    QString distributor;    // bus name of the distributor in use
    QString vapidKey;       // add-on key the registration was made with
    QString endpoint;       // last endpoint from the distributor

    static QString defaultPath();

    /** Loads `path`; creates token, device id and keys where missing. */
    bool load(const QString &path = defaultPath());
    /** Written atomically. */
    bool save(QString *error = nullptr) const;

    /** New token and keys, e.g. when the add-on's VAPID key changed. */
    void renew();

private:
    QString m_path;
};

#endif // PUSHSTATE_H

#ifndef WEBPUSHCRYPTO_H
#define WEBPUSHCRYPTO_H

#include <QByteArray>
#include <QString>

/**
 * Receiving side of Web Push message encryption (RFC 8291, content coding
 * aes128gcm from RFC 8188), on top of OpenSSL's libcrypto (1.1 or 3, loaded
 * at run time).
 *
 * The keys belong to this device: the public key and the auth secret are
 * handed to the openHAB add-on, which encrypts every push with them.
 */
namespace WebPush {

struct Keys
{
    QByteArray privateKey;  // P-256 scalar, 32 bytes
    QByteArray publicKey;   // uncompressed point, 65 bytes ("p256dh")
    QByteArray authSecret;  // 16 random bytes ("auth")

    bool isValid() const
    {
        return privateKey.size() == 32 && publicKey.size() == 65 && authSecret.size() == 16;
    }
};

/** libcrypto loaded; else `error` says why and every call below fails. */
bool cryptoAvailable(QString *library = nullptr, QString *error = nullptr);

/** New key pair and auth secret. Invalid Keys if OpenSSL fails. */
Keys generateKeys();

/** Public key of a private key (32 bytes), empty on error. */
QByteArray publicKeyOf(const QByteArray &privateKey);

/**
 * Decrypts one push body. Only a single record is supported, which is all a
 * push service carries (at most 4096 bytes). Returns the plaintext without
 * padding; on failure an empty array and a reason in `error`.
 */
QByteArray decrypt(const QByteArray &body, const Keys &keys, QString *error = nullptr);

QByteArray toBase64Url(const QByteArray &data);
QByteArray fromBase64Url(const QByteArray &text);

} // namespace WebPush

#endif // WEBPUSHCRYPTO_H

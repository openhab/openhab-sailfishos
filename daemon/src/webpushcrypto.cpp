#include "webpushcrypto.h"

#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/ecdh.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/obj_mac.h>
#include <openssl/rand.h>

#include <memory>

namespace WebPush {

namespace {

// The EC_KEY functions are deprecated in OpenSSL 3 but still there, and the
// only API that also exists in OpenSSL 1.1 (Sailfish OS 4).
using KeyPtr = std::unique_ptr<EC_KEY, decltype(&EC_KEY_free)>;
using PointPtr = std::unique_ptr<EC_POINT, decltype(&EC_POINT_free)>;
using BigNumPtr = std::unique_ptr<BIGNUM, decltype(&BN_free)>;
using CipherPtr = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;

const int kSaltSize = 16;
const int kHeaderSize = kSaltSize + 4 + 1;  // salt, record size, key id length
const int kPublicKeySize = 65;
const int kTagSize = 16;

const uchar *bytes(const QByteArray &data)
{
    return reinterpret_cast<const uchar *>(data.constData());
}

QByteArray pointBytes(const EC_GROUP *group, const EC_POINT *point)
{
    QByteArray out(kPublicKeySize, '\0');
    const size_t size = EC_POINT_point2oct(group, point, POINT_CONVERSION_UNCOMPRESSED,
                                           reinterpret_cast<uchar *>(out.data()),
                                           out.size(), nullptr);
    return size == size_t(kPublicKeySize) ? out : QByteArray();
}

KeyPtr keyFromPrivate(const QByteArray &privateKey)
{
    KeyPtr key(EC_KEY_new_by_curve_name(NID_X9_62_prime256v1), EC_KEY_free);
    if (!key || privateKey.size() != 32) return KeyPtr(nullptr, EC_KEY_free);
    const EC_GROUP *group = EC_KEY_get0_group(key.get());
    BigNumPtr scalar(BN_bin2bn(bytes(privateKey), privateKey.size(), nullptr), BN_free);
    PointPtr point(EC_POINT_new(group), EC_POINT_free);
    if (!scalar || !point
            || EC_POINT_mul(group, point.get(), scalar.get(), nullptr, nullptr, nullptr) != 1
            || EC_KEY_set_private_key(key.get(), scalar.get()) != 1
            || EC_KEY_set_public_key(key.get(), point.get()) != 1) {
        return KeyPtr(nullptr, EC_KEY_free);
    }
    return key;
}

QByteArray hmacSha256(const QByteArray &key, const QByteArray &data)
{
    QByteArray out(32, '\0');
    unsigned int size = 0;
    if (!HMAC(EVP_sha256(), key.constData(), key.size(), bytes(data), data.size(),
              reinterpret_cast<uchar *>(out.data()), &size) || size != 32) {
        return QByteArray();
    }
    return out;
}

// HKDF (RFC 5869) with output length up to 32 bytes: a single expand block.
QByteArray hkdf(const QByteArray &salt, const QByteArray &ikm, const QByteArray &info, int length)
{
    const QByteArray prk = hmacSha256(salt, ikm);
    if (prk.isEmpty()) return QByteArray();
    return hmacSha256(prk, info + '\x01').left(length);
}

QByteArray fail(QString *error, const QString &reason)
{
    if (error) *error = reason;
    return QByteArray();
}

} // namespace

Keys generateKeys()
{
    Keys keys;
    KeyPtr key(EC_KEY_new_by_curve_name(NID_X9_62_prime256v1), EC_KEY_free);
    if (!key || EC_KEY_generate_key(key.get()) != 1) return keys;
    QByteArray privateKey(32, '\0');
    if (BN_bn2binpad(EC_KEY_get0_private_key(key.get()),
                     reinterpret_cast<uchar *>(privateKey.data()), 32) != 32) {
        return keys;
    }
    QByteArray auth(16, '\0');
    if (RAND_bytes(reinterpret_cast<uchar *>(auth.data()), auth.size()) != 1) return keys;
    keys.privateKey = privateKey;
    keys.publicKey = pointBytes(EC_KEY_get0_group(key.get()), EC_KEY_get0_public_key(key.get()));
    keys.authSecret = auth;
    return keys;
}

QByteArray publicKeyOf(const QByteArray &privateKey)
{
    KeyPtr key = keyFromPrivate(privateKey);
    if (!key) return QByteArray();
    return pointBytes(EC_KEY_get0_group(key.get()), EC_KEY_get0_public_key(key.get()));
}

QByteArray decrypt(const QByteArray &body, const Keys &keys, QString *error)
{
    if (!keys.isValid()) return fail(error, QStringLiteral("no keys"));
    if (body.size() < kHeaderSize) return fail(error, QStringLiteral("too short"));

    const QByteArray salt = body.left(kSaltSize);
    const quint32 recordSize = (quint32(uchar(body.at(16))) << 24) | (quint32(uchar(body.at(17))) << 16)
            | (quint32(uchar(body.at(18))) << 8) | quint32(uchar(body.at(19)));
    const int keyIdSize = uchar(body.at(20));
    if (keyIdSize != kPublicKeySize) return fail(error, QStringLiteral("no sender key"));
    if (body.size() < kHeaderSize + keyIdSize + kTagSize + 1) {
        return fail(error, QStringLiteral("too short"));
    }
    const QByteArray senderKey = body.mid(kHeaderSize, keyIdSize);
    const QByteArray record = body.mid(kHeaderSize + keyIdSize);
    if (recordSize < 18 || quint32(record.size()) > recordSize) {
        return fail(error, QStringLiteral("more than one record"));
    }

    // Shared secret with the sender's one-time key.
    KeyPtr key = keyFromPrivate(keys.privateKey);
    if (!key) return fail(error, QStringLiteral("invalid private key"));
    const EC_GROUP *group = EC_KEY_get0_group(key.get());
    PointPtr peer(EC_POINT_new(group), EC_POINT_free);
    if (!peer || EC_POINT_oct2point(group, peer.get(), bytes(senderKey), senderKey.size(),
                                    nullptr) != 1) {
        return fail(error, QStringLiteral("invalid sender key"));
    }
    QByteArray shared(32, '\0');
    if (ECDH_compute_key(shared.data(), shared.size(), peer.get(), key.get(), nullptr) != 32) {
        return fail(error, QStringLiteral("key agreement failed"));
    }

    // RFC 8291 section 3.4, then RFC 8188 section 2.2/2.3.
    const QByteArray keyInfo = QByteArray("WebPush: info") + '\0' + keys.publicKey + senderKey;
    const QByteArray ikm = hkdf(keys.authSecret, shared, keyInfo, 32);
    const QByteArray cek = hkdf(salt, ikm, QByteArray("Content-Encoding: aes128gcm") + '\0', 16);
    const QByteArray nonce = hkdf(salt, ikm, QByteArray("Content-Encoding: nonce") + '\0', 12);
    if (ikm.size() != 32 || cek.size() != 16 || nonce.size() != 12) {
        return fail(error, QStringLiteral("key derivation failed"));
    }

    const QByteArray cipherText = record.left(record.size() - kTagSize);
    QByteArray tag = record.right(kTagSize);
    QByteArray plain(cipherText.size(), '\0');
    CipherPtr ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    int written = 0;
    int finalWritten = 0;
    if (!ctx
            || EVP_DecryptInit_ex(ctx.get(), EVP_aes_128_gcm(), nullptr, nullptr, nullptr) != 1
            || EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, nonce.size(), nullptr) != 1
            || EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, bytes(cek), bytes(nonce)) != 1
            || EVP_DecryptUpdate(ctx.get(), reinterpret_cast<uchar *>(plain.data()), &written,
                                 bytes(cipherText), cipherText.size()) != 1
            || EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, kTagSize, tag.data()) != 1
            || EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<uchar *>(plain.data()) + written,
                                   &finalWritten) != 1) {
        // Wrong keys (e.g. new keys, old endpoint) end up here.
        return fail(error, QStringLiteral("decryption failed"));
    }
    plain.truncate(written + finalWritten);

    // Padding: delimiter 0x02 (last record), then zeros.
    int end = plain.size();
    while (end > 0 && plain.at(end - 1) == '\0') --end;
    if (end == 0 || plain.at(end - 1) != '\x02') return fail(error, QStringLiteral("bad padding"));
    if (error) error->clear();
    return plain.left(end - 1);
}

QByteArray toBase64Url(const QByteArray &data)
{
    return data.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QByteArray fromBase64Url(const QByteArray &text)
{
    return QByteArray::fromBase64(text.trimmed(), QByteArray::Base64UrlEncoding);
}

} // namespace WebPush

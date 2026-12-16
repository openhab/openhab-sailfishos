#include "webpushcrypto.h"

#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/ecdh.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/rand.h>

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>

#include <dlfcn.h>
#include <memory>

namespace WebPush {

namespace {

// libcrypto is loaded at run time, not linked: Sailfish OS 4 has OpenSSL 1.1,
// Sailfish OS 5 OpenSSL 3, and one package serves both. The headers only
// give the signatures. The EC_KEY functions are deprecated in OpenSSL 3 but
// still there, and the only API that also exists in OpenSSL 1.1.
#define CRYPTO_FUNCTIONS(F) \
    F(BN_bin2bn) F(BN_bn2binpad) F(BN_free) \
    F(EC_KEY_free) F(EC_KEY_generate_key) F(EC_KEY_get0_group) \
    F(EC_KEY_get0_private_key) F(EC_KEY_get0_public_key) F(EC_KEY_new_by_curve_name) \
    F(EC_KEY_set_private_key) F(EC_KEY_set_public_key) \
    F(EC_POINT_free) F(EC_POINT_mul) F(EC_POINT_new) F(EC_POINT_oct2point) \
    F(EC_POINT_point2oct) F(ECDH_compute_key) \
    F(EVP_CIPHER_CTX_ctrl) F(EVP_CIPHER_CTX_free) F(EVP_CIPHER_CTX_new) \
    F(EVP_DecryptFinal_ex) F(EVP_DecryptInit_ex) F(EVP_DecryptUpdate) F(EVP_aes_128_gcm) \
    F(RAND_bytes)

struct Crypto
{
#define DECLARE(name) decltype(&::name) name = nullptr;
    CRYPTO_FUNCTIONS(DECLARE)
#undef DECLARE
    QString library;
    QString error;
};

Crypto load()
{
    Crypto c;
    const char *names[] = { "libcrypto.so.3", "libcrypto.so.1.1" };
    void *handle = nullptr;
    // One already in the process (through Qt) first, so only one is used.
    for (const char *name : names) {
        if ((handle = dlopen(name, RTLD_NOW | RTLD_NOLOAD))) { c.library = name; break; }
    }
    for (const char *name : names) {
        if (handle) break;
        if ((handle = dlopen(name, RTLD_NOW))) c.library = name;
    }
    if (!handle) {
        c.error = QStringLiteral("libcrypto not found");
        return c;
    }
#define RESOLVE(name) \
    c.name = reinterpret_cast<decltype(&::name)>(dlsym(handle, #name)); \
    if (!c.name && c.error.isEmpty()) c.error = c.library + QStringLiteral(" lacks " #name);
    CRYPTO_FUNCTIONS(RESOLVE)
#undef RESOLVE
    return c;
}

const Crypto &crypto()
{
    static const Crypto c = load();
    return c;
}

bool ready()
{
    return crypto().error.isEmpty();
}

void freeKey(EC_KEY *key) { crypto().EC_KEY_free(key); }
void freePoint(EC_POINT *point) { crypto().EC_POINT_free(point); }
void freeBigNum(BIGNUM *number) { crypto().BN_free(number); }
void freeCipher(EVP_CIPHER_CTX *ctx) { crypto().EVP_CIPHER_CTX_free(ctx); }

using KeyPtr = std::unique_ptr<EC_KEY, void (*)(EC_KEY *)>;
using PointPtr = std::unique_ptr<EC_POINT, void (*)(EC_POINT *)>;
using BigNumPtr = std::unique_ptr<BIGNUM, void (*)(BIGNUM *)>;
using CipherPtr = std::unique_ptr<EVP_CIPHER_CTX, void (*)(EVP_CIPHER_CTX *)>;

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
    const size_t size = crypto().EC_POINT_point2oct(group, point, POINT_CONVERSION_UNCOMPRESSED,
                                           reinterpret_cast<uchar *>(out.data()),
                                           out.size(), nullptr);
    return size == size_t(kPublicKeySize) ? out : QByteArray();
}

KeyPtr keyFromPrivate(const QByteArray &privateKey)
{
    const Crypto &c = crypto();
    if (!ready() || privateKey.size() != 32) return KeyPtr(nullptr, freeKey);
    KeyPtr key(c.EC_KEY_new_by_curve_name(NID_X9_62_prime256v1), freeKey);
    if (!key) return key;
    const EC_GROUP *group = c.EC_KEY_get0_group(key.get());
    BigNumPtr scalar(c.BN_bin2bn(bytes(privateKey), privateKey.size(), nullptr), freeBigNum);
    PointPtr point(c.EC_POINT_new(group), freePoint);
    if (!scalar || !point
            || c.EC_POINT_mul(group, point.get(), scalar.get(), nullptr, nullptr, nullptr) != 1
            || c.EC_KEY_set_private_key(key.get(), scalar.get()) != 1
            || c.EC_KEY_set_public_key(key.get(), point.get()) != 1) {
        return KeyPtr(nullptr, freeKey);
    }
    return key;
}

QByteArray hmacSha256(const QByteArray &key, const QByteArray &data)
{
    return QMessageAuthenticationCode::hash(data, key, QCryptographicHash::Sha256);
}

// HKDF (RFC 5869) with output length up to 32 bytes: a single expand block.
QByteArray hkdf(const QByteArray &salt, const QByteArray &ikm, const QByteArray &info, int length)
{
    const QByteArray prk = hmacSha256(salt, ikm);
    return hmacSha256(prk, info + '\x01').left(length);
}

QByteArray fail(QString *error, const QString &reason)
{
    if (error) *error = reason;
    return QByteArray();
}

} // namespace

bool cryptoAvailable(QString *library, QString *error)
{
    if (library) *library = crypto().library;
    if (error) *error = crypto().error;
    return ready();
}

Keys generateKeys()
{
    Keys keys;
    if (!ready()) return keys;
    const Crypto &c = crypto();
    KeyPtr key(c.EC_KEY_new_by_curve_name(NID_X9_62_prime256v1), freeKey);
    if (!key || c.EC_KEY_generate_key(key.get()) != 1) return keys;
    QByteArray privateKey(32, '\0');
    if (c.BN_bn2binpad(c.EC_KEY_get0_private_key(key.get()),
                       reinterpret_cast<uchar *>(privateKey.data()), 32) != 32) {
        return keys;
    }
    QByteArray auth(16, '\0');
    if (c.RAND_bytes(reinterpret_cast<uchar *>(auth.data()), auth.size()) != 1) return keys;
    keys.privateKey = privateKey;
    keys.publicKey = pointBytes(c.EC_KEY_get0_group(key.get()), c.EC_KEY_get0_public_key(key.get()));
    keys.authSecret = auth;
    return keys;
}

QByteArray publicKeyOf(const QByteArray &privateKey)
{
    KeyPtr key = keyFromPrivate(privateKey);
    if (!key) return QByteArray();
    const Crypto &c = crypto();
    return pointBytes(c.EC_KEY_get0_group(key.get()), c.EC_KEY_get0_public_key(key.get()));
}

QByteArray decrypt(const QByteArray &body, const Keys &keys, QString *error)
{
    if (!ready()) return fail(error, crypto().error);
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
    const Crypto &c = crypto();
    const EC_GROUP *group = c.EC_KEY_get0_group(key.get());
    PointPtr peer(c.EC_POINT_new(group), freePoint);
    if (!peer || c.EC_POINT_oct2point(group, peer.get(), bytes(senderKey), senderKey.size(),
                                      nullptr) != 1) {
        return fail(error, QStringLiteral("invalid sender key"));
    }
    QByteArray shared(32, '\0');
    if (c.ECDH_compute_key(shared.data(), shared.size(), peer.get(), key.get(), nullptr) != 32) {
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
    CipherPtr ctx(c.EVP_CIPHER_CTX_new(), freeCipher);
    int written = 0;
    int finalWritten = 0;
    if (!ctx
            || c.EVP_DecryptInit_ex(ctx.get(), c.EVP_aes_128_gcm(), nullptr, nullptr, nullptr) != 1
            || c.EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, nonce.size(), nullptr) != 1
            || c.EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, bytes(cek), bytes(nonce)) != 1
            || c.EVP_DecryptUpdate(ctx.get(), reinterpret_cast<uchar *>(plain.data()), &written,
                                   bytes(cipherText), cipherText.size()) != 1
            || c.EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, kTagSize, tag.data()) != 1
            || c.EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<uchar *>(plain.data()) + written,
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

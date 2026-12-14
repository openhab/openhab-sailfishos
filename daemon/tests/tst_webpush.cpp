#include <QtTest>

#include "webpushcrypto.h"

using namespace WebPush;

namespace {

// RFC 8291, Appendix A.
const char *kReceiverPrivate = "q1dXpw3UpT5VOmu_cf_v6ih07Aems3njxI-JWgLcM94";
const char *kReceiverPublic = "BCVxsr7N_eNgVRqvHtD0zTZsEc6-VV-JvLexhqUzORcxaOzi6-AYWXvTBHm4bjyPjs7Vd8pZGH6SRpkNtoIAiw4";
const char *kAuthSecret = "BTBZMqHH6r4Tts7J_aSIgg";
const char *kMessage =
        "DGv6ra1nlYgDCS1FRnbzlwAAEABBBP4z9KsN6nGRTbVYI_c7VJSPQTBtkgcy27mlmlMoZIIgDll6e3vCYLocInmYWAmS6TlzAC8wEqKK6PBru3jl7A_yl95bQpu6cVPTpK4Mqgkf1CXztLVBSt2Ks3oZwbuwXPXLWyouBWLVWGNWQexSgSxsj_Qulcy4a-fN";

Keys rfcKeys()
{
    Keys keys;
    keys.privateKey = fromBase64Url(kReceiverPrivate);
    keys.publicKey = fromBase64Url(kReceiverPublic);
    keys.authSecret = fromBase64Url(kAuthSecret);
    return keys;
}

} // namespace

class tst_WebPush : public QObject
{
    Q_OBJECT

private slots:
    void base64Url();
    void rfc8291_decrypts();
    void publicKeyOf_matchesRfc();
    void wrongAuth_fails();
    void tampered_fails();
    void truncated_fails();
    void generateKeys_valid();
};

void tst_WebPush::base64Url()
{
    const QByteArray data("\xfb\xff\x00\x01", 4);
    QCOMPARE(toBase64Url(data), QByteArray("-_8AAQ"));
    QCOMPARE(fromBase64Url("-_8AAQ"), data);
}

void tst_WebPush::rfc8291_decrypts()
{
    QString error;
    const QByteArray plain = decrypt(fromBase64Url(kMessage), rfcKeys(), &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(plain, QByteArray("When I grow up, I want to be a watermelon"));
}

void tst_WebPush::publicKeyOf_matchesRfc()
{
    QCOMPARE(publicKeyOf(fromBase64Url(kReceiverPrivate)), fromBase64Url(kReceiverPublic));
}

void tst_WebPush::wrongAuth_fails()
{
    Keys keys = rfcKeys();
    keys.authSecret[0] = char(keys.authSecret.at(0) ^ 1);
    QString error;
    QVERIFY(decrypt(fromBase64Url(kMessage), keys, &error).isEmpty());
    QCOMPARE(error, QString("decryption failed"));
}

void tst_WebPush::tampered_fails()
{
    QByteArray body = fromBase64Url(kMessage);
    body[body.size() - 20] = char(body.at(body.size() - 20) ^ 1);
    QString error;
    QVERIFY(decrypt(body, rfcKeys(), &error).isEmpty());
    QVERIFY(!error.isEmpty());
}

void tst_WebPush::truncated_fails()
{
    QString error;
    QVERIFY(decrypt(fromBase64Url(kMessage).left(40), rfcKeys(), &error).isEmpty());
    QVERIFY(!error.isEmpty());
    QVERIFY(decrypt(QByteArray(), rfcKeys(), &error).isEmpty());
}

void tst_WebPush::generateKeys_valid()
{
    const Keys a = generateKeys();
    const Keys b = generateKeys();
    QVERIFY(a.isValid());
    QCOMPARE(a.publicKey.at(0), '\x04');
    QCOMPARE(publicKeyOf(a.privateKey), a.publicKey);
    QVERIFY(a.privateKey != b.privateKey);
    QVERIFY(a.authSecret != b.authSecret);
}

QTEST_APPLESS_MAIN(tst_WebPush)

#include "tst_webpush.moc"

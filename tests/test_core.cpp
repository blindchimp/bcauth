#include "core/Aead.h"
#include "core/Base32.h"
#include "core/Kdf.h"
#include "core/MigrationParser.h"
#include "core/Otp.h"
#include "core/Secure.h"
#include "core/VaultStore.h"

#include "migration.qpb.h"

#include <QProtobufSerializer>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

class CoreTests : public QObject {
    Q_OBJECT

private slots:
    void base32();
    void hotp();
    void totp();
    void aead();
    void kdf();
    void migration();
    void otpAuthUri();
    void secureMemory();
    void vaultRoundTrip();
    void vaultConflict();
    void writableLockOwnership();
};

void CoreTests::base32()
{
    QCOMPARE(Base32::encode(QByteArray()), QString());
    QCOMPARE(Base32::encode(QByteArray("f")), QString("MY======"));
    QCOMPARE(Base32::encode(QByteArray("fo")), QString("MZXQ===="));
    QCOMPARE(Base32::encode(QByteArray("foo")), QString("MZXW6==="));
    QCOMPARE(Base32::encode(QByteArray("foob")), QString("MZXW6YQ="));
    QCOMPARE(Base32::encode(QByteArray("fooba")), QString("MZXW6YTB"));
    QCOMPARE(Base32::encode(QByteArray("foobar")), QString("MZXW6YTBOI======"));

    QCOMPARE(Base32::decode(QString("MY======")), QByteArray("f"));
    QCOMPARE(Base32::decode(QString("mzxw6ytboi")), QByteArray("foobar"));
    QVERIFY(Base32::decode(QString("not base32!")).isEmpty());
}

void CoreTests::hotp()
{
    const QByteArray secret("12345678901234567890");
    const QStringList expected = {
        "755224", "287082", "359152", "969429", "338314",
        "254676", "287922", "162583", "399871", "520489",
    };

    for (int counter = 0; counter < expected.size(); ++counter) {
        QCOMPARE(Otp::hotp(secret, quint64(counter), OtpAlgorithm::Sha1, 6),
                 expected.at(counter));
    }
}

void CoreTests::totp()
{
    const QByteArray sha1Secret("12345678901234567890");
    QCOMPARE(Otp::totp(sha1Secret, OtpAlgorithm::Sha1, 8, 30, 59),
             QString("94287082"));
    QCOMPARE(Otp::totp(sha1Secret, OtpAlgorithm::Sha1, 8, 30, 1111111109),
             QString("07081804"));

    const QByteArray sha256Secret("12345678901234567890123456789012");
    QCOMPARE(Otp::totp(sha256Secret, OtpAlgorithm::Sha256, 8, 30, 59),
             QString("46119246"));

    const QByteArray sha512Secret(
        "1234567890123456789012345678901234567890123456789012345678901234");
    QCOMPARE(Otp::totp(sha512Secret, OtpAlgorithm::Sha512, 8, 30, 59),
             QString("90693936"));

    QCOMPARE(Otp::secondsRemaining(30, 59), 1);
    QCOMPARE(Otp::timeCounter(30, 59), quint64(1));
}

void CoreTests::aead()
{
    const QByteArray key = Aead::randomBytes(Aead::KeySize);
    const QByteArray plaintext("a secret that must stay secret");
    const QByteArray aad("vault-id:row-id");

    QString error;
    QByteArray blob = Aead::encrypt(key, plaintext, aad, &error);
    QVERIFY2(!blob.isEmpty(), qPrintable(error));

    QByteArray decrypted = Aead::decrypt(key, blob, aad, &error);
    QVERIFY2(!decrypted.isEmpty(), qPrintable(error));
    QCOMPARE(decrypted, plaintext);

    blob[blob.size() - 1] = char(blob.at(blob.size() - 1) ^ 0x01);
    QVERIFY(Aead::decrypt(key, blob, aad, &error).isEmpty());

    blob = Aead::encrypt(key, plaintext, aad, &error);
    QVERIFY(Aead::decrypt(key, blob, QByteArray("different-aad"), &error).isEmpty());
}

void CoreTests::kdf()
{
    const KdfParams params{8 * 1024, 1, 1};
    const QByteArray salt = Kdf::randomBytes(Kdf::SaltSize);
    const QByteArray salt2 = Kdf::randomBytes(Kdf::SaltSize);

    QString error;
    const QByteArray key1 = Kdf::derive(QStringLiteral("password"), salt, params, &error);
    const QByteArray key2 = Kdf::derive(QStringLiteral("password"), salt, params, &error);
    const QByteArray key3 = Kdf::derive(QStringLiteral("password"), salt2, params, &error);

    QVERIFY2(!key1.isEmpty(), qPrintable(error));
    QCOMPARE(key1.size(), Kdf::KeySize);
    QCOMPARE(key1, key2);
    QVERIFY(key1 != key3);
}

void CoreTests::migration()
{
    googleauth::MigrationPayload payload;
    payload.setVersion(1);
    payload.setBatchSize(1);
    payload.setBatchIndex(0);
    payload.setBatchId(42);

    googleauth::MigrationPayload::OtpParameters parameter;
    parameter.setSecret(QByteArray::fromHex("3132333435363738393031323334353637383930"));
    parameter.setName(QStringLiteral("alice@example.com"));
    parameter.setIssuer(QStringLiteral("Example"));
    parameter.setAlgorithm(googleauth::MigrationPayload::Algorithm::SHA1);
    parameter.setDigits(googleauth::MigrationPayload::DigitCount::SIX);
    parameter.setType(googleauth::MigrationPayload::OtpType::TOTP);
    parameter.setCounter(0);

    QList<googleauth::MigrationPayload::OtpParameters> parameters;
    parameters.append(parameter);
    payload.setOtpParameters(parameters);

    QProtobufSerializer serializer;
    const QByteArray serialized = payload.serialize(&serializer);
    QVERIFY(!serialized.isEmpty());

    const QString encoded = QString::fromLatin1(serialized.toBase64());
    const QString uri = QStringLiteral("otpauth-migration://offline?data=")
        + QString::fromLatin1(QUrl::toPercentEncoding(encoded));

    QString error;
    const MigrationResult result = MigrationParser::parseUri(uri, &error);
    QVERIFY2(!result.accounts.isEmpty(), qPrintable(error));
    QCOMPARE(result.accounts.size(), 1);
    QCOMPARE(result.accounts.first().issuer, QStringLiteral("Example"));
    QCOMPARE(result.accounts.first().name, QStringLiteral("alice@example.com"));
    QCOMPARE(result.accounts.first().secret, parameter.secret());
    QCOMPARE(result.accounts.first().digits, 6);
    QCOMPARE(result.accounts.first().type, OtpType::Totp);
}

void CoreTests::otpAuthUri()
{
    const QString uri = QStringLiteral(
        "otpauth://totp/Example:alice%40example.com"
        "?secret=JBSWY3DPEHPK3PXP&issuer=Example&algorithm=SHA1&digits=6&period=30");

    bool ok = false;
    QString error;
    const Account account = MigrationParser::parseOtpAuthUri(uri, &ok, &error);
    QVERIFY2(ok, qPrintable(error));
    QCOMPARE(account.issuer, QStringLiteral("Example"));
    QCOMPARE(account.name, QStringLiteral("alice@example.com"));
    QCOMPARE(account.digits, 6);
    QCOMPARE(account.period, 30);
    QCOMPARE(account.type, OtpType::Totp);
    QVERIFY(!account.secret.isEmpty());
}

void CoreTests::secureMemory()
{
    char buffer[8] = {'s', 'e', 'c', 'r', 'e', 't', '!', '!'};
    Secure::zero(buffer, sizeof(buffer));
    for (char byte : buffer)
        QCOMPARE(byte, '\0');

    QByteArray bytes("sensitive");
    Secure::clear(bytes);
    QVERIFY(bytes.isEmpty());

    QString text = QStringLiteral("password");
    Secure::clear(text);
    QVERIFY(text.isEmpty());
}

void CoreTests::vaultRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vault.sqlite"));

    const KdfParams params{8 * 1024, 1, 1};
    VaultMeta meta;
    meta.vaultId = Aead::randomBytes(16);
    meta.salt = Kdf::randomBytes(Kdf::SaltSize);
    meta.kdf = params;
    meta.revision = 0;

    QString error;
    const QByteArray key = Kdf::derive(QStringLiteral("old-password"), meta.salt,
                                      meta.kdf, &error);
    QVERIFY2(!key.isEmpty(), qPrintable(error));

    VaultStore store;
    QVERIFY2(store.createWithKey(path, meta, key, &error), qPrintable(error));

    Account account;
    account.issuer = QStringLiteral("Example");
    account.name = QStringLiteral("alice@example.com");
    account.secret = QByteArray::fromHex("3132333435363738393031323334353637383930");
    account.type = OtpType::Totp;
    account.digits = 6;
    account.period = 30;
    QVERIFY2(store.setWritable(true, &error), qPrintable(error));
    QVERIFY2(store.addAccount(account, &error), qPrintable(error));
    QCOMPARE(store.accounts().size(), 1);

    store.lock();

    VaultMeta diskMeta;
    QVERIFY2(VaultStore::readMeta(path, &diskMeta, &error), qPrintable(error));
    const QByteArray diskKey = Kdf::derive(QStringLiteral("old-password"),
                                           diskMeta.salt, diskMeta.kdf, &error);

    VaultStore unlocked;
    QVERIFY2(unlocked.unlockWithKey(path, diskMeta, diskKey, &error),
             qPrintable(error));
    QCOMPARE(unlocked.accounts().size(), 1);
    QCOMPARE(unlocked.accounts().first().name, account.name);
    QCOMPARE(unlocked.accounts().first().secret, account.secret);

    const QByteArray wrongKey = Kdf::derive(QStringLiteral("wrong-password"),
                                            diskMeta.salt, diskMeta.kdf, &error);
    VaultStore wrong;
    QVERIFY(!wrong.unlockWithKey(path, diskMeta, wrongKey, &error));

    VaultMeta newMeta = unlocked.meta();
    newMeta.salt = Kdf::randomBytes(Kdf::SaltSize);
    const QByteArray newKey = Kdf::derive(QStringLiteral("new-password"),
                                          newMeta.salt, newMeta.kdf, &error);
    QVERIFY2(unlocked.setWritable(true, &error), qPrintable(error));
    QVERIFY2(unlocked.changePasswordWithKey(newMeta, newKey, &error),
             qPrintable(error));
    unlocked.lock();

    VaultMeta changedMeta;
    QVERIFY2(VaultStore::readMeta(path, &changedMeta, &error), qPrintable(error));
    QCOMPARE(changedMeta.salt, newMeta.salt);

    const QByteArray oldKeyAgain = Kdf::derive(QStringLiteral("old-password"),
                                               changedMeta.salt,
                                               changedMeta.kdf, &error);
    VaultStore oldPasswordStore;
    QVERIFY(!oldPasswordStore.unlockWithKey(path, changedMeta, oldKeyAgain, &error));

    const QByteArray finalKey = Kdf::derive(QStringLiteral("new-password"),
                                            changedMeta.salt, changedMeta.kdf, &error);
    VaultStore finalStore;
    QVERIFY2(finalStore.unlockWithKey(path, changedMeta, finalKey, &error),
             qPrintable(error));
    QCOMPARE(finalStore.accounts().size(), 1);
    QVERIFY2(finalStore.setWritable(true, &error), qPrintable(error));
    QVERIFY2(finalStore.deleteAccount(finalStore.accounts().first().id, &error),
             qPrintable(error));
    QCOMPARE(finalStore.accounts().size(), 0);
}

void CoreTests::vaultConflict()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vault.sqlite"));

    QString error;
    QVERIFY2(VaultStore().create(path, QStringLiteral("password"), &error),
             qPrintable(error));

    VaultMeta meta;
    QVERIFY2(VaultStore::readMeta(path, &meta, &error), qPrintable(error));
    const QByteArray key = Kdf::derive(QStringLiteral("password"), meta.salt,
                                      meta.kdf, &error);

    VaultStore writer1;
    VaultStore writer2;
    QVERIFY2(writer1.unlockWithKey(path, meta, key, &error), qPrintable(error));
    QVERIFY2(writer2.unlockWithKey(path, meta, key, &error), qPrintable(error));

    Account first;
    first.issuer = QStringLiteral("First");
    first.name = QStringLiteral("first");
    first.secret = QByteArray("12345678901234567890");
    QVERIFY2(writer1.setWritable(true, &error), qPrintable(error));
    QVERIFY2(writer1.addAccount(first, &error), qPrintable(error));

    // A second instance must not be able to write while the first holds the lock.
    QVERIFY(!writer2.setWritable(true, &error));
    QVERIFY2(writer1.setWritable(false, &error), qPrintable(error));

    Account second;
    second.issuer = QStringLiteral("Second");
    second.name = QStringLiteral("second");
    second.secret = QByteArray("09876543210987654321");
    QVERIFY2(writer2.setWritable(true, &error), qPrintable(error));
    QVERIFY2(writer2.addAccount(second, &error), qPrintable(error));
    QVERIFY2(writer2.setWritable(false, &error), qPrintable(error));

    // Reload writer1 to see writer2's account (reconciliation by union of files).
    QVERIFY2(writer1.reload(&error), qPrintable(error));
    QCOMPARE(writer1.accounts().size(), 2);
}

void CoreTests::writableLockOwnership()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vault.sqlite"));

    QString error;
    QVERIFY2(VaultStore().create(path, QStringLiteral("password"), &error),
             qPrintable(error));

    VaultMeta meta;
    QVERIFY2(VaultStore::readMeta(path, &meta, &error), qPrintable(error));
    const QByteArray key = Kdf::derive(QStringLiteral("password"), meta.salt,
                                      meta.kdf, &error);

    VaultStore writer1;
    VaultStore writer2;
    QVERIFY2(writer1.unlockWithKey(path, meta, key, &error), qPrintable(error));
    QVERIFY2(writer2.unlockWithKey(path, meta, key, &error), qPrintable(error));

    QVERIFY2(writer1.setWritable(true, &error), qPrintable(error));
    QVERIFY2(writer2.takeOverWritable(&error), qPrintable(error));
    QVERIFY(!writer1.isWritable());

    Account first;
    first.issuer = QStringLiteral("First");
    first.name = QStringLiteral("first");
    first.secret = QByteArray("12345678901234567890");
    QVERIFY(!writer1.addAccount(first, &error));
    QVERIFY(!writer1.isWritable());
    QVERIFY(error.contains(QStringLiteral("lost")));

    Account second;
    second.issuer = QStringLiteral("Second");
    second.name = QStringLiteral("second");
    second.secret = QByteArray("09876543210987654321");
    QVERIFY2(writer2.addAccount(second, &error), qPrintable(error));
}

QTEST_GUILESS_MAIN(CoreTests)
#include "test_core.moc"

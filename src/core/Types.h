#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

enum class OtpAlgorithm {
    Sha1,
    Sha256,
    Sha512,
    Md5,
};

enum class OtpType {
    Totp,
    Hotp,
};

struct KdfParams {
    quint32 memoryKiB = 64 * 1024;
    quint32 iterations = 3;
    quint32 parallelism = 4;
};

struct Account {
    Account() = default;
    Account(const Account &) = default;
    Account(Account &&) noexcept = default;
    Account &operator=(const Account &) = default;
    Account &operator=(Account &&) noexcept = default;
    ~Account();

    QString id;
    QString issuer;
    QString name;
    QByteArray secret;
    OtpAlgorithm algorithm = OtpAlgorithm::Sha1;
    int digits = 6;
    int period = 30;
    OtpType type = OtpType::Totp;
    quint64 counter = 0;
    qint64 createdAt = 0;

    void clearSecret();
};

struct VaultMeta {
    quint32 formatVersion = 1;
    QByteArray vaultId;
    QByteArray salt;
    KdfParams kdf;
    quint64 revision = 0;
    QByteArray verifier;
};

QString otpAlgorithmName(OtpAlgorithm algorithm);
OtpAlgorithm otpAlgorithmFromName(const QString &name, bool *ok = nullptr);
QString otpTypeName(OtpType type);
OtpType otpTypeFromName(const QString &name, bool *ok = nullptr);

QByteArray serializeAccount(const Account &account);
bool deserializeAccount(const QByteArray &data, Account *account);

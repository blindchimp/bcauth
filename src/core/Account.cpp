#include "core/Types.h"

#include "core/Secure.h"

#include <QDataStream>
#include <QIODevice>

Account::~Account()
{
    clearSecret();
}

void Account::clearSecret()
{
    Secure::clear(secret);
}

QString otpAlgorithmName(OtpAlgorithm algorithm)
{
    switch (algorithm) {
    case OtpAlgorithm::Sha1:
        return QStringLiteral("SHA1");
    case OtpAlgorithm::Sha256:
        return QStringLiteral("SHA256");
    case OtpAlgorithm::Sha512:
        return QStringLiteral("SHA512");
    case OtpAlgorithm::Md5:
        return QStringLiteral("MD5");
    }
    return QStringLiteral("SHA1");
}

OtpAlgorithm otpAlgorithmFromName(const QString &name, bool *ok)
{
    const QString upper = name.trimmed().toUpper();
    if (ok)
        *ok = true;
    if (upper == QLatin1String("SHA1") || upper == QLatin1String("SHA-1"))
        return OtpAlgorithm::Sha1;
    if (upper == QLatin1String("SHA256") || upper == QLatin1String("SHA-256"))
        return OtpAlgorithm::Sha256;
    if (upper == QLatin1String("SHA512") || upper == QLatin1String("SHA-512"))
        return OtpAlgorithm::Sha512;
    if (upper == QLatin1String("MD5"))
        return OtpAlgorithm::Md5;
    if (ok)
        *ok = false;
    return OtpAlgorithm::Sha1;
}

QString otpTypeName(OtpType type)
{
    return type == OtpType::Hotp ? QStringLiteral("HOTP") : QStringLiteral("TOTP");
}

OtpType otpTypeFromName(const QString &name, bool *ok)
{
    const QString upper = name.trimmed().toUpper();
    if (upper == QLatin1String("HOTP")) {
        if (ok)
            *ok = true;
        return OtpType::Hotp;
    }
    if (upper == QLatin1String("TOTP")) {
        if (ok)
            *ok = true;
        return OtpType::Totp;
    }
    if (ok)
        *ok = false;
    return OtpType::Totp;
}

QByteArray serializeAccount(const Account &account)
{
    QByteArray out;
    QDataStream stream(&out, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << quint32(0x42434131) // "BCA1"
           << quint32(1)
           << account.id
           << account.issuer
           << account.name
           << account.secret
           << qint32(account.algorithm)
           << qint32(account.digits)
           << qint32(account.period)
           << qint32(account.type)
           << quint64(account.counter)
           << qint64(account.createdAt);
    return out;
}

bool deserializeAccount(const QByteArray &data, Account *account)
{
    if (!account)
        return false;

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);

    quint32 magic = 0;
    quint32 version = 0;
    stream >> magic >> version;
    if (stream.status() != QDataStream::Ok || magic != 0x42434131 || version != 1)
        return false;

    Account parsed;
    qint32 algorithm = 0;
    qint32 digits = 0;
    qint32 period = 0;
    qint32 type = 0;
    stream >> parsed.id
           >> parsed.issuer
           >> parsed.name
           >> parsed.secret
           >> algorithm
           >> digits
           >> period
           >> type
           >> parsed.counter
           >> parsed.createdAt;

    if (stream.status() != QDataStream::Ok)
        return false;

    parsed.algorithm = static_cast<OtpAlgorithm>(algorithm);
    parsed.digits = digits;
    parsed.period = period > 0 ? period : 30;
    parsed.type = static_cast<OtpType>(type);
    *account = parsed;
    return true;
}

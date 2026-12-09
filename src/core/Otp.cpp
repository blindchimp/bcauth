#include "core/Otp.h"

#include "core/Secure.h"

#include <QDateTime>

#include <hmac.h>
#define CRYPTOPP_ENABLE_NAMESPACE_WEAK 1
#include <md5.h>
#undef CRYPTOPP_ENABLE_NAMESPACE_WEAK
#include <sha.h>

namespace {

template <class Hash>
QByteArray computeHmac(const QByteArray &key, const QByteArray &message)
{
    CryptoPP::HMAC<Hash> hmac(
        reinterpret_cast<const CryptoPP::byte *>(key.constData()),
        static_cast<size_t>(key.size()));

    QByteArray digest(static_cast<int>(Hash::DIGESTSIZE), '\0');
    hmac.Update(reinterpret_cast<const CryptoPP::byte *>(message.constData()),
                static_cast<size_t>(message.size()));
    hmac.Final(reinterpret_cast<CryptoPP::byte *>(digest.data()));
    return digest;
}

QByteArray hmacFor(OtpAlgorithm algorithm, const QByteArray &key,
                   const QByteArray &message)
{
    switch (algorithm) {
    case OtpAlgorithm::Sha1:
        return computeHmac<CryptoPP::SHA1>(key, message);
    case OtpAlgorithm::Sha256:
        return computeHmac<CryptoPP::SHA256>(key, message);
    case OtpAlgorithm::Sha512:
        return computeHmac<CryptoPP::SHA512>(key, message);
    case OtpAlgorithm::Md5:
        return computeHmac<CryptoPP::Weak::MD5>(key, message);
    }
    return {};
}

} // namespace

QString Otp::hotp(const QByteArray &secret, quint64 counter,
                  OtpAlgorithm algorithm, int digits)
{
    if (secret.isEmpty() || digits <= 0)
        return {};

    QByteArray message(8, '\0');
    quint64 value = counter;
    for (int i = 7; i >= 0; --i) {
        message[i] = char(value & 0xFF);
        value >>= 8;
    }

    QByteArray digest = hmacFor(algorithm, secret, message);
    if (digest.isEmpty())
        return {};

    const int offset = digest.at(digest.size() - 1) & 0x0F;
    if (offset + 4 > digest.size()) {
        Secure::clear(digest);
        return {};
    }

    const quint32 binary =
        (quint32(quint8(digest.at(offset))) << 24)
        | (quint32(quint8(digest.at(offset + 1))) << 16)
        | (quint32(quint8(digest.at(offset + 2))) << 8)
        | quint32(quint8(digest.at(offset + 3)));

    Secure::clear(digest);

    quint32 modulus = 1;
    for (int i = 0; i < digits; ++i)
        modulus *= 10;

    const quint32 code = (binary & 0x7FFFFFFF) % modulus;
    return QStringLiteral("%1").arg(code, digits, 10, QLatin1Char('0'));
}

QString Otp::totp(const QByteArray &secret, OtpAlgorithm algorithm,
                  int digits, int period, qint64 nowSecs)
{
    if (period <= 0)
        period = 30;
    return hotp(secret, timeCounter(period, nowSecs), algorithm, digits);
}

int Otp::secondsRemaining(int period, qint64 nowSecs)
{
    if (period <= 0)
        period = 30;
    if (nowSecs < 0)
        nowSecs = QDateTime::currentSecsSinceEpoch();
    return period - int(nowSecs % period);
}

quint64 Otp::timeCounter(int period, qint64 nowSecs)
{
    if (period <= 0)
        period = 30;
    if (nowSecs < 0)
        nowSecs = QDateTime::currentSecsSinceEpoch();
    return quint64(nowSecs / period);
}

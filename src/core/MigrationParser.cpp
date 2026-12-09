#include "core/MigrationParser.h"

#include "core/Base32.h"
#include "core/Secure.h"

#include "migration.qpb.h"

#include <QProtobufSerializer>
#include <QUrl>
#include <QUrlQuery>

namespace {

void setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

OtpAlgorithm mapAlgorithm(googleauth::MigrationPayload::Algorithm algorithm)
{
    switch (algorithm) {
    case googleauth::MigrationPayload::Algorithm::SHA256:
        return OtpAlgorithm::Sha256;
    case googleauth::MigrationPayload::Algorithm::SHA512:
        return OtpAlgorithm::Sha512;
    case googleauth::MigrationPayload::Algorithm::MD5:
        return OtpAlgorithm::Md5;
    case googleauth::MigrationPayload::Algorithm::SHA1:
    case googleauth::MigrationPayload::Algorithm::ALGORITHM_UNSPECIFIED:
        return OtpAlgorithm::Sha1;
    }
    return OtpAlgorithm::Sha1;
}

int mapDigits(googleauth::MigrationPayload::DigitCount digits)
{
    switch (digits) {
    case googleauth::MigrationPayload::DigitCount::EIGHT:
        return 8;
    case googleauth::MigrationPayload::DigitCount::SIX:
    case googleauth::MigrationPayload::DigitCount::DIGIT_COUNT_UNSPECIFIED:
        return 6;
    }
    return 6;
}

OtpType mapType(googleauth::MigrationPayload::OtpType type)
{
    return type == googleauth::MigrationPayload::OtpType::HOTP
        ? OtpType::Hotp
        : OtpType::Totp;
}

} // namespace

MigrationResult MigrationParser::parseUri(const QString &uri, QString *error)
{
    const QUrl url(uri);
    if (!url.isValid()) {
        setError(error, QStringLiteral("Invalid URI"));
        return {};
    }

    if (url.scheme() == QLatin1String("otpauth-migration")) {
        const QUrlQuery query(url);
        QString encoded = query.queryItemValue(QStringLiteral("data"),
                                               QUrl::FullyDecoded);
        if (encoded.isEmpty()) {
            setError(error, QStringLiteral("Export URI does not contain data"));
            return {};
        }

        QByteArray base64 = encoded.toUtf8();
        Secure::clear(encoded);
        base64.replace('-', '+');
        base64.replace('_', '/');
        QByteArray data = QByteArray::fromBase64(base64);
        Secure::clear(base64);
        if (data.isEmpty()) {
            setError(error, QStringLiteral("Export data is not valid Base64"));
            return {};
        }
        MigrationResult result = parseMigrationData(data, error);
        Secure::clear(data);
        return result;
    }

    if (url.scheme() == QLatin1String("otpauth")) {
        bool ok = false;
        const Account account = parseOtpAuthUri(uri, &ok, error);
        if (!ok)
            return {};
        MigrationResult result;
        result.accounts.append(account);
        return result;
    }

    setError(error, QStringLiteral("Unsupported import URI"));
    return {};
}

MigrationResult MigrationParser::parseMigrationData(const QByteArray &data,
                                                    QString *error)
{
    googleauth::MigrationPayload payload;
    QProtobufSerializer serializer;
    if (!payload.deserialize(&serializer, data)) {
        setError(error, serializer.lastErrorString());
        return {};
    }

    MigrationResult result;
    result.version = payload.version();
    result.batchSize = qMax(1, int(payload.batchSize()));
    result.batchIndex = payload.batchIndex();
    result.batchId = payload.batchId();

    const auto parameters = payload.otpParameters();
    for (const auto &parameter : parameters) {
        Account account;
        account.issuer = parameter.issuer();
        account.name = parameter.name();
        account.secret = parameter.secret();
        account.algorithm = mapAlgorithm(parameter.algorithm());
        account.digits = mapDigits(parameter.digits());
        account.type = mapType(parameter.type());
        account.counter = quint64(parameter.counter());
        account.period = 30;

        if (account.secret.isEmpty())
            continue;
        if (account.name.isEmpty() && account.issuer.isEmpty())
            continue;
        if (account.name.isEmpty())
            account.name = account.issuer;
        result.accounts.append(account);
    }

    if (result.accounts.isEmpty()) {
        setError(error, QStringLiteral("No usable accounts found in export"));
        return {};
    }
    return result;
}

Account MigrationParser::parseOtpAuthUri(const QString &uri, bool *ok,
                                         QString *error)
{
    if (ok)
        *ok = false;

    const QUrl url(uri);
    if (!url.isValid() || url.scheme() != QLatin1String("otpauth")) {
        setError(error, QStringLiteral("Invalid otpauth URI"));
        return {};
    }

    bool typeOk = false;
    const OtpType type = otpTypeFromName(url.host(), &typeOk);
    if (!typeOk) {
        setError(error, QStringLiteral("Unsupported OTP type"));
        return {};
    }

    QString label = QUrl::fromPercentEncoding(url.path().mid(1).toUtf8());
    QString issuerFromLabel;
    QString name = label;
    const int separator = label.indexOf(QLatin1Char(':'));
    if (separator >= 0) {
        issuerFromLabel = label.left(separator).trimmed();
        name = label.mid(separator + 1).trimmed();
    }

    const QUrlQuery query(url);
    QString secretText = query.queryItemValue(QStringLiteral("secret"),
                                              QUrl::FullyDecoded);
    QByteArray secret = Base32::decode(secretText);
    Secure::clear(secretText);
    if (secret.isEmpty()) {
        setError(error, QStringLiteral("Missing or invalid Base32 secret"));
        return {};
    }

    Account account;
    account.secret = secret;
    Secure::clear(secret);
    account.type = type;
    account.name = name;
    account.issuer = query.queryItemValue(QStringLiteral("issuer"),
                                          QUrl::FullyDecoded);
    if (account.issuer.isEmpty())
        account.issuer = issuerFromLabel;

    const QString algorithm = query.queryItemValue(QStringLiteral("algorithm"),
                                                   QUrl::FullyDecoded);
    bool algorithmOk = false;
    account.algorithm = otpAlgorithmFromName(algorithm, &algorithmOk);
    if (!algorithmOk)
        account.algorithm = OtpAlgorithm::Sha1;

    bool numberOk = false;
    const int digits = query.queryItemValue(QStringLiteral("digits"),
                                            QUrl::FullyDecoded).toInt(&numberOk);
    account.digits = (numberOk && (digits == 6 || digits == 8)) ? digits : 6;

    const int period = query.queryItemValue(QStringLiteral("period"),
                                            QUrl::FullyDecoded).toInt(&numberOk);
    account.period = (numberOk && period > 0) ? period : 30;

    const quint64 counter = query.queryItemValue(QStringLiteral("counter"),
                                                 QUrl::FullyDecoded).toULongLong(&numberOk);
    account.counter = numberOk ? counter : 0;

    if (ok)
        *ok = true;
    return account;
}

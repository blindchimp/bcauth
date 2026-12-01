#include "core/Kdf.h"

#include "core/Aead.h"

#include <argon2.h>

KdfParams Kdf::defaults()
{
    return KdfParams{};
}

QByteArray Kdf::randomBytes(int count)
{
    return Aead::randomBytes(count);
}

QByteArray Kdf::derive(const QString &password, const QByteArray &salt,
                       const KdfParams &params, QString *error)
{
    if (salt.size() < 8) {
        if (error)
            *error = QStringLiteral("Invalid KDF salt");
        return {};
    }

    QByteArray passwordBytes = password.toUtf8();
    QByteArray key(KeySize, '\0');

    const int result = argon2id_hash_raw(
        params.iterations,
        params.memoryKiB,
        params.parallelism,
        passwordBytes.constData(),
        static_cast<size_t>(passwordBytes.size()),
        salt.constData(),
        static_cast<size_t>(salt.size()),
        key.data(),
        static_cast<size_t>(key.size()));

    passwordBytes.fill(0);

    if (result != ARGON2_OK) {
        key.fill(0);
        if (error)
            *error = QString::fromLatin1(argon2_error_message(result));
        return {};
    }

    return key;
}

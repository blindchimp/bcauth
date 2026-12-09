#pragma once

#include "core/Types.h"

#include <QByteArray>
#include <QString>

class Kdf {
public:
    static constexpr int KeySize = 32;
    static constexpr int SaltSize = 16;

    static KdfParams defaults();
    static QByteArray randomBytes(int count);
    static QByteArray derive(const QString &password, const QByteArray &salt,
                             const KdfParams &params, QString *error = nullptr);
    static QByteArray derive(const QByteArray &password, const QByteArray &salt,
                             const KdfParams &params, QString *error = nullptr);
};

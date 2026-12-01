#pragma once

#include <QByteArray>
#include <QString>

class Aead {
public:
    static constexpr int KeySize = 32;
    static constexpr int NonceSize = 12;
    static constexpr int TagSize = 16;

    static QByteArray randomBytes(int count);
    static QByteArray encrypt(const QByteArray &key, const QByteArray &plaintext,
                              const QByteArray &aad, QString *error = nullptr);
    static QByteArray decrypt(const QByteArray &key, const QByteArray &blob,
                              const QByteArray &aad, QString *error = nullptr);
};

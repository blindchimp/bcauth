#include "core/Aead.h"

#include "core/Secure.h"

#include <aes.h>
#include <cryptlib.h>
#include <gcm.h>
#include <osrng.h>

namespace {

void setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

} // namespace

QByteArray Aead::randomBytes(int count)
{
    if (count <= 0)
        return {};
    CryptoPP::AutoSeededRandomPool rng;
    QByteArray out(count, '\0');
    rng.GenerateBlock(reinterpret_cast<CryptoPP::byte *>(out.data()),
                      static_cast<size_t>(out.size()));
    return out;
}

QByteArray Aead::encrypt(const QByteArray &key, const QByteArray &plaintext,
                         const QByteArray &aad, QString *error)
{
    if (key.size() != KeySize) {
        setError(error, QStringLiteral("Invalid encryption key size"));
        return {};
    }

    const QByteArray nonce = randomBytes(NonceSize);
    if (nonce.size() != NonceSize) {
        setError(error, QStringLiteral("Unable to generate nonce"));
        return {};
    }

    QByteArray ciphertext(plaintext.size(), '\0');
    QByteArray tag(TagSize, '\0');

    try {
        CryptoPP::GCM<CryptoPP::AES>::Encryption enc;
        enc.SetKeyWithIV(reinterpret_cast<const CryptoPP::byte *>(key.constData()),
                         static_cast<size_t>(key.size()),
                         reinterpret_cast<const CryptoPP::byte *>(nonce.constData()),
                         static_cast<size_t>(nonce.size()));
        enc.EncryptAndAuthenticate(
            reinterpret_cast<CryptoPP::byte *>(ciphertext.data()),
            reinterpret_cast<CryptoPP::byte *>(tag.data()),
            static_cast<size_t>(tag.size()),
            reinterpret_cast<const CryptoPP::byte *>(nonce.constData()),
            nonce.size(),
            reinterpret_cast<const CryptoPP::byte *>(aad.constData()),
            static_cast<size_t>(aad.size()),
            reinterpret_cast<const CryptoPP::byte *>(plaintext.constData()),
            static_cast<size_t>(plaintext.size()));
    } catch (const std::exception &e) {
        setError(error, QString::fromLatin1(e.what()));
        return {};
    }

    QByteArray blob;
    blob.reserve(nonce.size() + ciphertext.size() + tag.size());
    blob.append(nonce);
    blob.append(ciphertext);
    blob.append(tag);
    return blob;
}

QByteArray Aead::decrypt(const QByteArray &key, const QByteArray &blob,
                         const QByteArray &aad, QString *error)
{
    if (key.size() != KeySize) {
        setError(error, QStringLiteral("Invalid encryption key size"));
        return {};
    }
    if (blob.size() < NonceSize + TagSize) {
        setError(error, QStringLiteral("Encrypted value is too short"));
        return {};
    }

    const QByteArray nonce = blob.left(NonceSize);
    const QByteArray tag = blob.right(TagSize);
    const QByteArray ciphertext = blob.mid(NonceSize, blob.size() - NonceSize - TagSize);

    QByteArray plaintext(ciphertext.size(), '\0');

    try {
        CryptoPP::GCM<CryptoPP::AES>::Decryption dec;
        dec.SetKeyWithIV(reinterpret_cast<const CryptoPP::byte *>(key.constData()),
                         static_cast<size_t>(key.size()),
                         reinterpret_cast<const CryptoPP::byte *>(nonce.constData()),
                         static_cast<size_t>(nonce.size()));
        const bool ok = dec.DecryptAndVerify(
            reinterpret_cast<CryptoPP::byte *>(plaintext.data()),
            reinterpret_cast<const CryptoPP::byte *>(tag.constData()),
            static_cast<size_t>(tag.size()),
            reinterpret_cast<const CryptoPP::byte *>(nonce.constData()),
            nonce.size(),
            reinterpret_cast<const CryptoPP::byte *>(aad.constData()),
            static_cast<size_t>(aad.size()),
            reinterpret_cast<const CryptoPP::byte *>(ciphertext.constData()),
            static_cast<size_t>(ciphertext.size()));

        if (!ok) {
            Secure::clear(plaintext);
            setError(error, QStringLiteral("Authentication failed"));
            return {};
        }
    } catch (const std::exception &e) {
        Secure::clear(plaintext);
        setError(error, QString::fromLatin1(e.what()));
        return {};
    }

    return plaintext;
}

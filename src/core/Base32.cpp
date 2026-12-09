#include "core/Base32.h"

#include "core/Secure.h"

namespace {

int decodeSymbol(QChar c)
{
    const char ch = c.toUpper().toLatin1();
    if (ch >= 'A' && ch <= 'Z')
        return ch - 'A';
    if (ch >= '2' && ch <= '7')
        return ch - '2' + 26;
    return -1;
}

} // namespace

QByteArray Base32::decode(const QString &text)
{
    QByteArray out;
    quint64 buffer = 0;
    int bits = 0;

    for (QChar c : text) {
        if (c.isSpace() || c == QLatin1Char('-'))
            continue;
        if (c == QLatin1Char('='))
            break;

        const int value = decodeSymbol(c);
        if (value < 0) {
            Secure::zero(&buffer, sizeof(buffer));
            return {};
        }

        buffer = (buffer << 5) | quint64(value);
        bits += 5;
        while (bits >= 8) {
            bits -= 8;
            out.append(char((buffer >> bits) & 0xFF));
        }
    }

    Secure::zero(&buffer, sizeof(buffer));
    if (out.isEmpty())
        return {};
    return out;
}

QString Base32::encode(const QByteArray &data)
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

    QString out;
    quint64 buffer = 0;
    int bits = 0;

    for (unsigned char byte : data) {
        buffer = (buffer << 8) | byte;
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            out.append(QLatin1Char(alphabet[(buffer >> bits) & 0x1F]));
        }
    }

    if (bits > 0) {
        buffer <<= (5 - bits);
        out.append(QLatin1Char(alphabet[buffer & 0x1F]));
    }

    while (out.size() % 8 != 0)
        out.append(QLatin1Char('='));

    return out;
}

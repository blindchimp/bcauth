#pragma once

#include <QByteArray>
#include <QString>

class Base32 {
public:
    static QByteArray decode(const QString &text);
    static QString encode(const QByteArray &data);
};

#pragma once

#include <QString>

class QImage;

class QrDecoder {
public:
    static QString decode(const QImage &image);
};

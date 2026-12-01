#pragma once

#include "core/Types.h"

#include <QByteArray>
#include <QString>

class Otp {
public:
    static QString hotp(const QByteArray &secret, quint64 counter,
                        OtpAlgorithm algorithm, int digits);
    static QString totp(const QByteArray &secret, OtpAlgorithm algorithm,
                        int digits, int period, qint64 nowSecs = -1);
    static int secondsRemaining(int period, qint64 nowSecs = -1);
    static quint64 timeCounter(int period, qint64 nowSecs = -1);
};

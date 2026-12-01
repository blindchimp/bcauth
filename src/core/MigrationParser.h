#pragma once

#include "core/Types.h"

#include <QByteArray>
#include <QList>
#include <QString>

struct MigrationResult {
    QList<Account> accounts;
    int version = 0;
    int batchSize = 1;
    int batchIndex = 0;
    int batchId = 0;
};

class MigrationParser {
public:
    static MigrationResult parseUri(const QString &uri, QString *error = nullptr);
    static MigrationResult parseMigrationData(const QByteArray &data,
                                              QString *error = nullptr);
    static Account parseOtpAuthUri(const QString &uri, bool *ok = nullptr,
                                   QString *error = nullptr);
};

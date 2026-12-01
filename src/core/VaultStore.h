#pragma once

#include "core/Types.h"

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>

class VaultStore {
public:
    VaultStore();
    ~VaultStore();

    VaultStore(const VaultStore &) = delete;
    VaultStore &operator=(const VaultStore &) = delete;

    static QString defaultPath();
    static bool vaultExists(const QString &path);
    static bool readMeta(const QString &path, VaultMeta *meta, QString *error = nullptr);

    bool create(const QString &path, const QString &password, QString *error = nullptr);
    bool createWithKey(const QString &path, const VaultMeta &meta,
                       const QByteArray &key, QString *error = nullptr);

    bool unlock(const QString &path, const QString &password, QString *error = nullptr);
    bool unlockWithKey(const QString &path, const VaultMeta &meta,
                       const QByteArray &key, QString *error = nullptr);

    bool changePassword(const QString &newPassword, QString *error = nullptr);
    bool changePasswordWithKey(const VaultMeta &meta, const QByteArray &key,
                               QString *error = nullptr);

    void lock();

    bool isUnlocked() const { return m_unlocked; }
    QString path() const { return m_path; }
    const VaultMeta &meta() const { return m_meta; }
    QList<Account> accounts() const { return m_accounts; }
    const Account *findAccount(const QString &id) const;
    bool hasAccount(const QString &issuer, const QString &name,
                    const QByteArray &secret) const;

    bool addAccount(Account account, QString *error = nullptr);
    bool deleteAccount(const QString &id, QString *error = nullptr);
    bool updateAccount(const Account &account, QString *error = nullptr);
    bool incrementCounter(const QString &id, QString *error = nullptr);

private:
    bool save(QString *error);
    bool buildDatabase(const QString &dbPath, const VaultMeta &meta,
                       const QByteArray &key, const QList<Account> &accounts,
                       QString *error);
    void updateLoadedFileState();

    QString m_path;
    VaultMeta m_meta;
    QByteArray m_key;
    QList<Account> m_accounts;
    bool m_unlocked = false;
    QDateTime m_loadedMtime;
    qint64 m_loadedSize = -1;
};

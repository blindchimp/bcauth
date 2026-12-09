#pragma once

#include "core/Types.h"

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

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
    const QList<Account> &accounts() const { return m_accounts; }
    const Account *findAccount(const QString &id) const;
    bool hasAccount(const QString &issuer, const QString &name,
                    const QByteArray &secret) const;

    bool addAccount(Account account, QString *error = nullptr);
    bool deleteAccount(const QString &id, QString *error = nullptr);
    bool updateAccount(const Account &account, QString *error = nullptr);
    bool incrementCounter(const QString &id, QString *error = nullptr);

    bool reload(QString *error = nullptr);

    bool isWritable() const;
    bool setWritable(bool writable, QString *error = nullptr);
    bool setWritable(bool writable, bool force, QString *error = nullptr);
    bool takeOverWritable(QString *error = nullptr);
    void releaseWritable();

    bool writableLockExists() const;
    QString writableLockInfo() const;
    bool isWritableLockStale() const;
    bool verifyWritable(QString *error = nullptr);
    void refreshWritableLock();

    QStringList reconciliationFiles() const;
    QStringList reconciliationItems() const { return reconciliationFiles(); }
    QStringList conflictFiles() const { return reconciliationFiles(); }
    QString writableLockHolder() const { return writableLockInfo(); }
    bool reloadAccounts(QString *error = nullptr) { return reload(error); }

private:
    struct ResolvedPaths {
        QString metaPath;
        QString accountsDir;
        QString deletedDir;
        QString lockPath;
    };

    static ResolvedPaths resolve(const QString &path);
    static QString accountFileName(const QString &id);

    bool readWritableLock(QString *error = nullptr) const;
    bool writeWritableLock(QString *error = nullptr);
    bool removeWritableLock();
    bool lockFileOwnedByMe() const;
    bool ensureWritable(QString *error);

    bool writeAccountFile(const Account &account, QString *error = nullptr);
    bool removeAccountFile(const QString &id, QString *error = nullptr);
    bool writeTombstone(const QString &id, QString *error = nullptr);
    bool hasTombstone(const QString &id) const;
    void scanAccounts();
    void clearAccounts();

    bool saveMeta(const QByteArray &passwordKey, QString *error);
    bool buildMetaDatabase(const QString &dbPath, const VaultMeta &meta,
                           const QByteArray &key, const QByteArray &dataKey,
                           QString *error);

    QString m_path;
    ResolvedPaths m_paths;
    VaultMeta m_meta;
    QByteArray m_dataKey;
    QList<Account> m_accounts;
    bool m_unlocked = false;
    bool m_writable = false;
    bool m_ownsWritableLock = false;
    QString m_writableToken;
    QDateTime m_loadedMtime;
    qint64 m_loadedSize = -1;
};

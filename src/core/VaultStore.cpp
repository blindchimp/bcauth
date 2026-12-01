#include "core/VaultStore.h"

#include "core/Aead.h"
#include "core/Kdf.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

#include <cstdio>
#include <cstring>
#include <cerrno>

#ifdef Q_OS_WIN
#  include <windows.h>
#  include <io.h>
#else
#  include <fcntl.h>
#  include <unistd.h>
#endif

namespace {

constexpr quint32 kMetaMagic = 0x4243414D;   // BCAM
constexpr quint32 kAccountMagic = 0x42434141; // BCAA
constexpr quint32 kAccountRecordMagic = 0x42434131; // BCA1
constexpr char kVerifierPlaintext[] = "bcauth-vault-v1";

QString uniqueConnectionName(const QString &prefix)
{
    return prefix + QLatin1Char('_')
           + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

void setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

QByteArray metaAad(const VaultMeta &meta)
{
    QByteArray aad;
    QDataStream stream(&aad, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << kMetaMagic
           << meta.formatVersion
           << meta.vaultId
           << meta.salt
           << meta.kdf.memoryKiB
           << meta.kdf.iterations
           << meta.kdf.parallelism
           << meta.revision;
    return aad;
}

QByteArray accountAad(const VaultMeta &meta, const QString &id)
{
    QByteArray aad;
    QDataStream stream(&aad, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << kAccountMagic
           << meta.formatVersion
           << meta.vaultId
           << id.toUtf8();
    return aad;
}

QByteArray metaValue(quint32 value)
{
    return QByteArray::number(value);
}

QByteArray metaValue(quint64 value)
{
    return QByteArray::number(value);
}

quint32 toUInt(const QByteArray &value, quint32 fallback = 0)
{
    bool ok = false;
    const quint32 parsed = value.toUInt(&ok);
    return ok ? parsed : fallback;
}

quint64 toULongLong(const QByteArray &value, quint64 fallback = 0)
{
    bool ok = false;
    const quint64 parsed = value.toULongLong(&ok);
    return ok ? parsed : fallback;
}

bool execSql(QSqlQuery &query, const QString &sql, QString *error)
{
    if (!query.exec(sql)) {
        setError(error, query.lastError().text());
        return false;
    }
    return true;
}

void fsyncPath(const QString &path, bool directory)
{
#ifdef Q_OS_WIN
    Q_UNUSED(directory);
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        _commit(file.handle());
        file.close();
    }
#else
    const QByteArray encoded = QFile::encodeName(path);
    const int flags = directory ? (O_RDONLY | O_DIRECTORY) : O_RDONLY;
    const int fd = ::open(encoded.constData(), flags);
    if (fd >= 0) {
        ::fsync(fd);
        ::close(fd);
    }
#endif
}

bool atomicReplace(const QString &tempPath, const QString &targetPath,
                   QString *error)
{
#ifdef Q_OS_WIN
    const QString nativeTemp = QDir::toNativeSeparators(tempPath);
    const QString nativeTarget = QDir::toNativeSeparators(targetPath);
    if (!MoveFileExW(reinterpret_cast<LPCWSTR>(nativeTemp.utf16()),
                     reinterpret_cast<LPCWSTR>(nativeTarget.utf16()),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        setError(error, QStringLiteral("Unable to replace vault file"));
        return false;
    }
    return true;
#else
    const QByteArray temp = QFile::encodeName(tempPath);
    const QByteArray target = QFile::encodeName(targetPath);
    if (::rename(temp.constData(), target.constData()) != 0) {
        setError(error, QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    return true;
#endif
}

bool writeMetaRow(QSqlQuery &query, const QString &key, const QByteArray &value,
                  QString *error)
{
    query.prepare(QStringLiteral("INSERT INTO meta(key, value) VALUES(?, ?)"));
    query.addBindValue(key);
    query.addBindValue(value);
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    return true;
}

bool writeAllMeta(QSqlQuery &query, const VaultMeta &meta, QString *error)
{
    return writeMetaRow(query, QStringLiteral("format_version"),
                        metaValue(meta.formatVersion), error)
        && writeMetaRow(query, QStringLiteral("vault_id"), meta.vaultId, error)
        && writeMetaRow(query, QStringLiteral("kdf"), QByteArrayLiteral("argon2id"), error)
        && writeMetaRow(query, QStringLiteral("kdf_salt"), meta.salt, error)
        && writeMetaRow(query, QStringLiteral("kdf_memory_kib"),
                        metaValue(meta.kdf.memoryKiB), error)
        && writeMetaRow(query, QStringLiteral("kdf_iterations"),
                        metaValue(meta.kdf.iterations), error)
        && writeMetaRow(query, QStringLiteral("kdf_parallelism"),
                        metaValue(meta.kdf.parallelism), error)
        && writeMetaRow(query, QStringLiteral("cipher"),
                        QByteArrayLiteral("AES-256-GCM"), error)
        && writeMetaRow(query, QStringLiteral("revision"),
                        metaValue(meta.revision), error)
        && writeMetaRow(query, QStringLiteral("verifier"), meta.verifier, error);
}

bool readMetaMap(QSqlDatabase &db, QHash<QString, QByteArray> *values,
                 QString *error)
{
    QSqlQuery query(db);
    if (!execSql(query, QStringLiteral("SELECT key, value FROM meta"), error))
        return false;

    while (query.next()) {
        values->insert(query.value(0).toString(), query.value(1).toByteArray());
    }

    const QStringList required = {
        QStringLiteral("format_version"),
        QStringLiteral("vault_id"),
        QStringLiteral("kdf_salt"),
        QStringLiteral("kdf_memory_kib"),
        QStringLiteral("kdf_iterations"),
        QStringLiteral("kdf_parallelism"),
        QStringLiteral("revision"),
        QStringLiteral("verifier"),
    };
    for (const QString &key : required) {
        if (!values->contains(key)) {
            setError(error, QStringLiteral("Vault metadata is missing '%1'").arg(key));
            return false;
        }
    }
    return true;
}

} // namespace

VaultStore::VaultStore() = default;

VaultStore::~VaultStore()
{
    lock();
}

QString VaultStore::defaultPath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("bcauth.sqlite"));
}

bool VaultStore::vaultExists(const QString &path)
{
    return !path.isEmpty() && QFileInfo::exists(path) && QFileInfo(path).isFile();
}

bool VaultStore::readMeta(const QString &path, VaultMeta *meta, QString *error)
{
    if (!meta) {
        setError(error, QStringLiteral("Invalid metadata destination"));
        return false;
    }
    if (!vaultExists(path)) {
        setError(error, QStringLiteral("Vault does not exist"));
        return false;
    }

    const QString connection = uniqueConnectionName(QStringLiteral("bcauth_read"));
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!db.open()) {
            setError(error, db.lastError().text());
        } else {
            QHash<QString, QByteArray> values;
            ok = readMetaMap(db, &values, error);
            if (ok) {
                VaultMeta parsed;
                parsed.formatVersion = toUInt(values.value(QStringLiteral("format_version")), 1);
                parsed.vaultId = values.value(QStringLiteral("vault_id"));
                parsed.salt = values.value(QStringLiteral("kdf_salt"));
                parsed.kdf.memoryKiB = toUInt(values.value(QStringLiteral("kdf_memory_kib")), 64 * 1024);
                parsed.kdf.iterations = toUInt(values.value(QStringLiteral("kdf_iterations")), 3);
                parsed.kdf.parallelism = toUInt(values.value(QStringLiteral("kdf_parallelism")), 4);
                parsed.revision = toULongLong(values.value(QStringLiteral("revision")), 0);
                parsed.verifier = values.value(QStringLiteral("verifier"));

                if (parsed.formatVersion != 1) {
                    setError(error, QStringLiteral("Unsupported vault format"));
                    ok = false;
                } else if (parsed.vaultId.isEmpty() || parsed.salt.isEmpty()
                           || parsed.verifier.isEmpty()) {
                    setError(error, QStringLiteral("Vault metadata is invalid"));
                    ok = false;
                } else {
                    *meta = parsed;
                }
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return ok;
}

bool VaultStore::create(const QString &path, const QString &password, QString *error)
{
    if (vaultExists(path)) {
        setError(error, QStringLiteral("A vault already exists at that location"));
        return false;
    }
    if (password.isEmpty()) {
        setError(error, QStringLiteral("Password cannot be empty"));
        return false;
    }

    VaultMeta meta;
    meta.formatVersion = 1;
    meta.vaultId = Kdf::randomBytes(16);
    meta.salt = Kdf::randomBytes(Kdf::SaltSize);
    meta.kdf = Kdf::defaults();
    meta.revision = 0;

    const QByteArray key = Kdf::derive(password, meta.salt, meta.kdf, error);
    if (key.isEmpty())
        return false;

    return createWithKey(path, meta, key, error);
}

bool VaultStore::createWithKey(const QString &path, const VaultMeta &meta,
                               const QByteArray &key, QString *error)
{
    if (vaultExists(path)) {
        setError(error, QStringLiteral("A vault already exists at that location"));
        return false;
    }
    if (key.size() != Aead::KeySize) {
        setError(error, QStringLiteral("Invalid vault key"));
        return false;
    }

    lock();
    m_path = path;
    m_meta = meta;
    m_key = key;
    m_accounts.clear();
    m_unlocked = true;

    if (!save(error)) {
        lock();
        return false;
    }
    return true;
}

bool VaultStore::unlock(const QString &path, const QString &password, QString *error)
{
    VaultMeta meta;
    if (!readMeta(path, &meta, error))
        return false;

    const QByteArray key = Kdf::derive(password, meta.salt, meta.kdf, error);
    if (key.isEmpty())
        return false;

    return unlockWithKey(path, meta, key, error);
}

bool VaultStore::unlockWithKey(const QString &path, const VaultMeta &meta,
                               const QByteArray &key, QString *error)
{
    if (key.size() != Aead::KeySize) {
        setError(error, QStringLiteral("Invalid vault key"));
        return false;
    }

    QString verifierError;
    const QByteArray verifier = Aead::decrypt(key, meta.verifier, metaAad(meta), &verifierError);
    if (verifier != QByteArray(kVerifierPlaintext)) {
        setError(error, QStringLiteral("Wrong password"));
        return false;
    }

    const QString connection = uniqueConnectionName(QStringLiteral("bcauth_unlock"));
    QList<Account> accounts;
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!db.open()) {
            setError(error, db.lastError().text());
        } else {
            QSqlQuery query(db);
            if (execSql(query, QStringLiteral("SELECT id, blob FROM accounts ORDER BY id"), error)) {
                ok = true;
                while (query.next()) {
                    const QString id = query.value(0).toString();
                    const QByteArray blob = query.value(1).toByteArray();
                    const QByteArray plaintext =
                        Aead::decrypt(key, blob, accountAad(meta, id), error);
                    if (plaintext.isEmpty()) {
                        ok = false;
                        break;
                    }
                    Account account;
                    if (!deserializeAccount(plaintext, &account)) {
                        setError(error, QStringLiteral("Unable to read an account record"));
                        ok = false;
                        break;
                    }
                    accounts.append(account);
                }
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);

    if (!ok)
        return false;

    lock();
    m_path = path;
    m_meta = meta;
    m_key = key;
    m_accounts = accounts;
    m_unlocked = true;
    updateLoadedFileState();
    return true;
}

bool VaultStore::changePassword(const QString &newPassword, QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }

    VaultMeta newMeta = m_meta;
    newMeta.salt = Kdf::randomBytes(Kdf::SaltSize);
    const QByteArray newKey = Kdf::derive(newPassword, newMeta.salt, newMeta.kdf, error);
    if (newKey.isEmpty())
        return false;

    return changePasswordWithKey(newMeta, newKey, error);
}

bool VaultStore::changePasswordWithKey(const VaultMeta &meta, const QByteArray &key,
                                       QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }
    if (key.size() != Aead::KeySize) {
        setError(error, QStringLiteral("Invalid vault key"));
        return false;
    }

    const VaultMeta oldMeta = m_meta;
    const QByteArray oldKey = m_key;

    m_meta = meta;
    m_meta.vaultId = oldMeta.vaultId;
    m_meta.formatVersion = oldMeta.formatVersion;
    m_meta.revision = oldMeta.revision;
    m_key = key;

    if (!save(error)) {
        m_meta = oldMeta;
        m_key = oldKey;
        return false;
    }
    return true;
}

void VaultStore::lock()
{
    if (!m_key.isEmpty()) {
        m_key.fill(0);
        m_key.clear();
    }
    for (Account &account : m_accounts)
        account.clearSecret();
    m_accounts.clear();
    m_meta = VaultMeta{};
    m_path.clear();
    m_unlocked = false;
    m_loadedMtime = QDateTime();
    m_loadedSize = -1;
}

const Account *VaultStore::findAccount(const QString &id) const
{
    for (const Account &account : m_accounts) {
        if (account.id == id)
            return &account;
    }
    return nullptr;
}

bool VaultStore::hasAccount(const QString &issuer, const QString &name,
                            const QByteArray &secret) const
{
    for (const Account &account : m_accounts) {
        if (account.issuer == issuer && account.name == name && account.secret == secret)
            return true;
    }
    return false;
}

bool VaultStore::addAccount(Account account, QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }
    if (account.id.isEmpty())
        account.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (account.createdAt <= 0)
        account.createdAt = QDateTime::currentSecsSinceEpoch();

    const QList<Account> oldAccounts = m_accounts;
    m_accounts.append(account);
    if (!save(error)) {
        m_accounts = oldAccounts;
        return false;
    }
    return true;
}

bool VaultStore::deleteAccount(const QString &id, QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }

    const QList<Account> oldAccounts = m_accounts;
    for (int i = 0; i < m_accounts.size(); ++i) {
        if (m_accounts.at(i).id == id) {
            m_accounts[i].clearSecret();
            m_accounts.removeAt(i);
            if (!save(error)) {
                m_accounts = oldAccounts;
                return false;
            }
            return true;
        }
    }

    setError(error, QStringLiteral("Account not found"));
    return false;
}

bool VaultStore::updateAccount(const Account &account, QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }

    const QList<Account> oldAccounts = m_accounts;
    for (int i = 0; i < m_accounts.size(); ++i) {
        if (m_accounts.at(i).id == account.id) {
            m_accounts[i] = account;
            if (!save(error)) {
                m_accounts = oldAccounts;
                return false;
            }
            return true;
        }
    }

    setError(error, QStringLiteral("Account not found"));
    return false;
}

bool VaultStore::incrementCounter(const QString &id, QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }

    const QList<Account> oldAccounts = m_accounts;
    for (Account &account : m_accounts) {
        if (account.id == id) {
            if (account.type != OtpType::Hotp) {
                setError(error, QStringLiteral("Account is not HOTP"));
                return false;
            }
            ++account.counter;
            if (!save(error)) {
                m_accounts = oldAccounts;
                return false;
            }
            return true;
        }
    }

    setError(error, QStringLiteral("Account not found"));
    return false;
}

bool VaultStore::save(QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }
    if (m_path.isEmpty()) {
        setError(error, QStringLiteral("Vault path is empty"));
        return false;
    }
    if (m_key.size() != Aead::KeySize) {
        setError(error, QStringLiteral("Invalid vault key"));
        return false;
    }

    if (vaultExists(m_path)) {
        VaultMeta diskMeta;
        QString readError;
        if (!readMeta(m_path, &diskMeta, &readError)) {
            setError(error, QStringLiteral("Vault changed on disk: %1").arg(readError));
            return false;
        }
        if (diskMeta.revision != m_meta.revision) {
            setError(error, QStringLiteral("Vault changed on disk; reload before saving"));
            return false;
        }

        const QFileInfo info(m_path);
        if (m_loadedSize >= 0 && info.size() != m_loadedSize) {
            setError(error, QStringLiteral("Vault changed on disk; reload before saving"));
            return false;
        }
        if (m_loadedMtime.isValid() && info.lastModified() != m_loadedMtime) {
            setError(error, QStringLiteral("Vault changed on disk; reload before saving"));
            return false;
        }
    }

    VaultMeta diskMeta = m_meta;
    diskMeta.revision = m_meta.revision + 1;
    diskMeta.verifier = Aead::encrypt(
        m_key, QByteArray(kVerifierPlaintext), metaAad(diskMeta), error);
    if (diskMeta.verifier.isEmpty())
        return false;

    const QFileInfo targetInfo(m_path);
    QDir dir = targetInfo.absoluteDir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        setError(error, QStringLiteral("Unable to create vault directory"));
        return false;
    }

    const QString tempPath = dir.filePath(
        QStringLiteral(".bcauth-%1.sqlite")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));

    if (!buildDatabase(tempPath, diskMeta, m_key, m_accounts, error)) {
        QFile::remove(tempPath);
        return false;
    }

#ifdef Q_OS_UNIX
    QFile::setPermissions(tempPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
    fsyncPath(tempPath, false);
    if (!atomicReplace(tempPath, m_path, error)) {
        QFile::remove(tempPath);
        return false;
    }
    fsyncPath(dir.absolutePath(), true);

    m_meta = diskMeta;
    updateLoadedFileState();
    return true;
}

bool VaultStore::buildDatabase(const QString &dbPath, const VaultMeta &meta,
                               const QByteArray &key, const QList<Account> &accounts,
                               QString *error)
{
    const QString connection = uniqueConnectionName(QStringLiteral("bcauth_write"));
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(dbPath);
        if (!db.open()) {
            setError(error, db.lastError().text());
        } else {
            QSqlQuery query(db);
            ok = execSql(query, QStringLiteral("PRAGMA journal_mode=DELETE"), error)
                 && execSql(query, QStringLiteral("PRAGMA synchronous=FULL"), error)
                 && execSql(query, QStringLiteral("PRAGMA foreign_keys=ON"), error)
                 && execSql(query,
                            QStringLiteral("CREATE TABLE meta("
                                           "key TEXT PRIMARY KEY,"
                                           "value BLOB NOT NULL)"),
                            error)
                 && execSql(query,
                            QStringLiteral("CREATE TABLE accounts("
                                           "id TEXT PRIMARY KEY,"
                                           "blob BLOB NOT NULL)"),
                            error);

            if (ok) {
                db.transaction();
                ok = writeAllMeta(query, meta, error);
                if (ok) {
                    query.prepare(QStringLiteral(
                        "INSERT INTO accounts(id, blob) VALUES(?, ?)"));
                    for (const Account &account : accounts) {
                        const QByteArray blob = Aead::encrypt(
                            key, serializeAccount(account),
                            accountAad(meta, account.id), error);
                        if (blob.isEmpty()) {
                            ok = false;
                            break;
                        }
                        query.bindValue(0, account.id);
                        query.bindValue(1, blob);
                        if (!query.exec()) {
                            setError(error, query.lastError().text());
                            ok = false;
                            break;
                        }
                    }
                }
                if (ok) {
                    if (!db.commit()) {
                        setError(error, db.lastError().text());
                        ok = false;
                    }
                } else {
                    db.rollback();
                }
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return ok;
}

void VaultStore::updateLoadedFileState()
{
    const QFileInfo info(m_path);
    m_loadedMtime = info.lastModified();
    m_loadedSize = info.size();
}

#include "core/VaultStore.h"

#include "core/Aead.h"
#include "core/Kdf.h"
#include "core/Secure.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QSysInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <cstdio>
#include <cstring>
#include <cerrno>
#include <utility>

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
    // Windows has no way to flush a directory: MoveFileEx() with
    // MOVEFILE_WRITE_THROUGH already makes the rename durable.
    if (directory)
        return;
    // FlushFileBuffers(), which _commit() uses, fails on a handle opened
    // read-only; the debug CRT then reports the misleading "Invalid file
    // descriptor" assertion. Open for read/write so the flush can succeed.
    QFile file(path);
    if (file.open(QIODevice::ReadWrite)) {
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
    if (!query.exec(QStringLiteral("SELECT key, value FROM meta"))) {
        setError(error, query.lastError().text());
        return false;
    }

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

bool writeFileAtomic(const QString &targetPath, const QByteArray &data, QString *error)
{
    const QFileInfo info(targetPath);
    QDir dir = info.absoluteDir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        setError(error, QStringLiteral("Unable to create directory"));
        return false;
    }
    const QString tempPath = dir.filePath(
        QStringLiteral(".bcauth-%1.tmp")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    QFile file(tempPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setError(error, file.errorString());
        return false;
    }
    if (file.write(data) != data.size()) {
        file.close();
        QFile::remove(tempPath);
        setError(error, QStringLiteral("Unable to write file"));
        return false;
    }
    file.flush();
    file.close();
    fsyncPath(tempPath, false);
    if (!atomicReplace(tempPath, targetPath, error)) {
        QFile::remove(tempPath);
        return false;
    }
    fsyncPath(dir.absolutePath(), true);
    return true;
}

} // namespace

VaultStore::VaultStore() = default;

VaultStore::~VaultStore()
{
    lock();
}

VaultStore::ResolvedPaths VaultStore::resolve(const QString &path)
{
    ResolvedPaths r;
    QFileInfo fi(path);
    if (fi.exists() && fi.isDir()) {
        QDir dir(path);
        r.metaPath = dir.filePath(QStringLiteral("meta.sqlite"));
        r.accountsDir = dir.filePath(QStringLiteral("accounts"));
        r.deletedDir = dir.filePath(QStringLiteral("deleted"));
        r.lockPath = dir.filePath(QStringLiteral("writable.lock"));
    } else {
        QDir parent(fi.absolutePath());
        r.metaPath = fi.absoluteFilePath();
        r.accountsDir = parent.filePath(fi.fileName() + QStringLiteral(".accounts"));
        r.deletedDir = parent.filePath(fi.fileName() + QStringLiteral(".deleted"));
        r.lockPath = parent.filePath(fi.fileName() + QStringLiteral(".writable.lock"));
    }
    return r;
}

QString VaultStore::accountFileName(const QString &id)
{
    return id + QStringLiteral(".enc");
}

QString VaultStore::defaultPath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("bcauth.sqlite"));
}

bool VaultStore::vaultExists(const QString &path)
{
    if (path.isEmpty())
        return false;
    const ResolvedPaths r = resolve(path);
    return QFileInfo::exists(r.metaPath) && QFileInfo(r.metaPath).isFile();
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

    const ResolvedPaths r = resolve(path);
    const QString connection = uniqueConnectionName(QStringLiteral("bcauth_read"));
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(r.metaPath);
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

    QByteArray key = Kdf::derive(password, meta.salt, meta.kdf, error);
    if (key.isEmpty())
        return false;

    const bool ok = createWithKey(path, meta, key, error);
    Secure::clear(key);
    return ok;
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
    m_paths = resolve(path);
    m_meta = meta;
    m_dataKey = Aead::randomBytes(Aead::KeySize);
    m_accounts.clear();
    m_unlocked = true;
    m_writable = false;
    m_ownsWritableLock = false;

    QDir parent(QFileInfo(m_paths.metaPath).absolutePath());
    if (!parent.exists() && !parent.mkpath(QStringLiteral("."))) {
        setError(error, QStringLiteral("Unable to create vault directory"));
        lock();
        return false;
    }
    QDir().mkpath(m_paths.accountsDir);
    QDir().mkpath(m_paths.deletedDir);

    if (!saveMeta(key, error)) {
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

    QByteArray key = Kdf::derive(password, meta.salt, meta.kdf, error);
    if (key.isEmpty())
        return false;

    const bool ok = unlockWithKey(path, meta, key, error);
    Secure::clear(key);
    return ok;
}

bool VaultStore::unlockWithKey(const QString &path, const VaultMeta &meta,
                               const QByteArray &key, QString *error)
{
    if (key.size() != Aead::KeySize) {
        setError(error, QStringLiteral("Invalid vault key"));
        return false;
    }

    const ResolvedPaths r = resolve(path);

    QString verifierError;
    QByteArray verifier;
    QByteArray encDataKey;
    bool metaOk = false;
    {
        const QString connection = uniqueConnectionName(QStringLiteral("bcauth_unlock"));
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(r.metaPath);
            db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
            if (!db.open()) {
                setError(error, db.lastError().text());
            } else {
                QHash<QString, QByteArray> values;
                metaOk = readMetaMap(db, &values, error);
                if (metaOk) {
                    verifier = values.value(QStringLiteral("verifier"));
                    encDataKey = values.value(QStringLiteral("data_key"));
                }
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(connection);
    }
    if (!metaOk)
        return false;

    QByteArray check = Aead::decrypt(key, verifier, metaAad(meta), &verifierError);
    const bool passwordOk = check == QByteArray(kVerifierPlaintext);
    Secure::clear(check);
    if (!passwordOk) {
        setError(error, QStringLiteral("Wrong password"));
        return false;
    }

    QByteArray dataKey = Aead::decrypt(key, encDataKey, metaAad(meta), error);
    if (dataKey.size() != Aead::KeySize) {
        Secure::clear(dataKey);
        if (error && error->isEmpty())
            setError(error, QStringLiteral("Unable to read vault data key"));
        return false;
    }

    QList<Account> accounts;
    QDir accountsDir(r.accountsDir);
    if (accountsDir.exists()) {
        const QStringList entries = accountsDir.entryList(QStringList() << QStringLiteral("*.enc"), QDir::Files);
        for (const QString &fileName : entries) {
            const QString id = fileName.left(fileName.size() - 4);
            if (QFileInfo::exists(r.deletedDir + QLatin1Char('/') + id + QStringLiteral(".tombstone")))
                continue;
            QFile file(accountsDir.filePath(fileName));
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const QByteArray blob = file.readAll();
            file.close();
            QByteArray plaintext = Aead::decrypt(dataKey, blob, accountAad(meta, id), nullptr);
            if (plaintext.isEmpty())
                continue;
            Account account;
            const bool readable = deserializeAccount(plaintext, &account);
            Secure::clear(plaintext);
            if (!readable)
                continue;
            accounts.append(std::move(account));
        }
    }

    lock();
    m_path = path;
    m_paths = r;
    m_meta = meta;
    m_dataKey = std::move(dataKey);
    m_accounts = std::move(accounts);
    m_unlocked = true;
    m_writable = false;
    m_ownsWritableLock = false;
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

    QByteArray newKey = Kdf::derive(newPassword, newMeta.salt, newMeta.kdf, error);
    if (newKey.isEmpty())
        return false;

    const bool ok = changePasswordWithKey(newMeta, newKey, error);
    Secure::clear(newKey);
    return ok;
}

bool VaultStore::changePasswordWithKey(const VaultMeta &meta, const QByteArray &key,
                                       QString *error)
{
    if (!ensureWritable(error))
        return false;
    if (key.size() != Aead::KeySize) {
        setError(error, QStringLiteral("Invalid vault key"));
        return false;
    }

    const VaultMeta oldMeta = m_meta;

    m_meta = meta;
    m_meta.vaultId = oldMeta.vaultId;
    m_meta.formatVersion = oldMeta.formatVersion;
    m_meta.revision = oldMeta.revision;

    if (!saveMeta(key, error)) {
        m_meta = oldMeta;
        return false;
    }
    return true;
}

void VaultStore::lock()
{
    releaseWritable();
    Secure::clear(m_dataKey);
    clearAccounts();
    m_meta = VaultMeta{};
    m_path.clear();
    m_paths = ResolvedPaths{};
    m_unlocked = false;
    m_writable = false;
    m_ownsWritableLock = false;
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

// placeholder correction below

bool VaultStore::addAccount(Account account, QString *error)
{
    if (!ensureWritable(error))
        return false;
    if (account.id.isEmpty())
        account.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (account.createdAt <= 0)
        account.createdAt = QDateTime::currentSecsSinceEpoch();

    const QString fileName = m_paths.accountsDir + QLatin1Char('/') + accountFileName(account.id);
    if (QFileInfo::exists(fileName)) {
        setError(error, QStringLiteral("Account already exists"));
        return false;
    }

    if (!writeAccountFile(account, error))
        return false;

    m_accounts.append(std::move(account));
    return true;
}

bool VaultStore::deleteAccount(const QString &id, QString *error)
{
    if (!ensureWritable(error))
        return false;

    for (int i = 0; i < m_accounts.size(); ++i) {
        if (m_accounts.at(i).id == id) {
            if (!removeAccountFile(id, error))
                return false;
            if (!writeTombstone(id, error))
                return false;
            m_accounts[i].clearSecret();
            m_accounts.removeAt(i);
            return true;
        }
    }

    setError(error, QStringLiteral("Account not found"));
    return false;
}

bool VaultStore::updateAccount(const Account &account, QString *error)
{
    if (!ensureWritable(error))
        return false;

    for (int i = 0; i < m_accounts.size(); ++i) {
        if (m_accounts.at(i).id == account.id) {
            if (!writeAccountFile(account, error))
                return false;
            m_accounts[i].clearSecret();
            m_accounts[i] = account;
            return true;
        }
    }

    setError(error, QStringLiteral("Account not found"));
    return false;
}

bool VaultStore::incrementCounter(const QString &id, QString *error)
{
    if (!ensureWritable(error))
        return false;

    for (Account &account : m_accounts) {
        if (account.id == id) {
            if (account.type != OtpType::Hotp) {
                setError(error, QStringLiteral("Account is not HOTP"));
                return false;
            }
            ++account.counter;
            if (!writeAccountFile(account, error))
                return false;
            return true;
        }
    }

    setError(error, QStringLiteral("Account not found"));
    return false;
}

bool VaultStore::reload(QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }
    scanAccounts();
    return true;
}

bool VaultStore::setWritable(bool writable, QString *error)
{
    return setWritable(writable, false, error);
}

bool VaultStore::setWritable(bool writable, bool force, QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }
    if (!writable) {
        releaseWritable();
        return true;
    }

    if (m_ownsWritableLock) {
        return verifyWritable(error);
    }

    if (writableLockExists() && !force) {
        if (!isWritableLockStale()) {
            setError(error, QStringLiteral("Vault is writable elsewhere: %1").arg(writableLockInfo()));
            return false;
        }
    }

    if (writableLockExists()) {
        removeWritableLock();
    }

    m_writableToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!writeWritableLock(error)) {
        m_writableToken.clear();
        return false;
    }
    m_writable = true;
    m_ownsWritableLock = true;
    return true;
}

bool VaultStore::takeOverWritable(QString *error)
{
    return setWritable(true, true, error);
}

void VaultStore::releaseWritable()
{
    if (m_ownsWritableLock && lockFileOwnedByMe()) {
        removeWritableLock();
    }
    m_writable = false;
    m_ownsWritableLock = false;
    m_writableToken.clear();
}

bool VaultStore::writableLockExists() const
{
    return QFileInfo::exists(m_paths.lockPath);
}

QString VaultStore::writableLockInfo() const
{
    QFile file(m_paths.lockPath);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray data = file.readAll();
    file.close();
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject())
        return QString::fromUtf8(data).trimmed();

    const QJsonObject obj = doc.object();
    const QString holder = obj.value(QStringLiteral("holder")).toString().trimmed();
    const QString host = obj.value(QStringLiteral("host")).toString().trimmed();
    if (!holder.isEmpty() && !host.isEmpty())
        return holder + QStringLiteral(" @ ") + host;
    if (!holder.isEmpty())
        return holder;
    if (!host.isEmpty())
        return host;
    return QStringLiteral("unknown holder");
}

bool VaultStore::isWritableLockStale() const
{
    const QFileInfo info(m_paths.lockPath);
    if (!info.exists())
        return false;
    const QDateTime modified = info.lastModified();
    return modified.secsTo(QDateTime::currentDateTime()) > 60;
}

void VaultStore::refreshWritableLock()
{
    if (!m_writable || !m_ownsWritableLock)
        return;
    if (!ensureWritable(nullptr))
        return;
    writeWritableLock(nullptr);
}

bool VaultStore::isWritable() const
{
    return m_writable && m_ownsWritableLock && lockFileOwnedByMe();
}

bool VaultStore::verifyWritable(QString *error)
{
    return ensureWritable(error);
}

bool VaultStore::lockFileOwnedByMe() const
{
    if (m_writableToken.isEmpty())
        return false;
    QFile file(m_paths.lockPath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isObject())
        return false;
    return doc.object().value(QStringLiteral("token")).toString() == m_writableToken;
}

bool VaultStore::ensureWritable(QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Vault is locked"));
        return false;
    }
    if (!m_writable || !m_ownsWritableLock || m_writableToken.isEmpty()) {
        setError(error, QStringLiteral("Write lock is not held"));
        return false;
    }
    if (!lockFileOwnedByMe()) {
        m_writable = false;
        m_ownsWritableLock = false;
        m_writableToken.clear();
        setError(error, QStringLiteral("Write lock was lost to another instance"));
        return false;
    }
    return true;
}

bool VaultStore::readWritableLock(QString *error) const
{
    Q_UNUSED(error);
    return writableLockExists();
}

bool VaultStore::writeWritableLock(QString *error)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("holder"), QString::number(QCoreApplication::applicationPid()));
    obj.insert(QStringLiteral("host"), QSysInfo::machineHostName());
    obj.insert(QStringLiteral("token"), m_writableToken);
    obj.insert(QStringLiteral("started"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    const QByteArray data = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    return writeFileAtomic(m_paths.lockPath, data, error);
}

bool VaultStore::removeWritableLock()
{
    return QFile::remove(m_paths.lockPath);
}

bool VaultStore::writeAccountFile(const Account &account, QString *error)
{
    QDir().mkpath(m_paths.accountsDir);
    const QString filePath = m_paths.accountsDir + QLatin1Char('/') + accountFileName(account.id);
    QByteArray plaintext = serializeAccount(account);
    const QByteArray blob = Aead::encrypt(m_dataKey, plaintext, accountAad(m_meta, account.id), error);
    Secure::clear(plaintext);
    if (blob.isEmpty())
        return false;
    return writeFileAtomic(filePath, blob, error);
}

bool VaultStore::removeAccountFile(const QString &id, QString *error)
{
    const QString filePath = m_paths.accountsDir + QLatin1Char('/') + accountFileName(id);
    if (QFileInfo::exists(filePath) && !QFile::remove(filePath)) {
        setError(error, QStringLiteral("Unable to remove account file"));
        return false;
    }
    return true;
}

bool VaultStore::writeTombstone(const QString &id, QString *error)
{
    QDir().mkpath(m_paths.deletedDir);
    const QString filePath = m_paths.deletedDir + QLatin1Char('/') + id + QStringLiteral(".tombstone");
    return writeFileAtomic(filePath, QByteArrayLiteral("deleted"), error);
}

bool VaultStore::hasTombstone(const QString &id) const
{
    return QFileInfo::exists(m_paths.deletedDir + QLatin1Char('/') + id + QStringLiteral(".tombstone"));
}

void VaultStore::clearAccounts()
{
    for (Account &account : m_accounts)
        account.clearSecret();
    m_accounts.clear();
}

void VaultStore::scanAccounts()
{
    clearAccounts();
    QDir accountsDir(m_paths.accountsDir);
    if (!accountsDir.exists())
        return;

    const QStringList entries = accountsDir.entryList(QStringList() << QStringLiteral("*.enc"), QDir::Files);
    for (const QString &fileName : entries) {
        const QString id = fileName.left(fileName.size() - 4);
        if (QFileInfo::exists(m_paths.deletedDir + QLatin1Char('/') + id + QStringLiteral(".tombstone")))
            continue;
        QFile file(accountsDir.filePath(fileName));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QByteArray blob = file.readAll();
        file.close();
        QByteArray plaintext = Aead::decrypt(m_dataKey, blob, accountAad(m_meta, id), nullptr);
        if (plaintext.isEmpty())
            continue;
        Account account;
        const bool readable = deserializeAccount(plaintext, &account);
        Secure::clear(plaintext);
        if (!readable)
            continue;
        m_accounts.append(std::move(account));
    }
}

bool VaultStore::saveMeta(const QByteArray &passwordKey, QString *error)
{
    m_meta.verifier = Aead::encrypt(passwordKey, QByteArray(kVerifierPlaintext), metaAad(m_meta), error);
    if (m_meta.verifier.isEmpty())
        return false;
    return buildMetaDatabase(m_paths.metaPath, m_meta, passwordKey, m_dataKey, error);
}

bool VaultStore::buildMetaDatabase(const QString &dbPath, const VaultMeta &meta,
                                   const QByteArray &key, const QByteArray &dataKey,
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
                 && execSql(query, QStringLiteral("DROP TABLE IF EXISTS accounts"), error)
                 && execSql(query,
                            QStringLiteral("CREATE TABLE IF NOT EXISTS meta("
                                           "key TEXT PRIMARY KEY,"
                                           "value BLOB NOT NULL)"),
                            error);

            if (ok) {
                db.transaction();
                // clear old meta rows
                QSqlQuery clearQuery(db);
                clearQuery.exec(QStringLiteral("DELETE FROM meta"));
                ok = writeAllMeta(query, meta, error);
                if (ok) {
                    const QByteArray encDataKey = Aead::encrypt(key, dataKey, metaAad(meta), error);
                    if (encDataKey.isEmpty()) {
                        ok = false;
                    } else {
                        ok = writeMetaRow(query, QStringLiteral("data_key"), encDataKey, error);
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

QStringList VaultStore::reconciliationFiles() const
{
    QStringList result;
    QDir dir(m_paths.accountsDir);
    if (!dir.exists())
        return result;
    const QStringList entries = dir.entryList(QDir::Files);
    for (const QString &fileName : entries) {
        if (!fileName.endsWith(QStringLiteral(".enc")))
            result.append(dir.filePath(fileName));
    }
    // conflict copies often contain sync-conflict
    QDir deletedDir(m_paths.deletedDir);
    if (deletedDir.exists()) {
        for (const QString &fileName : deletedDir.entryList(QDir::Files)) {
            if (!fileName.endsWith(QStringLiteral(".tombstone")))
                result.append(deletedDir.filePath(fileName));
        }
    }
    return result;
}

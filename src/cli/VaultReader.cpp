#include "cli/VaultReader.h"
#include "cli/QDataStreamCompat.h"

#include <argon2.h>
#include <cryptlib.h>
#include <aes.h>
#include <gcm.h>

#include <sqlite3.h>

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>

namespace cli {
namespace {

constexpr uint32_t kMetaMagic = 0x4243414D;
constexpr uint32_t kAccountMagic = 0x42434141;
constexpr uint32_t kAccountRecordMagic = 0x42434131;
constexpr char kVerifierPlaintext[] = "bcauth-vault-v1";
constexpr size_t kKeySize = 32;
constexpr size_t kNonceSize = 12;
constexpr size_t kTagSize = 16;

void setError(std::string *error, const std::string &message)
{
    if (error)
        *error = message;
}

bool hasSuffix(const std::string &value, const std::string &suffix)
{
    return value.size() >= suffix.size()
           && value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool exists(const std::string &path)
{
    struct stat info {};
    return ::stat(path.c_str(), &info) == 0;
}

std::vector<uint8_t> readFile(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file),
                                std::istreambuf_iterator<char>());
}

uint64_t parseNumber(const std::vector<uint8_t> &value, uint64_t fallback)
{
    if (value.empty())
        return fallback;
    std::string text(value.begin(), value.end());
    char *end = nullptr;
    const unsigned long long parsed = std::strtoull(text.c_str(), &end, 10);
    if (end == text.c_str())
        return fallback;
    return uint64_t(parsed);
}

bool decryptGcm(const std::vector<uint8_t> &key, const std::vector<uint8_t> &blob,
                const std::vector<uint8_t> &aad, std::vector<uint8_t> *out,
                std::string *error)
{
    out->clear();
    if (key.size() != kKeySize) {
        setError(error, "Invalid decryption key");
        return false;
    }
    if (blob.size() < kNonceSize + kTagSize) {
        setError(error, "Encrypted value is too short");
        return false;
    }

    const uint8_t *nonce = blob.data();
    const uint8_t *tag = blob.data() + blob.size() - kTagSize;
    const size_t cipherSize = blob.size() - kNonceSize - kTagSize;
    const uint8_t *cipher = blob.data() + kNonceSize;
    out->resize(cipherSize);

    try {
        CryptoPP::GCM<CryptoPP::AES>::Decryption dec;
        dec.SetKeyWithIV(key.data(), key.size(), nonce, kNonceSize);
        if (!dec.DecryptAndVerify(out->data(), tag, kTagSize, nonce, kNonceSize,
                                  aad.data(), aad.size(), cipher, cipherSize)) {
            wipeContainer(*out);
            setError(error, "Authentication failed");
            return false;
        }
    } catch (const std::exception &e) {
        wipeContainer(*out);
        setError(error, e.what());
        return false;
    }
    return true;
}

bool parseAccount(const std::vector<uint8_t> &data, Account *account)
{
    DataReader reader(data.data(), data.size());
    uint32_t magic = 0;
    uint32_t version = 0;
    if (!reader.readU32(magic) || !reader.readU32(version))
        return false;
    if (magic != kAccountRecordMagic || version != 1)
        return false;

    Account parsed;
    int64_t createdAt = 0;
    if (!reader.readString(parsed.id)
        || !reader.readString(parsed.issuer)
        || !reader.readString(parsed.name)
        || !reader.readByteArray(parsed.secret)
        || !reader.readI32(parsed.algorithm)
        || !reader.readI32(parsed.digits)
        || !reader.readI32(parsed.period)
        || !reader.readI32(parsed.type)
        || !reader.readU64(parsed.counter)
        || !reader.readI64(createdAt))
        return false;

    if (parsed.digits != 6 && parsed.digits != 8)
        parsed.digits = 6;
    if (parsed.period <= 0)
        parsed.period = 30;
    if (parsed.secret.empty())
        return false;

    *account = std::move(parsed);
    return true;
}

} // namespace

std::vector<uint8_t> VaultReader::metaAad() const
{
    std::vector<uint8_t> aad;
    appendU32(aad, kMetaMagic);
    appendU32(aad, m_formatVersion);
    appendByteArray(aad, m_vaultId);
    appendByteArray(aad, m_salt);
    appendU32(aad, m_memoryKiB);
    appendU32(aad, m_iterations);
    appendU32(aad, m_parallelism);
    appendU64(aad, m_revision);
    return aad;
}

std::vector<uint8_t> VaultReader::accountAad(const std::string &id) const
{
    std::vector<uint8_t> aad;
    appendU32(aad, kAccountMagic);
    appendU32(aad, m_formatVersion);
    appendByteArray(aad, m_vaultId);
    appendByteArray(aad, std::vector<uint8_t>(id.begin(), id.end()));
    return aad;
}

bool VaultReader::readMeta(const std::string &path, std::string *error)
{
    struct stat info {};
    const bool isDir = ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
    if (isDir) {
        m_metaPath = path + "/meta.sqlite";
        m_accountsDir = path + "/accounts";
        m_deletedDir = path + "/deleted";
    } else {
        m_metaPath = path;
        m_accountsDir = path + ".accounts";
        m_deletedDir = path + ".deleted";
    }

    sqlite3 *db = nullptr;
    if (sqlite3_open_v2(m_metaPath.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        const std::string message = db ? sqlite3_errmsg(db) : "Unable to open vault";
        sqlite3_close(db);
        setError(error, message);
        return false;
    }

    std::map<std::string, std::vector<uint8_t>> values;
    sqlite3_stmt *stmt = nullptr;
    bool ok = sqlite3_prepare_v2(db, "SELECT key, value FROM meta", -1, &stmt, nullptr) == SQLITE_OK;
    if (ok) {
        for (;;) {
            const int result = sqlite3_step(stmt);
            if (result == SQLITE_DONE)
                break;
            if (result != SQLITE_ROW) {
                setError(error, sqlite3_errmsg(db));
                ok = false;
                break;
            }
            const unsigned char *keyText = sqlite3_column_text(stmt, 0);
            const int keySize = sqlite3_column_bytes(stmt, 0);
            const void *blob = sqlite3_column_blob(stmt, 1);
            const int blobSize = sqlite3_column_bytes(stmt, 1);
            std::string key;
            if (keyText && keySize > 0)
                key.assign(reinterpret_cast<const char *>(keyText), size_t(keySize));
            std::vector<uint8_t> value;
            if (blob && blobSize > 0) {
                const uint8_t *bytes = static_cast<const uint8_t *>(blob);
                value.assign(bytes, bytes + blobSize);
            }
            values[key] = std::move(value);
        }
    } else {
        setError(error, sqlite3_errmsg(db));
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    if (!ok)
        return false;

    for (const char *key : {"format_version", "vault_id", "kdf_salt", "kdf_memory_kib",
                            "kdf_iterations", "kdf_parallelism", "revision", "verifier",
                            "data_key"}) {
        if (!values.count(key)) {
            setError(error, std::string("Vault metadata is missing '") + key + "'");
            return false;
        }
    }

    m_formatVersion = uint32_t(parseNumber(values["format_version"], 1));
    if (m_formatVersion != 1) {
        setError(error, "Unsupported vault format");
        return false;
    }
    m_vaultId = values["vault_id"];
    m_salt = values["kdf_salt"];
    m_memoryKiB = uint32_t(parseNumber(values["kdf_memory_kib"], 64 * 1024));
    m_iterations = uint32_t(parseNumber(values["kdf_iterations"], 3));
    m_parallelism = uint32_t(parseNumber(values["kdf_parallelism"], 4));
    m_revision = parseNumber(values["revision"], 0);
    m_verifier = values["verifier"];
    m_encDataKey = values["data_key"];

    if (m_vaultId.empty() || m_salt.empty() || m_verifier.empty()) {
        setError(error, "Vault metadata is invalid");
        return false;
    }
    return true;
}

bool VaultReader::decryptKeys(const std::string &password, std::string *error)
{
    std::vector<uint8_t> key(kKeySize);
    const int result = argon2id_hash_raw(
        m_iterations, m_memoryKiB, m_parallelism,
        password.data(), password.size(),
        m_salt.data(), m_salt.size(),
        key.data(), key.size());
    if (result != ARGON2_OK) {
        wipeContainer(key);
        setError(error, argon2_error_message(result));
        return false;
    }

    const std::vector<uint8_t> aad = metaAad();
    std::vector<uint8_t> verifier;
    if (!decryptGcm(key, m_verifier, aad, &verifier, nullptr)) {
        wipeContainer(key);
        setError(error, "Wrong password");
        return false;
    }
    const bool passwordOk = verifier.size() == sizeof(kVerifierPlaintext) - 1
                            && std::memcmp(verifier.data(), kVerifierPlaintext,
                                           verifier.size()) == 0;
    wipeContainer(verifier);
    if (!passwordOk) {
        wipeContainer(key);
        setError(error, "Wrong password");
        return false;
    }

    bool ok = decryptGcm(key, m_encDataKey, aad, &m_dataKey, error);
    wipeContainer(key);
    if (!ok)
        return false;
    if (m_dataKey.size() != kKeySize) {
        wipeContainer(m_dataKey);
        setError(error, "Unable to read vault data key");
        return false;
    }
    return true;
}

bool VaultReader::loadAccounts(std::string *error)
{
    struct dirent *entry = nullptr;
    DIR *dir = ::opendir(m_accountsDir.c_str());
    if (!dir)
        return true;

    std::vector<std::string> names;
    while ((entry = ::readdir(dir)) != nullptr) {
        const std::string name = entry->d_name;
        if (hasSuffix(name, ".enc"))
            names.push_back(name);
    }
    ::closedir(dir);
    std::sort(names.begin(), names.end());

    for (const std::string &name : names) {
        const std::string id = name.substr(0, name.size() - 4);
        if (exists(m_deletedDir + "/" + id + ".tombstone"))
            continue;
        const std::vector<uint8_t> blob = readFile(m_accountsDir + "/" + name);
        if (blob.empty())
            continue;
        std::vector<uint8_t> plaintext;
        if (!decryptGcm(m_dataKey, blob, accountAad(id), &plaintext, nullptr))
            continue;
        Account account;
        const bool readable = parseAccount(plaintext, &account);
        wipeContainer(plaintext);
        if (readable)
            m_accounts.push_back(std::move(account));
    }
    return true;
}

bool VaultReader::open(const std::string &path, const std::string &password, std::string *error)
{
    lock();
    if (!readMeta(path, error))
        return false;
    if (!decryptKeys(password, error)) {
        lock();
        return false;
    }
    if (!loadAccounts(error)) {
        lock();
        return false;
    }
    return true;
}

void VaultReader::lock()
{
    for (Account &account : m_accounts)
        wipeContainer(account.secret);
    m_accounts.clear();
    wipeContainer(m_dataKey);
    wipeContainer(m_vaultId);
    wipeContainer(m_salt);
    wipeContainer(m_verifier);
    wipeContainer(m_encDataKey);
}

} // namespace cli

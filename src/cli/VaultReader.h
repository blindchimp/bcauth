#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cli {

inline void wipe(void *data, size_t size)
{
    if (!data || !size)
        return;
    volatile uint8_t *bytes = static_cast<volatile uint8_t *>(data);
    while (size--)
        *bytes++ = 0;
    __asm__ __volatile__("" : : "r"(data) : "memory");
}

template <class T>
inline void wipeContainer(T &value)
{
    if (!value.empty())
        wipe(value.data(), value.size() * sizeof(typename T::value_type));
    value.clear();
}

struct Account {
    std::string id;
    std::string issuer;
    std::string name;
    std::vector<uint8_t> secret;
    int32_t algorithm = 0;
    int32_t digits = 6;
    int32_t period = 30;
    int32_t type = 0;
    uint64_t counter = 0;

    std::string label() const
    {
        if (issuer.empty())
            return name;
        if (name.empty() || name == issuer)
            return issuer;
        return issuer + " (" + name + ")";
    }
};

class VaultReader {
public:
    bool open(const std::string &path, const std::string &password, std::string *error);
    void lock();

    const std::vector<Account> &accounts() const { return m_accounts; }

private:
    bool readMeta(const std::string &path, std::string *error);
    bool decryptKeys(const std::string &password, std::string *error);
    bool loadAccounts(std::string *error);
    std::vector<uint8_t> metaAad() const;
    std::vector<uint8_t> accountAad(const std::string &id) const;

    std::string m_metaPath;
    std::string m_accountsDir;
    std::string m_deletedDir;
    std::vector<uint8_t> m_vaultId;
    std::vector<uint8_t> m_salt;
    uint32_t m_formatVersion = 1;
    uint32_t m_memoryKiB = 0;
    uint32_t m_iterations = 0;
    uint32_t m_parallelism = 0;
    uint64_t m_revision = 0;
    std::vector<uint8_t> m_verifier;
    std::vector<uint8_t> m_encDataKey;
    std::vector<uint8_t> m_dataKey;
    std::vector<Account> m_accounts;
};

} // namespace cli

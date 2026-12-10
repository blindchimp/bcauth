#include "cli/OtpGenerator.h"

#include <cryptlib.h>
#include <hmac.h>
#define CRYPTOPP_ENABLE_NAMESPACE_WEAK 1
#include <md5.h>
#undef CRYPTOPP_ENABLE_NAMESPACE_WEAK
#include <sha.h>

#include <cstdio>
#include <vector>

namespace cli {
namespace {

template <class Hash>
std::vector<uint8_t> computeHmac(const std::vector<uint8_t> &key,
                                 const uint8_t *message, size_t messageSize)
{
    CryptoPP::HMAC<Hash> hmac(key.data(), key.size());
    std::vector<uint8_t> digest(Hash::DIGESTSIZE);
    hmac.Update(message, messageSize);
    hmac.Final(digest.data());
    return digest;
}

std::vector<uint8_t> hmacFor(int32_t algorithm, const std::vector<uint8_t> &key,
                             const uint8_t *message, size_t messageSize)
{
    switch (algorithm) {
    case 1:
        return computeHmac<CryptoPP::SHA256>(key, message, messageSize);
    case 2:
        return computeHmac<CryptoPP::SHA512>(key, message, messageSize);
    case 3:
        return computeHmac<CryptoPP::Weak::MD5>(key, message, messageSize);
    default:
        return computeHmac<CryptoPP::SHA1>(key, message, messageSize);
    }
}

} // namespace

std::string generateOtp(const Account &account, uint64_t counter)
{
    if (account.secret.empty() || account.digits <= 0)
        return {};

    uint8_t message[8];
    for (int i = 7; i >= 0; --i) {
        message[i] = uint8_t(counter & 0xFF);
        counter >>= 8;
    }

    std::vector<uint8_t> digest = hmacFor(account.algorithm, account.secret,
                                          message, sizeof(message));
    if (digest.empty())
        return {};

    const size_t offset = digest.back() & 0x0F;
    if (offset + 4 > digest.size())
        return {};
    const uint32_t binary = (uint32_t(digest[offset]) << 24)
                            | (uint32_t(digest[offset + 1]) << 16)
                            | (uint32_t(digest[offset + 2]) << 8)
                            | uint32_t(digest[offset + 3]);
    wipeContainer(digest);

    uint32_t modulus = 1;
    for (int32_t i = 0; i < account.digits; ++i)
        modulus *= 10;
    const uint32_t code = (binary & 0x7FFFFFFF) % modulus;

    char out[16];
    std::snprintf(out, sizeof(out), "%0*u", account.digits, code);
    return std::string(out);
}

} // namespace cli

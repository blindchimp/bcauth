#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace cli {

inline void appendU32(std::vector<uint8_t> &out, uint32_t value)
{
    out.push_back(uint8_t(value >> 24));
    out.push_back(uint8_t(value >> 16));
    out.push_back(uint8_t(value >> 8));
    out.push_back(uint8_t(value));
}

inline void appendU64(std::vector<uint8_t> &out, uint64_t value)
{
    appendU32(out, uint32_t(value >> 32));
    appendU32(out, uint32_t(value));
}

inline void appendByteArray(std::vector<uint8_t> &out, const std::vector<uint8_t> &value)
{
    appendU32(out, uint32_t(value.size()));
    out.insert(out.end(), value.begin(), value.end());
}

inline std::string utf16beToUtf8(const uint8_t *data, size_t units)
{
    std::string out;
    auto emit = [&out](uint32_t cp) {
        if (cp < 0x80) {
            out.push_back(char(cp));
        } else if (cp < 0x800) {
            out.push_back(char(0xC0 | (cp >> 6)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(char(0xE0 | (cp >> 12)));
            out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(char(0xF0 | (cp >> 18)));
            out.push_back(char(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        }
    };

    for (size_t i = 0; i < units; ++i) {
        uint32_t unit = (uint32_t(data[i * 2]) << 8) | data[i * 2 + 1];
        if (unit >= 0xD800 && unit <= 0xDBFF && i + 1 < units) {
            const uint32_t low = (uint32_t(data[(i + 1) * 2]) << 8) | data[(i + 1) * 2 + 1];
            if (low >= 0xDC00 && low <= 0xDFFF) {
                emit(0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00));
                ++i;
                continue;
            }
        }
        if (unit >= 0xD800 && unit <= 0xDFFF)
            unit = 0xFFFD;
        emit(unit);
    }
    return out;
}

class DataReader {
public:
    DataReader(const uint8_t *data, size_t size)
        : m_data(data)
        , m_size(size)
    {
    }

    bool atEnd() const { return m_pos == m_size; }

    bool readU32(uint32_t &out)
    {
        const uint8_t *p = take(4);
        if (!p)
            return false;
        out = (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16)
              | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
        return true;
    }

    bool readI32(int32_t &out)
    {
        uint32_t value = 0;
        if (!readU32(value))
            return false;
        out = int32_t(value);
        return true;
    }

    bool readU64(uint64_t &out)
    {
        uint32_t hi = 0;
        uint32_t lo = 0;
        if (!readU32(hi) || !readU32(lo))
            return false;
        out = (uint64_t(hi) << 32) | lo;
        return true;
    }

    bool readI64(int64_t &out)
    {
        uint64_t value = 0;
        if (!readU64(value))
            return false;
        out = int64_t(value);
        return true;
    }

    bool readByteArray(std::vector<uint8_t> &out)
    {
        uint32_t length = 0;
        if (!readU32(length))
            return false;
        out.clear();
        if (length == 0xFFFFFFFF)
            return true;
        const uint8_t *p = take(length);
        if (!p)
            return false;
        out.assign(p, p + length);
        return true;
    }

    bool readString(std::string &out)
    {
        uint32_t length = 0;
        if (!readU32(length))
            return false;
        out.clear();
        if (length == 0xFFFFFFFF)
            return true;
        if (length == 0)
            return true;
        const uint8_t *p = take(length);
        if (!p)
            return false;
        out = utf16beToUtf8(p, length / 2);
        return true;
    }

private:
    const uint8_t *take(size_t count)
    {
        if (count > m_size - m_pos)
            return nullptr;
        const uint8_t *p = m_data + m_pos;
        m_pos += count;
        return p;
    }

    const uint8_t *m_data = nullptr;
    size_t m_size = 0;
    size_t m_pos = 0;
};

} // namespace cli

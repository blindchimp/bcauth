#pragma once

#include <QByteArray>
#include <QString>

#include <cstddef>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

namespace Secure {

// Overwrite a memory range in a way the compiler is not allowed to optimize
// away. A plain memset() on a buffer that is released immediately afterwards
// can be removed as a dead store, leaving copies of keys behind in freed heap
// memory.
inline void zero(void *data, std::size_t size) noexcept
{
    if (!data || size == 0)
        return;

#ifdef Q_OS_WIN
    SecureZeroMemory(data, static_cast<SIZE_T>(size));
#else
    volatile unsigned char *bytes = static_cast<volatile unsigned char *>(data);
    while (size-- > 0)
        *bytes++ = 0;
#  if defined(__GNUC__) || defined(__clang__)
    // Keep the compiler from proving the stores dead across this point.
    __asm__ __volatile__("" : : "r"(data) : "memory");
#  endif
#endif
}

// Zero the contents and drop the length. The allocation stays owned by the
// object, so it is either wiped in place or (when the buffer is shared) this
// object is detached first and its own copy is wiped, leaving other owners
// untouched.
inline void clear(QByteArray &value)
{
    if (value.isEmpty())
        return;
    zero(value.data(), static_cast<std::size_t>(value.size()));
    value.clear();
}

inline void clear(QString &value)
{
    if (value.isEmpty())
        return;
    zero(value.data(), static_cast<std::size_t>(value.size()) * sizeof(QChar));
    value.resize(0);
}

} // namespace Secure

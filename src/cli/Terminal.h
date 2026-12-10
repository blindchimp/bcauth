#pragma once

#include <termios.h>

#include <string>

namespace cli {

class Terminal {
public:
    bool enableRaw();
    void restore();

    enum class Result { Line, Abort, End };

    Result readLine(bool echo, std::string &line);
    int waitReady(int timeoutMs);
    bool readByte(unsigned char &byte);

private:
    bool m_raw = false;
    struct termios m_saved {};
};

} // namespace cli

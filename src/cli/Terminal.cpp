#include "cli/Terminal.h"

#include <cerrno>
#include <iostream>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

namespace cli {

bool Terminal::enableRaw()
{
    if (!::isatty(STDIN_FILENO))
        return false;
    if (::tcgetattr(STDIN_FILENO, &m_saved) != 0)
        return false;

    struct termios raw = m_saved;
    raw.c_lflag &= ~(tcflag_t(ECHO | ICANON | ISIG | IEXTEN));
    raw.c_iflag &= ~(tcflag_t(IXON | IXOFF));
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0)
        return false;

    m_raw = true;
    return true;
}

void Terminal::restore()
{
    if (m_raw) {
        ::tcsetattr(STDIN_FILENO, TCSANOW, &m_saved);
        m_raw = false;
    }
}

int Terminal::waitReady(int timeoutMs)
{
    struct pollfd pfd {};
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    for (;;) {
        const int result = ::poll(&pfd, 1, timeoutMs);
        if (result < 0 && errno == EINTR)
            continue;
        return result;
    }
}

bool Terminal::readByte(unsigned char &byte)
{
    for (;;) {
        const ssize_t count = ::read(STDIN_FILENO, &byte, 1);
        if (count == 1)
            return true;
        if (count < 0 && errno == EINTR)
            continue;
        return false;
    }
}

Terminal::Result Terminal::readLine(bool echo, std::string &line)
{
    line.clear();
    if (!m_raw) {
        if (!std::getline(std::cin, line))
            return Result::End;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        return Result::Line;
    }

    static const char backspace[] = "\b \b";
    for (;;) {
        unsigned char byte = 0;
        if (!readByte(byte))
            return Result::End;
        if (byte == 0x1B || byte == 0x03)
            return Result::Abort;
        if (byte == '\r' || byte == '\n') {
            const char newline[] = "\n";
            ::write(STDOUT_FILENO, newline, sizeof(newline) - 1);
            return Result::Line;
        }
        if (byte == 0x7F || byte == 0x08) {
            if (!line.empty()) {
                line.pop_back();
                if (echo)
                    ::write(STDOUT_FILENO, backspace, sizeof(backspace) - 1);
            }
            continue;
        }
        if (byte == 0 || byte >= 0x20) {
            line.push_back(char(byte));
            if (echo)
                ::write(STDOUT_FILENO, &byte, 1);
        }
    }
}

} // namespace cli

#include "cli/OtpGenerator.h"
#include "cli/Terminal.h"
#include "cli/VaultReader.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <string>

namespace {

volatile sig_atomic_t g_stop = 0;

void onSignal(int)
{
    g_stop = 1;
}

int64_t nowMillis()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

struct TerminalGuard {
    cli::Terminal *terminal;
    ~TerminalGuard() { terminal->restore(); }
};

} // namespace

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: bcauth-cli <vault-file>\n");
        return 2;
    }

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGHUP, onSignal);

    cli::Terminal terminal;
    terminal.enableRaw();
    TerminalGuard guard { &terminal };

    std::fputs("Password: ", stdout);
    std::fflush(stdout);
    std::string password;
    if (terminal.readLine(false, password) != cli::Terminal::Result::Line)
        return 1;

    cli::VaultReader reader;
    std::string error;
    const bool unlocked = reader.open(argv[1], password, &error);
    cli::wipeContainer(password);
    if (!unlocked) {
        std::fprintf(stderr, "Unable to unlock vault: %s\n", error.c_str());
        return 1;
    }

    const std::vector<cli::Account> &accounts = reader.accounts();
    if (accounts.empty()) {
        std::fputs("No accounts found in vault\n", stderr);
        return 1;
    }

    std::fputs("Accounts:\n", stdout);
    for (size_t i = 0; i < accounts.size(); ++i)
        std::printf("%2zu) %s\n", i + 1, accounts[i].label().c_str());
    std::fputs("Account number: ", stdout);
    std::fflush(stdout);

    std::string choice;
    if (terminal.readLine(true, choice) != cli::Terminal::Result::Line)
        return 1;

    char *end = nullptr;
    const unsigned long long selected = std::strtoull(choice.c_str(), &end, 10);
    if (end == choice.c_str() || selected == 0 || selected > accounts.size()) {
        std::fputs("Invalid account number\n", stderr);
        return 1;
    }
    const cli::Account &account = accounts[size_t(selected - 1)];

    const int64_t period = account.period > 0 ? int64_t(account.period) : 30;
    const bool hotp = account.type == 1;
    uint64_t counter = hotp ? account.counter : 0;
    int64_t nextMs = 0;
    auto schedule = [&]() {
        const int64_t now = nowMillis();
        if (hotp) {
            nextMs = now + period * 1000;
        } else {
            counter = uint64_t(now / (period * 1000));
            nextMs = (int64_t(counter) + 1) * period * 1000;
        }
    };
    schedule();

    while (!g_stop) {
        std::string code = cli::generateOtp(account, counter);
        std::fputs(code.c_str(), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
        cli::wipeContainer(code);
        if (hotp)
            ++counter;

        while (!g_stop) {
            int timeout = int(nextMs - nowMillis());
            if (timeout < 0)
                timeout = 0;
            const int ready = terminal.waitReady(timeout);
            if (ready < 0) {
                if (g_stop)
                    break;
                continue;
            }
            if (ready > 0) {
                unsigned char byte = 0;
                if (!terminal.readByte(byte) || byte == 0x1B || byte == 0x03) {
                    g_stop = 1;
                    break;
                }
                continue;
            }
            if (nowMillis() >= nextMs)
                break;
        }
        if (g_stop)
            break;
        if (hotp)
            nextMs += period * 1000;
        else
            schedule();
    }

    reader.lock();
    return 0;
}

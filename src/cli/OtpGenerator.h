#pragma once

#include "cli/VaultReader.h"

#include <cstdint>
#include <string>

namespace cli {

std::string generateOtp(const Account &account, uint64_t counter);

}

// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdlib>
#include <filesystem>
#include <string>

namespace sq80_test {

inline std::string findDumpDir() {
    if (const char* env = std::getenv("OPENAM_SQ80_DUMP_DIR")) {
        if (*env != '\0' && std::filesystem::exists(env))
            return env;
    }
    const char* candidates[] = {
        "../synthesizer-dumps/Synthesizers/Ensoniq",
        "../../synthesizer-dumps/Synthesizers/Ensoniq",
        "../../../synthesizer-dumps/Synthesizers/Ensoniq",
    };
    for (const char* p : candidates) {
        if (std::filesystem::exists(p))
            return p;
    }
    return {};
}

} // namespace sq80_test

#pragma once

#include <cstdlib>

namespace nwii::runtime {

inline bool set_environment(const char* name, const char* value,
                            bool overwrite = false) noexcept {
#if defined(_WIN32)
    if (!overwrite && std::getenv(name) != nullptr) {
        return true;
    }
    return _putenv_s(name, value) == 0;
#else
    return ::setenv(name, value, overwrite ? 1 : 0) == 0;
#endif
}

}  // namespace nwii::runtime

// getenv() walks environ under a process-wide lock. The runtime's diagnostic
// switches were read with it on per-block and per-store hot paths, which cost
// most of the single-thread CPU time and serialises host threads. The
// environment is not modified after start-up, so each literal name is read
// once per call site (thread-safe static initialisation).
#define NWII_CACHED_GETENV(name)                                               \
    ([]() -> const char* {                                                     \
        static const char* const nwii_cached_env_value = std::getenv(name);    \
        return nwii_cached_env_value;                                          \
    }())

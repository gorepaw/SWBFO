#pragma once

// Lets the tests run side by side (tools/test/run_core_tests.sh -j 12, or a
// second checkout's run at the same time): each test process gets a temp
// folder of its own.
//
// Before main() this makes <system temp>/swbfo_test_temp/<pid>_<n> and points
// TMP, TEMP and TMPDIR at it, so every std::filesystem::temp_directory_path()
// in the test and in the code it calls lands there; the fixed names the tests
// use (swbfo_quest_test.sqlite and so on) then can't meet another process's.
// The folder is removed when the process exits normally; one left by a
// crashed run is harmless (nothing else uses its pid).
//
// Included by test.h, so every test that uses CHECK has it. No <windows.h>
// here: its near/far macros would break swbfo::test::near.

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace swbfo::test {

class ProcessTempDir {
public:
    ProcessTempDir() {
        std::error_code ec;
        const std::filesystem::path base = std::filesystem::temp_directory_path(ec);
        if (ec) return;  // leave the temp folder as it is
#ifdef _WIN32
        const long pid = long(_getpid());
#else
        const long pid = long(getpid());
#endif
        static std::atomic<int> counter{0};
        for (int tries = 0; tries < 100; ++tries) {
            const auto dir = base / "swbfo_test_temp" / (std::to_string(pid) + "_" + std::to_string(counter++));
            std::filesystem::create_directories(dir.parent_path(), ec);
            if (std::filesystem::create_directory(dir, ec) && !ec) {
                dir_ = dir;
                break;
            }
        }
        if (dir_.empty()) return;
        const std::string value = dir_.string();
#ifdef _WIN32
        _putenv_s("TMP", value.c_str());
        _putenv_s("TEMP", value.c_str());
        _putenv_s("TMPDIR", value.c_str());
#else
        setenv("TMPDIR", value.c_str(), 1);
        setenv("TMP", value.c_str(), 1);
        setenv("TEMP", value.c_str(), 1);
#endif
    }
    ~ProcessTempDir() {
        if (dir_.empty()) return;
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }
    ProcessTempDir(const ProcessTempDir&) = delete;
    ProcessTempDir& operator=(const ProcessTempDir&) = delete;

    // Empty when it couldn't be made (the system temp folder is used then).
    const std::filesystem::path& path() const { return dir_; }

private:
    std::filesystem::path dir_;
};

// One per process (an inline variable: the same object in every file of the test).
inline const ProcessTempDir process_temp_dir;

} // namespace swbfo::test

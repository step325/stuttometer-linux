// A session file must survive a full disk. The nearest test, tests/test_session_bundle.cpp,
// has no portable way to make a write fail; here RLIMIT_FSIZE does it.
#include "test_common.hpp"

#include <csignal>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <sys/resource.h>
#include <unistd.h>

#include "stuttometer/session_bundle.hpp"

namespace fs = std::filesystem;

static void limit_file_size(rlim_t bytes) {
    rlimit limit{};
    STUTTO_ASSERT(getrlimit(RLIMIT_FSIZE, &limit) == 0);
    limit.rlim_cur = bytes;
    STUTTO_ASSERT(setrlimit(RLIMIT_FSIZE, &limit) == 0);
}

static std::vector<std::string> record_types(const fs::path& path) {
    std::vector<std::string> types;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        types.push_back(nlohmann::json::parse(line).at("type"));  // throws on a truncated line
    }
    return types;
}

static void test_writes_resume_after_a_full_disk(const fs::path& path) {
    stuttometer::SessionBundleWriter writer;
    STUTTO_ASSERT(writer.open(path, nlohmann::json::object(), false));
    stuttometer::DiagnosticReport report;
    STUTTO_ASSERT(writer.write_report(report, false));

    limit_file_size(fs::file_size(path) + 100);  // room for a part of the next line only
    STUTTO_ASSERT(!writer.write_report(report, false));
    STUTTO_ASSERT(!writer.write_report(report, false));
    STUTTO_ASSERT(record_types(path) == std::vector<std::string>({"header", "report"}));

    limit_file_size(RLIM_INFINITY);
    STUTTO_ASSERT(writer.write_report(report, false));
    STUTTO_ASSERT(writer.write_cli_summary(2, 1.0));
    writer.close();
    STUTTO_ASSERT(record_types(path) == std::vector<std::string>({"header", "report", "report", "summary"}));
}

int main() {
    std::cout << "=== Stuttometer Linux session bundle tests ===\n";
    std::signal(SIGXFSZ, SIG_IGN);
    const fs::path path = fs::temp_directory_path() / ("stutto_bundle_" + std::to_string(getpid()) + ".jsonl");
    int rc = 0;
    try {
        test_writes_resume_after_a_full_disk(path);
        std::cout << "All tests PASSED.\n";
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        rc = 1;
    }
    fs::remove(path);
    return rc;
}

// Runs a harness over stored inputs without libFuzzer: regressions and the seed corpus stay
// covered by the normal test suite. Arguments are files or directories; missing ones are skipped.
#include "fuzz_common.hpp"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

namespace {

namespace fs = std::filesystem;

// Processor time, so that a busy machine does not fail the test.
constexpr double MAX_CPU_SECONDS = 5.0;

std::vector<fs::path> collect_inputs(int argc, char** argv) {
    std::vector<fs::path> inputs;
    for (int i = 1; i < argc; ++i) {
        if (fs::is_regular_file(argv[i])) inputs.emplace_back(argv[i]);
        if (!fs::is_directory(argv[i])) continue;
        for (const auto& entry : fs::directory_iterator(argv[i])) {
            if (entry.is_regular_file()) inputs.push_back(entry.path());
        }
    }
    std::sort(inputs.begin(), inputs.end());
    return inputs;
}

bool replay(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    std::cout << "  -> " << path.string() << " (" << bytes.size() << " bytes)" << std::endl;
    const std::clock_t start = std::clock();
    LLVMFuzzerTestOneInput(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    const double seconds = static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC;
    if (seconds > MAX_CPU_SECONDS) std::cerr << "[FAILED] too slow: " << seconds << " s\n";
    return seconds <= MAX_CPU_SECONDS;
}

} // namespace

int main(int argc, char** argv) {
    const std::vector<fs::path> inputs = collect_inputs(argc, argv);
    if (inputs.empty()) {
        std::cerr << "[FAILED] no input found\n";
        return 1;
    }
    const auto failures = std::count_if(inputs.begin(), inputs.end(), [](const fs::path& path) { return !replay(path); });
    std::cout << inputs.size() << " inputs, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}

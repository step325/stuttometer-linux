// Process names from comm and cmdline (src/linux/proc_scan_linux.cpp), read from a fake /proc.
//
// Input: comm, newline, target name, newline, cmdline.
#include "fuzz_common.hpp"
#include "linux/platform_internal.hpp"

#include <filesystem>
#include <fstream>

#include <unistd.h>

using namespace stuttometer;

namespace {

constexpr uint32_t PID = 7;

// A private directory with one process, removed at exit. run_fuzz.sh sets TMPDIR.
struct FakeProc {
    FakeProc() {
        std::string name = (std::filesystem::temp_directory_path() / "stt-fuzz-proc-XXXXXX").string();
        FUZZ_CHECK(mkdtemp(name.data()) != nullptr);
        root = name;
        std::filesystem::create_directory(root / std::to_string(PID));
    }
    ~FakeProc() {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }
    void write(const char* leaf, std::string_view bytes) const {
        std::ofstream file(root / std::to_string(PID) / leaf, std::ios::binary | std::ios::trunc);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        FUZZ_CHECK(file.good());
    }
    std::filesystem::path root;
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    static const FakeProc proc;
    std::string_view cmdline = stt_fuzz::as_text(data, size);
    const std::string_view comm = stt_fuzz::take_until(cmdline, '\n');
    const std::string_view target = stt_fuzz::take_until(cmdline, '\n');
    proc.write("comm", std::string(comm) + "\n");
    proc.write("cmdline", cmdline);

    const std::string root = proc.root.string();
    const std::string name = linux_impl::read_process_name(PID, root);
    FUZZ_CHECK(stt_fuzz::is_valid_utf8(name) && !stt_fuzz::has_control(name, ""));
    FUZZ_CHECK(name.size() <= linux_impl::CleanName::MAX_BYTES);

    std::vector<linux_impl::ProcEntry> processes;
    FUZZ_CHECK(linux_impl::scan_processes(processes, root));
    FUZZ_CHECK(processes.size() <= 1);
    FUZZ_CHECK(processes.empty() || linux_impl::is_live_process(PID, root));
    // The scan reads comm into 64 bytes; the kernel never writes more than 15.
    if (!processes.empty() && comm.size() < 64) FUZZ_CHECK(processes[0].name == name);

    for (const bool exact_only : {false, true}) {
        const auto match = linux_impl::select_process(processes, target, exact_only, PID);
        FUZZ_CHECK((match.pid == PID) == (match.tier != linux_impl::MatchTier::NONE));
    }
    return 0;
}

#pragma once

// Decides which functions of which files get a probe, and checks every file before that.
// A probe placed in the middle of an instruction could crash the game.
//
// No probe is ever placed in a process before the guard has cleared it of anti-cheats, and there is no way
// to place one in a process that was not named: a probe for "every process" would reach games unchecked.

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <sys/types.h>

#include "linux/anticheat/inspection.hpp"
#include "linux/capture/process_maps.hpp"
#include "linux/capture/unique_fd.hpp"
#include "linux/capture/vk_offsets.hpp"

namespace stuttometer::linux_port {

class ElfFile;

enum class BindResult : uint8_t { BOUND, GONE, FOREIGN_USER, REFUSED };

// How a process is checked. Without a guard the binder follows a process but never places a probe.
struct ProbeGuard {
    std::function<GameInspection(uint32_t pid)> inspect;  // the whole game, before the first probe
    std::function<GameInspection(uint32_t pid)> recheck;  // what is loaded now, before every search
    std::function<std::string(uint32_t pid)> identify;    // changes when the process becomes another program
    explicit operator bool() const noexcept { return inspect && recheck && identify; }
};

class TargetBinder {
public:
    // Places a probe and returns a handle that removes it, or null on failure.
    using AttachCall = std::function<std::shared_ptr<void>(int pid, int file_fd, const CallSite& site)>;

    TargetBinder(uid_t owner, bool with_pipelines, AttachCall attach, ProbeGuard guard)
        : owner_(owner), with_pipelines_(with_pipelines), attach_(std::move(attach)), guard_(std::move(guard)) {}

    // Only processes of the owner are accepted: the kernel does not enforce this for uprobes.
    // REFUSED: refusal() says why, and nothing was placed.
    BindResult bind(uint32_t pid);
    void unbind() noexcept;

    // Liveness comes from the pidfd: attaching to a dead process succeeds without error.
    bool is_target_alive() const noexcept;

    void set_drivers(DriverOffsets drivers);

    // True while the process may have probes. False: all of them are gone, and refusal() says why.
    bool recheck();
    // Why the last process was refused; its verdict is NONE_RECOGNIZED when none was.
    const GameInspection& refusal() const noexcept { return refusal_; }

    // Looks for graphics libraries that are not probed yet.
    void scan();

    // The loader gave process pid this address for an API function.
    void on_function_address(uint32_t pid, stt_api api, uint64_t address);

    size_t probe_count() const noexcept { return probes_.size(); }
    bool has_present_probe() const noexcept { return has_present_probe_; }
    // A mapped graphics library was replaced on disk: only a restart of the game helps.
    bool has_stale_library() const noexcept { return has_stale_library_; }

private:
    using FileId = std::pair<uint64_t, uint64_t>;                    // device, inode
    using ProbeId = std::tuple<uint64_t, uint64_t, uint64_t, bool>;  // device, inode, offset, is pipeline

    bool is_graphics_file(std::string_view path) const noexcept;
    bool keep_if_clear(GameInspection inspection);
    void remove_probes() noexcept;
    void inspect_file(int fd, const FileId& id);
    void add_exports(int fd, const FileId& id, const ElfFile& elf);
    void add_probe(int fd, const FileId& id, const ElfFile& elf, CallSite site);

    const uid_t owner_;
    const bool with_pipelines_;
    const AttachCall attach_;
    const ProbeGuard guard_;
    GameInspection refusal_{.verdict = AntiCheatVerdict::NONE_RECOGNIZED};
    std::string identity_;
    uint32_t pid_{0};  // 0: none
    UniqueFd pidfd_;
    DriverOffsets drivers_;
    std::set<std::pair<uint64_t, std::string>> seen_files_;  // inode, path
    std::set<ProbeId> probe_ids_;
    std::vector<std::shared_ptr<void>> probes_;
    bool has_present_probe_{false};
    bool has_stale_library_{false};
};

} // namespace stuttometer::linux_port

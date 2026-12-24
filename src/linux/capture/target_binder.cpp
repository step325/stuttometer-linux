#include "linux/capture/target_binder.hpp"

#include <algorithm>
#include <array>
#include <string_view>

#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/syscall.h>

#include "linux/capture/elf_symbols.hpp"
#include "linux/platform_internal.hpp"

namespace stuttometer::linux_port {

namespace {

struct ExportedCall {
    std::string_view library;  // start of the SONAME
    const char* function;
    stt_api api;
};

constexpr std::array<ExportedCall, 8> EXPORTED_CALLS{{
    {"libvulkan.so", "vkQueuePresentKHR", STT_API_VK_PRESENT},
    {"libvulkan.so", "vkGetDeviceProcAddr", STT_API_VK_GET_PROC_ADDR},
    {"libvulkan.so", "vkCreateGraphicsPipelines", STT_API_VK_GRAPHICS_PIPELINE},
    {"libvulkan.so", "vkCreateComputePipelines", STT_API_VK_COMPUTE_PIPELINE},
    {"libEGL.so", "eglSwapBuffers", STT_API_EGL_SWAP},
    {"libGL.so", "glXSwapBuffers", STT_API_GLX_SWAP},
    {"libGLX.so", "glXSwapBuffers", STT_API_GLX_SWAP},
    {"win32u.so", "win32u_vkQueuePresentKHR", STT_API_VK_PRESENT},  // Wine, when a layer hides the driver
}};

constexpr std::array<const char*, 5> LIBRARY_DIRS{"/usr/lib", "/usr/lib64", "/usr/lib/x86_64-linux-gnu", "/usr/lib32",
                                                  "/usr/lib/i386-linux-gnu"};
constexpr std::array<const char*, 4> LIBRARY_NAMES{"libvulkan.so.1", "libEGL.so.1", "libGL.so.1", "libGLX.so.0"};

bool is_pipeline(stt_api api) noexcept {
    return api == STT_API_VK_GRAPHICS_PIPELINE || api == STT_API_VK_COMPUTE_PIPELINE;
}

bool is_graphics_library(std::string_view name) noexcept {
    return std::any_of(EXPORTED_CALLS.begin(), EXPORTED_CALLS.end(),
                       [name](const ExportedCall& call) { return name.starts_with(call.library); });
}

std::string_view base_name(std::string_view path) noexcept {
    return path.substr(path.rfind('/') + 1);
}

// Regular files only; O_NONBLOCK keeps a planted FIFO from blocking us.
UniqueFd open_regular(const std::string& path, struct stat& info) noexcept {
    UniqueFd fd(open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY));
    if (fd && (fstat(fd.get(), &info) != 0 || !S_ISREG(info.st_mode))) fd.reset();
    return fd;
}

// The file behind a mapping. The device number in maps is not st_dev on btrfs, so only the
// inode is compared here; driver offsets are compared by fstat device and inode.
UniqueFd open_mapping(uint32_t pid, const FileMapping& mapping, struct stat& info) {
    UniqueFd fd = open_regular("/proc/" + std::to_string(pid) + "/root" + mapping.path, info);
    if (fd && info.st_ino != mapping.inode) fd.reset();
    return fd;
}

} // namespace

BindResult TargetBinder::bind(uint32_t pid) {
    unbind();
    UniqueFd pidfd(static_cast<int>(syscall(SYS_pidfd_open, pid, 0)));
    if (!pidfd) return BindResult::GONE;
    const bool owned = linux_impl::is_owned_by(pid, owner_);
    pidfd_ = std::move(pidfd);  // the check above is valid only if the same process is still there
    if (!is_target_alive()) {
        pidfd_.reset();
        return BindResult::GONE;
    }
    if (!owned) {
        pidfd_.reset();
        return BindResult::FOREIGN_USER;
    }
    pid_ = pid;
    mode_ = Mode::ONE_PROCESS;
    return BindResult::BOUND;
}

void TargetBinder::bind_all_processes() {
    unbind();
    mode_ = Mode::ALL_PROCESSES;
}

void TargetBinder::unbind() noexcept {
    probes_.clear();
    probe_ids_.clear();
    seen_files_.clear();
    pidfd_.reset();
    pid_ = 0;
    mode_ = Mode::IDLE;
    has_present_probe_ = false;
    has_stale_library_ = false;
}

bool TargetBinder::is_target_alive() const noexcept {
    if (!pidfd_) return false;
    pollfd item{pidfd_.get(), POLLIN, 0};
    return poll(&item, 1, 0) == 0;
}

void TargetBinder::set_drivers(DriverOffsets drivers) {
    drivers_ = std::move(drivers);
    seen_files_.clear();  // look at the mapped files again, now that drivers can be recognised
}

bool TargetBinder::is_graphics_file(std::string_view path) const noexcept {
    return is_graphics_library(base_name(path)) ||
           std::any_of(drivers_.files.begin(), drivers_.files.end(),
                       [path](const DriverFile& driver) { return base_name(driver.path) == base_name(path); });
}

void TargetBinder::scan() {
    if (mode_ == Mode::ONE_PROCESS) scan_process();
    if (mode_ == Mode::ALL_PROCESSES) scan_system_libraries();
}

void TargetBinder::scan_process() {
    for (const FileMapping& mapping : read_mappings(pid_)) {
        if (mapping.deleted) {
            has_stale_library_ = has_stale_library_ || is_graphics_file(mapping.path);
            continue;
        }
        if (!seen_files_.emplace(mapping.inode, mapping.path).second) continue;
        struct stat info {};
        const UniqueFd fd = open_mapping(pid_, mapping, info);
        if (fd) inspect_file(fd.get(), {info.st_dev, info.st_ino});
    }
}

void TargetBinder::scan_system_libraries() {
    std::vector<std::string> paths;
    for (const char* dir : LIBRARY_DIRS) {
        for (const char* name : LIBRARY_NAMES) paths.push_back(std::string(dir) + "/" + name);
    }
    for (const DriverFile& file : drivers_.files) paths.push_back(file.path);
    for (const std::string& path : paths) {
        struct stat info {};
        const UniqueFd fd = open_regular(path, info);
        if (fd && seen_files_.emplace(info.st_ino, path).second) inspect_file(fd.get(), {info.st_dev, info.st_ino});
    }
}

void TargetBinder::inspect_file(int fd, const FileId& id) {
    const auto elf = ElfFile::read(fd);
    if (!elf) return;
    for (const DriverFile& driver : drivers_.files) {
        if (driver.device != id.first || driver.inode != id.second) continue;
        for (const CallSite& site : driver.sites) add_probe(fd, id, *elf, site);
    }
    add_exports(fd, id, *elf);
}

void TargetBinder::add_exports(int fd, const FileId& id, const ElfFile& elf) {
    const std::string name = elf.soname();
    if (!is_graphics_library(name)) return;
    for (const ExportedCall& call : EXPORTED_CALLS) {
        if (!name.starts_with(call.library)) continue;
        if (const auto offset = elf.find_function(call.function)) add_probe(fd, id, elf, {*offset, call.api, false});
    }
}

void TargetBinder::add_probe(int fd, const FileId& id, const ElfFile& elf, CallSite site) {
    if (is_pipeline(site.api) && !with_pipelines_) return;
    if (!elf.is_code_offset(site.file_offset)) return;
    const ProbeId probe_id{id.first, id.second, site.file_offset, is_pipeline(site.api)};
    if (probe_ids_.contains(probe_id)) return;
    site.is_32bit = elf.is_32bit();
    auto probe = attach_(mode_ == Mode::ALL_PROCESSES ? -1 : static_cast<int>(pid_), fd, site);
    if (!probe) return;
    probe_ids_.insert(probe_id);
    probes_.push_back(std::move(probe));
    if (!is_pipeline(site.api) && site.api != STT_API_VK_GET_PROC_ADDR) has_present_probe_ = true;
}

void TargetBinder::on_function_address(uint32_t pid, stt_api api, uint64_t address) {
    if (mode_ == Mode::IDLE || (mode_ == Mode::ONE_PROCESS && pid != pid_)) return;
    if (mode_ == Mode::ALL_PROCESSES && !linux_impl::is_owned_by(pid, owner_)) return;
    for (const FileMapping& mapping : read_mappings(pid)) {
        if (address < mapping.start || address >= mapping.end || mapping.deleted) continue;
        struct stat info {};
        const UniqueFd fd = open_mapping(pid, mapping, info);
        const auto elf = fd ? ElfFile::read(fd.get()) : std::nullopt;
        if (!elf) return;
        const CallSite site{address - mapping.start + mapping.file_offset, api, false};
        add_probe(fd.get(), {info.st_dev, info.st_ino}, *elf, site);
        return;
    }
}

} // namespace stuttometer::linux_port

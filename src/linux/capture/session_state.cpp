// Queries and small controls of CaptureSession.
#include "linux/capture/session_impl.hpp"

#include <algorithm>
#include <cstring>

#include "linux/capture/compositor.hpp"
#include "linux/platform_internal.hpp"

namespace stuttometer {

std::string format_etw_start_error(uint32_t error) {
    switch (error) {
        case EPERM: return "the BPF programs were not loaded: start with sudo";
        case ENOTSUP: return "this kernel does not accept the BPF programs";
        default: return std::strerror(static_cast<int>(error));
    }
}

namespace linux_port {

uint32_t find_compositor_pid() {
    constexpr const char* NAMES[] = {"kwin_wayland", "gnome-shell", "gamescope", "gamescope-wl", "Hyprland", "sway"};
    std::vector<linux_impl::ProcEntry> processes;
    linux_impl::scan_processes(processes);
    for (const char* name : NAMES) {
        for (const auto& process : processes) {
            if (process.name == name) return process.pid;
        }
    }
    return 0;
}

EtwSessionConfig without_absent_providers(EtwSessionConfig config) noexcept {
    config.enable_dxgkrnl = false;
    config.enable_dwm_core = false;
    config.enable_antimalware = false;
    // Pipelines are created inside the game: only a probe can see that.
    config.enable_d3d12 = config.enable_d3d12 && selected_frame_source() == FrameSource::PROBE;
    try {
        config.enable_processor_power = config.enable_processor_power && ThermalSampler().is_available();
    } catch (...) {
        config.enable_processor_power = false;
    }
    return config;
}

ProviderStatus CaptureSession::provider_status() const noexcept { return impl_->providers; }
void CaptureSession::stop() { impl_->stop(); }
void CaptureSession::stop_user_session() noexcept { impl_->stop_frames(); }
void CaptureSession::stop_kernel_session() noexcept { impl_->stop_system(); }
bool CaptureSession::is_running() const noexcept { return impl_->running.load(std::memory_order_acquire); }
bool CaptureSession::user_consumer_failed() const noexcept { return impl_->frames_consumer.has_failed(); }
bool CaptureSession::kernel_consumer_failed() const noexcept { return impl_->system_consumer.has_failed(); }
uint32_t CaptureSession::user_start_error() const noexcept { return impl_->user_error; }
uint32_t CaptureSession::kernel_start_error() const noexcept { return impl_->kernel_error; }
uint32_t CaptureSession::dwm_pid() const noexcept { return impl_->compositor_pid.load(std::memory_order_relaxed); }

bool CaptureSession::is_user_session_active() const noexcept {
    return impl_->user_active.load(std::memory_order_acquire) && !user_consumer_failed();
}

bool CaptureSession::is_kernel_session_active() const noexcept {
    return impl_->kernel_active.load(std::memory_order_acquire) && !kernel_consumer_failed();
}

void CaptureSession::flush_buffers() noexcept {
    impl_->frames_consumer.request_drain();
    impl_->system_consumer.request_drain();
}

void CaptureSession::close_open_episodes(uint64_t until_qpc) noexcept {
    if (!is_kernel_session_active()) return;
    impl_->close_until_ns.store(until_qpc, std::memory_order_release);
    impl_->system_consumer.request_drain();
}

bool CaptureSession::has_open_request() const noexcept {
    return is_kernel_session_active() && impl_->close_until_ns.load(std::memory_order_acquire) != 0;
}

uint64_t CaptureSession::last_processed_qpc() const noexcept {
    const uint64_t frames = impl_->frames_consumer.watermark_ns();
    const uint64_t system = impl_->system_consumer.watermark_ns();
    if (is_user_session_active() && is_kernel_session_active()) return std::min(frames, system);
    return is_user_session_active() ? frames : system;
}

uint32_t CaptureSession::events_lost() const noexcept {
    const BpfPrograms* programs = BpfPrograms::instance();
    if (programs == nullptr) return 0;
    const uint64_t lost = programs->read_counter(STT_CNT_FRAMES_LOST) + programs->read_counter(STT_CNT_SYSTEM_LOST);
    return static_cast<uint32_t>(std::min<uint64_t>(lost, UINT32_MAX));
}

uint64_t CaptureSession::unpaired_evictions() const noexcept {
    const BpfPrograms* programs = BpfPrograms::instance();
    return programs != nullptr ? programs->read_counter(STT_CNT_MAP_FULL) : 0;
}

int CaptureSession::refusal_exit_code() const noexcept {
    return impl_->supervisor ? impl_->supervisor->refusal_exit_code() : 0;
}

void CaptureSession::set_target_name(std::string_view name) { impl_->target_name = name; }
void CaptureSession::set_redaction(bool enabled) { impl_->redact = enabled; }

void CaptureSession::set_target_pid(uint32_t pid) noexcept {
    impl_->target_pid.store(pid, std::memory_order_release);
    if (impl_->supervisor) impl_->supervisor->set_target(pid);
}

} // namespace linux_port
} // namespace stuttometer

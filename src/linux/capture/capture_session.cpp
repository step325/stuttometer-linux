#include "linux/capture/session_impl.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <iostream>

#include "linux/capture/compositor.hpp"
#include "linux/notices.hpp"
#include "stuttometer/ndjson_writer.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr uint64_t EVICTION_INTERVAL_NS = 1'600'000'000;

// 100 ns intervals since 1601: the clock domain of the NDJSON metadata.
uint64_t utc_as_filetime() noexcept {
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    return 116'444'736'000'000'000ULL + static_cast<uint64_t>(now.tv_sec) * 10'000'000ULL +
           static_cast<uint64_t>(now.tv_nsec) / 100ULL;
}

std::string_view notice_text(FrameSource source) noexcept {
    switch (source) {
        case FrameSource::PROBE: break;
        case FrameSource::MANGOHUD_LOG: return log_notice_text();
        case FrameSource::KERNEL: return kernel_notice_text();
    }
    return probe_notice_text();
}

void print_notices(FrameSource source) {
    std::cerr << "warn: [STUTTOMETER] " << notice_text(source) << disclaimer_text();
}

// Returns whether the subsystem runs; if not, says what is missing from the reports and why.
bool attach_or_warn(BpfPrograms& programs, Subsystem subsystem) {
    if (programs.attach(subsystem)) return true;
    std::cerr << "warn: [STUTTOMETER] No " << subsystem_name(subsystem)
              << " events in this capture: " << programs.last_error(subsystem) << "\n";
    return false;
}

} // namespace

CaptureSession::Impl::Impl(FlightRecorder& recorder, TriggerEngine& trigger_engine, const EtwSessionConfig& settings)
    : config(settings), engine(trigger_engine), sink{recorder, writer}, frames(sink, trigger_engine, compositor_pid),
      system(sink) {}

void CaptureSession::Impl::on_frame_event(void* self, const stt_event& event) noexcept {
    auto& impl = *static_cast<Impl*>(self);
    if (event.kind != STT_KIND_PROC_ADDR) return impl.frames.on_event(event);
    if (impl.supervisor) impl.supervisor->on_function_address({event.pid, static_cast<stt_api>(event.c), event.a});
}

// The log is read by the thread that handles the frames ring, so that one thread feeds the translator, and
// before the watermark is published, so that it covers these frames as well.
void CaptureSession::Impl::on_frames_drained(void* self, uint64_t) noexcept {
    auto& impl = *static_cast<Impl*>(self);
    impl.log.poll([](void* context, const stt_event& event) noexcept { static_cast<Impl*>(context)->frames.on_event(event); },
                  self);
    // Swapchains that are gone would fill the table of the pacing statistics.
    const uint64_t now_ns = get_current_qpc();
    if (now_ns < impl.next_eviction_ns_) return;
    impl.next_eviction_ns_ = now_ns + EVICTION_INTERVAL_NS;
    impl.engine.evict_stale_pacing_entries(now_ns, ms_to_qpc_delta(eviction_age_ms::PRESENT_AND_FLIP_TABLE, get_qpc_frequency()));
}

void CaptureSession::Impl::on_system_event(void* self, const stt_event& event) noexcept {
    static_cast<Impl*>(self)->system.on_event(event);
}

void CaptureSession::Impl::on_system_drained(void* self, uint64_t watermark_ns) noexcept {
    auto& impl = *static_cast<Impl*>(self);
    impl.system.flush_episodes(watermark_ns);
    uint64_t until_ns = impl.close_until_ns.load(std::memory_order_acquire);
    if (until_ns == 0 || watermark_ns < until_ns) return;  // not everything up to there has been read
    impl.system.close_episodes(until_ns);
    impl.close_until_ns.compare_exchange_strong(until_ns, 0, std::memory_order_release, std::memory_order_relaxed);
}

bool CaptureSession::Impl::start_frames(BpfPrograms& programs) {
    if (!programs.is_loaded(Subsystem::FRAMES)) {
        user_error = ENOTSUP;
        return false;
    }
    user_error = static_cast<uint32_t>(frames_consumer.start(
        programs.frames_ring_fd(), programs.process_ring_fd(), {on_frame_event, on_frames_drained, this}));
    if (user_error != 0) return false;
    if (selected_frame_source() == FrameSource::KERNEL && !attach_or_warn(programs, Subsystem::PRESENT)) {
        frames_consumer.stop();
        user_error = ENOTSUP;
        return false;
    }
    ProviderStatus& status = providers;
    status.dxgi_enabled = true;
    status.d3d12_enabled = config.enable_d3d12;
    status.audio_enabled = config.enable_audio && attach_or_warn(programs, Subsystem::AUDIO);
    status.kernel_process_enabled = config.enable_kernel_process_events && attach_or_warn(programs, Subsystem::PROCESS);
    status.processor_power_enabled = config.enable_processor_power;
    return true;
}

bool CaptureSession::Impl::start_system(BpfPrograms& programs) {
    kernel_error = static_cast<uint32_t>(
        system_consumer.start(programs.system_ring_fd(), -1, {on_system_event, on_system_drained, this}));
    if (kernel_error != 0) return false;
    ProviderStatus& status = providers;
    status.kernel_dpc_enabled = config.enable_kernel_dpc && attach_or_warn(programs, Subsystem::IRQ);
    status.kernel_disk_enabled = config.enable_kernel_disk && attach_or_warn(programs, Subsystem::BLOCK);
    status.kernel_cswitch_enabled = config.enable_kernel_cswitch && attach_or_warn(programs, Subsystem::SCHED);
    const bool memory = wants_memory() && attach_or_warn(programs, Subsystem::MEMORY);
    status.kernel_pagefault_enabled = config.enable_kernel_pagefault && memory;
    status.kernel_memory_enabled = config.enable_kernel_memory && memory;
    if (status.kernel_dpc_enabled || status.kernel_disk_enabled || status.kernel_cswitch_enabled || memory) return true;
    system_consumer.stop();
    kernel_error = ENOTSUP;
    return false;
}

SessionStartResult CaptureSession::Impl::start() {
    BpfPrograms* programs = BpfPrograms::instance();
    if (programs == nullptr) {
        user_error = kernel_error = EPERM;
        return SessionStartResult::FAILED;
    }
    const FrameSource source = selected_frame_source();
    print_notices(source);
    providers = {};
    // Consumers need the pointer before the first event, the supervisor thread starts last.
    supervisor = std::make_unique<Supervisor>(
        *programs, engine, sink, frames,
        SupervisorOptions{source == FrameSource::MANGOHUD_LOG ? &log : nullptr, config.enable_d3d12,
                          config.enable_kernel_memory, config.enable_processor_power, target_name, redact, source});
    supervisor->set_target(target_pid.load(std::memory_order_acquire));

    const bool wants_system =
        config.enable_kernel_dpc || config.enable_kernel_disk || config.enable_kernel_cswitch || wants_memory();
    const bool frames_active = start_frames(*programs);
    const bool system_active = wants_system && start_system(*programs);
    user_active.store(frames_active, std::memory_order_release);
    kernel_active.store(system_active, std::memory_order_release);
    if (!frames_active) return SessionStartResult::FAILED;  // only frames and audio can start a report
    supervisor->start();
    running.store(true, std::memory_order_release);
    return system_active || !wants_system ? SessionStartResult::SUCCESS : SessionStartResult::DEGRADED_USER_ONLY;
}

void CaptureSession::Impl::stop_frames() noexcept {
    user_active.store(false, std::memory_order_release);
    if (BpfPrograms* programs = BpfPrograms::instance()) {
        programs->detach(Subsystem::PRESENT);
        programs->detach(Subsystem::PROCESS);
        programs->detach(Subsystem::AUDIO);
    }
    frames_consumer.stop();
}

void CaptureSession::Impl::stop_system() noexcept {
    kernel_active.store(false, std::memory_order_release);
    if (BpfPrograms* programs = BpfPrograms::instance()) {
        for (const Subsystem item : {Subsystem::IRQ, Subsystem::BLOCK, Subsystem::SCHED, Subsystem::MEMORY}) {
            programs->detach(item);
        }
    }
    system_consumer.stop();
    system.flush_episodes(UINT64_MAX);
}

void CaptureSession::Impl::stop() noexcept {
    // The probes go first, then the consumers handle what is still queued.
    if (supervisor) supervisor->stop();
    stop_frames();
    stop_system();
    running.store(false, std::memory_order_release);
}

CaptureSession::CaptureSession(FlightRecorder& recorder, TriggerEngine& engine, const EtwSessionConfig& config)
    : impl_(std::make_unique<Impl>(recorder, engine, config)) {}

CaptureSession::~CaptureSession() {
    impl_->stop();
    try {
        set_ndjson_writer(nullptr);
    } catch (...) {
    }
}

void CaptureSession::set_ndjson_writer(NdjsonWriter* writer) {
    NdjsonWriter* previous = impl_->writer.exchange(writer, std::memory_order_acq_rel);
    if (previous != nullptr && previous != writer) previous->set_meta_source(nullptr);
    if (writer == nullptr) return;
    writer->set_meta_source([impl = impl_.get()]() -> NdjsonMetaSnapshot {
        const std::lock_guard<std::mutex> lock(impl->sync_mutex);
        NdjsonMetaSnapshot snapshot;
        snapshot.qpc_freq = get_qpc_frequency();
        snapshot.sync_utc = impl->sync_utc;
        snapshot.sync_qpc = impl->sync_qpc;
        return snapshot;
    });
}

void CaptureSession::prime_sync_time() noexcept {
    const std::lock_guard<std::mutex> lock(impl_->sync_mutex);
    impl_->sync_utc = utc_as_filetime();
    impl_->sync_qpc = get_current_qpc();
}

SessionStartResult CaptureSession::start() {
    if (is_running()) return SessionStartResult::SUCCESS;
    prime_sync_time();
    if (NdjsonWriter* writer = impl_->writer.load(std::memory_order_acquire)) writer->notify_resync();
    refresh_dwm_pid();
    const SessionStartResult result = impl_->start();
    if (result == SessionStartResult::FAILED) impl_->stop();
    return result;
}

void CaptureSession::refresh_dwm_pid() noexcept {
    try {
        impl_->compositor_pid.store(find_compositor_pid(), std::memory_order_relaxed);
    } catch (...) {
        // Out of memory while listing processes: keep the previous value.
    }
}

} // namespace stuttometer::linux_port

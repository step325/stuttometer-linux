#pragma once

// Linux counterpart of EtwSessionManager: same public surface, fed by BPF programs.
// Included at the end of stuttometer/etw_session.hpp; do not include it directly.

#include <cstdint>
#include <memory>
#include <string_view>

#include "stuttometer/linux/frame_source.hpp"

namespace stuttometer::linux_port {

// Switches off what has no source on this system, so that it is not reported as failed.
[[nodiscard]] EtwSessionConfig without_absent_providers(EtwSessionConfig config) noexcept;

class CaptureSession : public AntimalwarePathResolver {
public:
    CaptureSession(FlightRecorder& flight_recorder, TriggerEngine& trigger_engine,
                   const EtwSessionConfig& config = EtwSessionConfig{});
    ~CaptureSession() override;
    CaptureSession(const CaptureSession&) = delete;
    CaptureSession& operator=(const CaptureSession&) = delete;

    // There is no resident scanner to attribute on Linux.
    [[nodiscard]] bool resolve(uint64_t, uint64_t, wchar_t (&)[260]) const noexcept override { return false; }

    [[nodiscard]] ProviderStatus provider_status() const noexcept;

    // Must be called prior to start(). Pointer must remain valid for the session lifetime.
    void set_ndjson_writer(NdjsonWriter* writer);
    void prime_sync_time() noexcept;

    SessionStartResult start();
    void stop();
    void stop_user_session() noexcept;    // frames ring
    void stop_kernel_session() noexcept;  // system ring
    void flush_buffers() noexcept;

    // Before a snapshot up to until_qpc: what is still going on then gets its record too, a little later.
    void close_open_episodes(uint64_t until_qpc) noexcept;
    bool has_open_request() const noexcept;

    // Everything that completed before this time has reached the flight recorder.
    uint64_t last_processed_qpc() const noexcept;

    bool is_running() const noexcept;
    bool is_user_session_active() const noexcept;
    bool is_kernel_session_active() const noexcept;
    bool user_consumer_failed() const noexcept;
    bool kernel_consumer_failed() const noexcept;
    bool consumer_failed() const noexcept { return user_consumer_failed() || kernel_consumer_failed(); }

    // errno style codes, printed by format_etw_start_error().
    [[nodiscard]] uint32_t user_start_error() const noexcept;
    [[nodiscard]] uint32_t kernel_start_error() const noexcept;

    uint32_t events_lost() const noexcept;
    uint32_t buffers_lost() const noexcept { return 0; }
    uint64_t unpaired_evictions() const noexcept;
    uint64_t insertion_failures() const noexcept { return 0; }
    // Windows payload quirk, never happens here.
    [[nodiscard]] uint64_t short_dpc_drops() const noexcept { return 0; }
    [[nodiscard]] uint32_t short_dpc_first_info() const noexcept { return 0; }

    // Cheap when the value does not change: the main loop calls it on every turn.
    void set_target_pid(uint32_t pid) noexcept;
    // Not 0 once the game was refused for its anti-cheat: end the capture with this exit code.
    [[nodiscard]] int refusal_exit_code() const noexcept;
    // Before start(): lets the kernel side announce the game the moment it starts.
    void set_target_name(std::string_view name);
    void set_redaction(bool enabled);  // no process ids in messages; before start()

    // The compositor takes the place of dwm.exe.
    [[nodiscard]] uint32_t dwm_pid() const noexcept;
    void refresh_dwm_pid() noexcept;

    class Impl;

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace stuttometer::linux_port

namespace stuttometer {
using EtwSessionManager = linux_port::CaptureSession;
}

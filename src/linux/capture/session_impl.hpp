#pragma once

// Private state of CaptureSession.

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

#include "linux/capture/present_translator.hpp"
#include "linux/capture/ring_consumer.hpp"
#include "linux/capture/supervisor.hpp"
#include "linux/capture/system_translator.hpp"
#include "linux/mangohud/log_reader.hpp"
#include "stuttometer/etw_session.hpp"

namespace stuttometer::linux_port {

class CaptureSession::Impl {
public:
    Impl(FlightRecorder& recorder, TriggerEngine& trigger_engine, const EtwSessionConfig& settings);

    SessionStartResult start();
    void stop() noexcept;
    void stop_frames() noexcept;
    void stop_system() noexcept;

    const EtwSessionConfig config;
    TriggerEngine& engine;
    std::atomic<NdjsonWriter*> writer{nullptr};
    std::atomic<uint32_t> compositor_pid{0};
    std::atomic<uint32_t> target_pid{0};
    std::string target_name;  // set before start()
    bool redact{false};       // the same
    std::atomic<bool> running{false};
    std::atomic<bool> user_active{false};
    std::atomic<bool> kernel_active{false};
    std::atomic<uint64_t> close_until_ns{0};  // a snapshot up to here is about to be taken; 0: none
    uint32_t user_error{0};  // written by start() only
    uint32_t kernel_error{0};
    ProviderStatus providers{};

    std::mutex sync_mutex;
    uint64_t sync_utc{0};
    uint64_t sync_qpc{0};

    const EventSink sink;
    PresentTranslator frames;
    SystemTranslator system;
    MangoHudLogReader log;  // empty unless the frames come from it
    RingConsumer frames_consumer;
    RingConsumer system_consumer;
    std::unique_ptr<Supervisor> supervisor;

private:
    uint64_t next_eviction_ns_{0};  // frames consumer thread only

    static void on_frame_event(void* self, const stt_event& event) noexcept;
    static void on_frames_drained(void* self, uint64_t watermark_ns) noexcept;
    static void on_system_event(void* self, const stt_event& event) noexcept;
    static void on_system_drained(void* self, uint64_t watermark_ns) noexcept;
    bool wants_memory() const noexcept { return config.enable_kernel_pagefault || config.enable_kernel_memory; }
    bool start_frames(BpfPrograms& programs);
    bool start_system(BpfPrograms& programs);
};

} // namespace stuttometer::linux_port

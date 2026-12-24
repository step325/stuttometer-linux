// Frames-ring events to records and trigger calls. Nearest test: the present cases of
// tests/test_etw_session.cpp, which build Windows EVENT_RECORDs and cannot run here.
#include "translator_fixture.hpp"

using namespace stt_test;

static void test_pacing() {
    Fixture f;
    f.frames.on_event(make_present(1000 * MS));
    f.frames.on_event(make_present(1016 * MS));
    f.frames.on_event(make_present(1010 * MS));  // late delivery must not move the baseline back
    f.frames.on_event(make_present(1032 * MS));
    f.frames.on_event(make_present(5000 * MS));  // longer than the pause ceiling: a new start
    const auto seen = f.records(EventCategory::DXGI);
    STUTTO_ASSERT(seen.size() == 5);
    STUTTO_ASSERT(seen[0].duration_us == 1000);   // first frame: the call itself
    STUTTO_ASSERT(seen[1].duration_us == 1000);   // 1010, out of order
    STUTTO_ASSERT(seen[2].duration_us == 16000);  // 1016
    STUTTO_ASSERT(seen[3].duration_us == 16000);  // 1032 against 1016
    STUTTO_ASSERT(seen[4].duration_us == 1000);
    for (const auto& record : seen) {
        STUTTO_ASSERT(record.event_id == 43 && record.opcode == 2 && record.auxiliary_data == 0);
        STUTTO_ASSERT(record.pid == GAME && record.tid == RENDER_TID && record.cpu_index == 3 && record.flags == 0);
        STUTTO_ASSERT(record.payload.dxgi_present.sync_interval == 0xFFFFFFFFU);  // unknown, not zero
    }
    STUTTO_ASSERT(f.frames.present_count().load() == 5);
}

static void test_failed_presents() {
    Fixture f;
    const auto kept = [&f](stt_api api, int64_t result) {
        const uint64_t before = f.frames.present_count().load();
        static uint64_t now = 1000 * MS;
        f.frames.on_event(make_present(now += 3000 * MS, api, result));  // apart: no API election
        return f.frames.present_count().load() == before + 1;
    };
    STUTTO_ASSERT(kept(STT_API_VK_PRESENT, 0));
    STUTTO_ASSERT(kept(STT_API_VK_PRESENT, 1000001003));    // VK_SUBOPTIMAL_KHR
    STUTTO_ASSERT(!kept(STT_API_VK_PRESENT, -1000001004));  // VK_ERROR_OUT_OF_DATE_KHR
    STUTTO_ASSERT(kept(STT_API_EGL_SWAP, 1));
    STUTTO_ASSERT(!kept(STT_API_EGL_SWAP, 0));
    STUTTO_ASSERT(kept(STT_API_GLX_SWAP, 0));  // returns void
}

static void test_one_api_per_process() {
    Fixture f;
    const auto counted = [&f](uint64_t ms, stt_api api) {
        const uint64_t before = f.frames.present_count().load();
        f.frames.on_event(make_present(ms * MS, api, 1));
        return f.frames.present_count().load() == before + 1;
    };
    STUTTO_ASSERT(counted(1000, STT_API_GLX_SWAP));
    STUTTO_ASSERT(!counted(1001, STT_API_EGL_SWAP));
    STUTTO_ASSERT(counted(1002, STT_API_VK_PRESENT));  // Zink: the real present takes over
    STUTTO_ASSERT(!counted(1016, STT_API_GLX_SWAP));
    STUTTO_ASSERT(counted(1018, STT_API_VK_PRESENT));
    STUTTO_ASSERT(counted(4000, STT_API_GLX_SWAP));    // Vulkan went silent
}

static void test_swapchains_are_separate() {
    Fixture f;
    for (uint64_t i = 0; i < 4; ++i) {
        f.frames.on_event(make_present((1000 + 16 * i) * MS, STT_API_VK_PRESENT, 0, 0xA));
        f.frames.on_event(make_present((1003 + 16 * i) * MS, STT_API_VK_PRESENT, 0, 0xB));
    }
    const auto seen = f.records(EventCategory::DXGI);
    STUTTO_ASSERT(seen.size() == 8);
    for (size_t i = 2; i < seen.size(); ++i) STUTTO_ASSERT(seen[i].duration_us == 16000);
}

// The engine times its post window with the real clock, whatever the event timestamps say.
static uint64_t after_post_window() {
    return get_current_qpc() + 1000 * MS;
}

static bool stall_triggers(Fixture& f, uint32_t pid) {
    uint64_t now = 1000 * MS;
    for (int i = 0; i < 90; ++i) {
        stt_event event = make_present(now += 16 * MS);
        event.pid = pid;
        f.frames.on_event(event);
    }
    stt_event late = make_present(now + 100 * MS);
    late.pid = pid;
    f.frames.on_event(late);
    TriggerInfo info;
    uint64_t from = 0, to = 0;
    const bool fired = f.engine.poll_state(after_post_window(), info, from, to);
    if (fired) STUTTO_ASSERT(info.trigger_timestamp_qpc == now + 100 * MS && info.target_tid == RENDER_TID);
    return fired;
}

static void test_triggers() {
    Fixture target;
    STUTTO_ASSERT(stall_triggers(target, GAME));
    Fixture other;
    STUTTO_ASSERT(!stall_triggers(other, GAME + 1));

    // Without a target the idle compositor is no stutter, any other process is.
    Fixture everything(0);
    everything.compositor.store(GAME);
    STUTTO_ASSERT(!stall_triggers(everything, GAME));
    Fixture everything_else(0);
    everything_else.compositor.store(GAME + 1);
    STUTTO_ASSERT(stall_triggers(everything_else, GAME));
}

static void test_pipelines_and_audio() {
    Fixture f;
    stt_event event = make_event(STT_KIND_PIPELINE, 2000 * MS, 60 * MS);
    event.c = STT_API_VK_GRAPHICS_PIPELINE;
    f.frames.on_event(event);
    event.c = STT_API_VK_COMPUTE_PIPELINE;
    event.ts_ns += 20'000 * MS;
    event.dur_ns = 20'000 * MS;
    f.frames.on_event(event);
    const auto pipelines = f.records(EventCategory::D3D12_PSO_CREATE);
    STUTTO_ASSERT(pipelines.size() == 2);
    STUTTO_ASSERT(pipelines[0].event_id == 64 && pipelines[0].flags == EventFlags::D3D12_GRAPHICS_PSO);
    STUTTO_ASSERT(pipelines[0].duration_us == 60'000);
    STUTTO_ASSERT(pipelines[1].event_id == 158 && pipelines[1].flags == EventFlags::D3D12_COMPUTE_PSO);
    STUTTO_ASSERT(pipelines[1].duration_us == KERNEL_SINGLE_EVENT_CAP_US);

    stt_event xrun = make_event(STT_KIND_AUDIO_XRUN, 3000 * MS, 0);
    xrun.pid = 999;  // the sound server
    f.frames.on_event(xrun);
    const auto audio = f.records(EventCategory::AUDIO);
    STUTTO_ASSERT(audio.size() == 1 && audio[0].event_id == 48 && audio[0].auxiliary_data == 48);
    STUTTO_ASSERT(audio[0].flags == EventFlags::AUDIO_BUFFER_UNDERRUN && audio[0].payload.audio.glitch_count == 1);
    TriggerInfo info;
    uint64_t from = 0, to = 0;
    STUTTO_ASSERT(f.engine.poll_state(after_post_window(), info, from, to) && info.source == TriggerSource::AUDIO_GLITCH);
}

static void test_process_lifecycle() {
    Fixture f(0);
    TriggerConfig config = make_trigger_config(0);
    config.target_process_name = "game.exe";
    TriggerEngine waiting(config, 1'000'000'000ULL);
    PresentTranslator frames(f.sink, waiting, f.compositor);
    stt_event event = make_event(STT_KIND_PROC_EXEC, 1000 * MS, 0);
    std::memcpy(event.name, "wine64-preloade", 16);
    frames.on_event(event);
    STUTTO_ASSERT(waiting.active_target_pid() == 0);
    event.kind = STT_KIND_PROC_RENAME;  // Wine sets the name after exec
    std::memcpy(event.name, "game.exe\0junk!!", 16);
    frames.on_event(event);
    STUTTO_ASSERT(waiting.active_target_pid() == GAME);
    event.kind = STT_KIND_PROC_EXIT;
    frames.on_event(event);
    STUTTO_ASSERT(waiting.active_target_pid() == 0);
    STUTTO_ASSERT(f.records(EventCategory::PROCESS).empty());  // NDJSON only
}

int main() {
    std::cout << "=== Stuttometer Linux present translator tests ===\n";
    try {
        test_pacing();
        test_failed_presents();
        test_one_api_per_process();
        test_swapchains_are_separate();
        test_triggers();
        test_pipelines_and_audio();
        test_process_lifecycle();
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}

#include "linux/launcher/capture_texts.hpp"

namespace stuttometer::launcher {

CaptureText text_of(CaptureState state) noexcept {
    switch (state) {
        case CaptureState::RUNNING: return {text::STATE_RUNNING, text::STATE_RUNNING_DETAIL};
        case CaptureState::STOPPING: return {text::STATE_STOPPING, text::STATE_STOPPING_DETAIL};
        case CaptureState::IDLE:
        case CaptureState::STARTING:
        case CaptureState::ENDED: break;
    }
    return {text::STATE_STARTING, text::STATE_STARTING_DETAIL};
}

CaptureText text_of(CaptureEnd end) noexcept {
    switch (end) {
        case CaptureEnd::NORMAL: return {text::END_NORMAL, text::END_NORMAL_DETAIL};
        case CaptureEnd::BAD_OPTIONS: return {text::END_OPTIONS, text::END_OPTIONS_DETAIL};
        case CaptureEnd::SYSTEM_PROBLEM: return {text::END_SYSTEM, text::END_SYSTEM_DETAIL};
        case CaptureEnd::ANTI_CHEAT: return {text::END_ANTI_CHEAT, text::END_ANTI_CHEAT_DETAIL};
        case CaptureEnd::UNDETERMINED: return {text::END_UNDETERMINED, text::END_UNDETERMINED_DETAIL};
        case CaptureEnd::DISMISSED: return {text::END_DISMISSED, text::END_USE_TERMINAL};
        case CaptureEnd::NOT_AUTHORIZED: return {text::END_NOT_AUTHORIZED, text::END_USE_TERMINAL};
        case CaptureEnd::STARTER_MISSING: return {text::END_STARTER_MISSING, text::END_USE_TERMINAL};
        case CaptureEnd::INTERRUPTED: return {text::END_INTERRUPTED, text::END_INTERRUPTED_DETAIL};
        case CaptureEnd::FAILED: break;
    }
    return {text::END_FAILED, text::END_FAILED_DETAIL};
}

const char* text_of(CommandRefusal refusal) noexcept {
    switch (refusal) {
        case CommandRefusal::DISCLAIMER_NOT_ACCEPTED: return text::REFUSED_DISCLAIMER;
        case CommandRefusal::PROBE_NOT_ALLOWED: return text::REFUSED_PROBE;
        case CommandRefusal::BAD_PROCESS_NAME: return text::REFUSED_NAME;
        case CommandRefusal::BAD_REFRESH_RATE: return text::REFUSED_RATE;
        case CommandRefusal::BAD_REPORT_FOLDER: return text::REFUSED_FOLDER;
        case CommandRefusal::NONE:
        case CommandRefusal::VERDICT_MISSING: break;
    }
    return text::REFUSED_VERDICT;
}

bool can_use_terminal(CaptureEnd end) noexcept {
    return end == CaptureEnd::DISMISSED || end == CaptureEnd::NOT_AUTHORIZED || end == CaptureEnd::STARTER_MISSING;
}

} // namespace stuttometer::launcher

#pragma once

// The texts of a capture: why it did not start, how it goes, how it ended, and its stutters. Use strings.hpp.

namespace stuttometer::launcher::text {

// Why a capture did not start
inline constexpr char REFUSED_DISCLAIMER[] = "Accept the disclaimer first.";
inline constexpr char REFUSED_VERDICT[] = "This game has not been checked yet.";
inline constexpr char REFUSED_PROBE[] = "The probe is blocked for this game.";
inline constexpr char REFUSED_NAME[] = "Enter the name of the game program without a folder, for example Game.exe.";
inline constexpr char REFUSED_RATE[] = "Enter a refresh rate between 20 and 1000 Hz.";
inline constexpr char REFUSED_PROGRAM[] =
    "The stuttometer program is gone, or other users can now change it or a folder above it. It must not start as root.";
inline constexpr char REFUSED_FOLDER[] = "Reports cannot be saved in this folder. Choose another one.";
inline constexpr char REFUSED_LOG_FOLDER[] = "MangoHud needs the folder ~/stuttometer-logs, which could not be created. Check your home folder.";

// State
inline constexpr char CAPTURE_WITH_PROBE[] = "%1, with the probe";
inline constexpr char CAPTURE_WITH_KERNEL[] = "%1, from the kernel";
inline constexpr char CAPTURE_WITH_MANGOHUD[] = "%1, with MangoHud";
inline constexpr char STATE_STARTING[] = "Waiting for your password";
inline constexpr char STATE_STARTING_DETAIL[] = "Your system asks for it. This window never sees the password.";
inline constexpr char STATE_RUNNING[] = "Capture running";
inline constexpr char STATE_RUNNING_DETAIL[] = "Play as usual. If the game is not running, start it now.";
inline constexpr char STATE_RUNNING_PROCESS_DETAIL[] = "Play as usual. If you close the game, this capture cannot follow it when it starts again.";
inline constexpr char STATE_TARGET_ENDED[] = "The game has closed. Stop this capture, and start a new one when the game runs again.";
inline constexpr char STATE_STOPPING[] = "Stopping the capture";
inline constexpr char STATE_STOPPING_DETAIL[] = "The last report is saved first.";
inline constexpr char STATE_STOP_SLOW[] = "This takes longer than usual. You can wait, or force it to stop and maybe lose the last report.";
inline constexpr char STOP_CAPTURE[] = "Stop capture";
inline constexpr char FORCE_STOP[] = "Force stop";

// End: title and what to do
inline constexpr char END_NORMAL[] = "Capture stopped";
inline constexpr char END_NORMAL_DETAIL[] = "Each stutter has its own report in the report folder.";
inline constexpr char END_FAILED[] = "The capture stopped because of an error";
inline constexpr char END_FAILED_DETAIL[] = "The program messages below say why.";
inline constexpr char END_OPTIONS[] = "The capture did not start: an option was refused";
inline constexpr char END_OPTIONS_DETAIL[] = "The program messages below say which one.";
inline constexpr char END_SYSTEM[] = "The capture did not start: your system lacks something";
inline constexpr char END_SYSTEM_DETAIL[] = "The program messages below say what.";
inline constexpr char END_ANTI_CHEAT[] = "Capture stopped: this game has an anti-cheat";
inline constexpr char END_ANTI_CHEAT_DETAIL[] =
    "No probe is left in the game. From now on the probe is blocked for this game. You can capture without it.";
inline constexpr char END_UNDETERMINED[] = "Capture stopped: this game could not be checked";
inline constexpr char END_UNDETERMINED_DETAIL[] =
    "It may have an anti-cheat. No probe is left in the game, and from now on the probe is blocked. "
    "You can capture without it.";
inline constexpr char END_DISMISSED[] = "The capture did not start: the password window was closed";
inline constexpr char END_NOT_AUTHORIZED[] = "The capture did not start: your system refused permission";
inline constexpr char END_STARTER_MISSING[] = "The capture did not start: pkexec is not installed";
inline constexpr char END_USE_TERMINAL[] = "Go back to try again, or run the command below in a terminal.";
inline constexpr char END_INTERRUPTED[] = "The capture was interrupted";
inline constexpr char END_INTERRUPTED_DETAIL[] = "The program was closed before it could finish. No probe is left in the game.";
inline constexpr char COPY_COMMAND[] = "Copy command";

// Stutters
inline constexpr char NO_STUTTERS[] = "No stutters so far";
inline constexpr char NO_STUTTERS_AT_END[] = "No stutters in this capture";
inline constexpr char NO_FRAMES[] = "Frames of the game are missing: read the messages below";
inline constexpr char NO_GAME_AT_END[] = "The game was not seen in this capture";
inline constexpr char NO_FRAMES_AT_END[] = "No stutters recorded, but frames may be missing";
inline constexpr char LEADING_CAUSE[] = "%1: %2 of %3 stutters";
inline constexpr char TRACE_NAME[] = "Stutters over time, one line for each cause";
inline constexpr char SPIKE_TIP[] = "%1: the frame took %2";
inline constexpr char COLUMN_TIME[] = "Time";
inline constexpr char COLUMN_DURATION[] = "Frame took";
inline constexpr char COLUMN_USUAL[] = "Usually";
inline constexpr char COLUMN_CAUSE[] = "Most likely cause";
inline constexpr char COLUMN_COUNT[] = "Stutters";
inline constexpr char COLUMN_LONGEST[] = "Longest";
inline constexpr char OPEN_FOLDER[] = "Open report folder";
inline constexpr char SHOW_MESSAGES[] = "Show program messages";

// Causes, by the identifiers of the reports
inline constexpr char CAUSE_INTERRUPTS[] = "Device or driver interrupts";
inline constexpr char CAUSE_DISK[] = "Slow disk";
inline constexpr char CAUSE_CPU[] = "Another program used the processor";
inline constexpr char CAUSE_GPU[] = "Graphics card, by exclusion";
inline constexpr char CAUSE_PAGE_FAULT[] = "Game data read back from disk";
inline constexpr char CAUSE_THERMAL[] = "Processor slowed down by heat";
inline constexpr char CAUSE_SHADER[] = "Shader compilation";
inline constexpr char CAUSE_ALLOCATION[] = "Game asked for a lot of memory";
inline constexpr char CAUSE_SWAP[] = "Low memory, game moved to swap";
inline constexpr char CAUSE_RECLAIM[] = "Low memory, system freed some";
inline constexpr char CAUSE_JUDDER[] = "Uneven frames, no single cause";
inline constexpr char CAUSE_HARDWARE[] = "Hardware or firmware, by exclusion";
inline constexpr char CAUSE_UNKNOWN[] = "Cause not found";
inline constexpr char CAUSE_OTHERS[] = "Other causes";

} // namespace stuttometer::launcher::text

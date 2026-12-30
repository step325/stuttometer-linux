#pragma once

// Every text the launcher shows: this file up to the start of a capture, strings_capture.hpp from there on.
// ASCII only, and no em dashes. What a probe is, is explained once: in the disclaimer.

#include <QString>

#include "linux/launcher/strings_capture.hpp"

namespace stuttometer::launcher {

inline QString say(const char* text) { return QString::fromUtf8(text); }

namespace text {

inline constexpr char WINDOW_TITLE[] = "Stuttometer";
inline constexpr char NOT_AS_ROOT[] =
    "stuttometer-launcher does not run as root. Start it as your own user: it asks for the password only when a capture starts.";

// Disclaimer
inline constexpr char DISCLAIMER_TITLE[] = "A capture could get your game account banned";
inline constexpr char DISCLAIMER_DETAIL[] = "This is about games with an anti-cheat. Read it before your first capture.";
inline constexpr char DISCLAIMER_LOADING[] = "Reading the disclaimer...";
inline constexpr char CANNOT_START[] = "Stuttometer cannot start a capture";
inline constexpr char PROGRAM_MISSING[] =
    "The stuttometer program is not in the folder of this launcher, or other users can change it, its folder or a folder above. "
    "It starts as root, so this is not accepted. Put both programs where only you can change them.";
inline constexpr char DISCLAIMER_MISSING[] =
    "The disclaimer could not be read from the stuttometer program in the folder of this launcher. "
    "Install or build Stuttometer again, then reopen this window.";
inline constexpr char RISK_PROBE_TITLE[] = "The probe";
inline constexpr char RISK_PROBE[] =
    "To see when each frame is ready, Stuttometer can place a probe: it changes one byte of the graphics driver's code inside the "
    "running game, and changes it back at the end. An anti-cheat could notice. How each one reacts is not known.";
inline constexpr char RISK_CHECK_TITLE[] = "The check";
inline constexpr char RISK_CHECK[] =
    "Stuttometer blocks the probe when it recognizes an anti-cheat, and when it cannot check a game. "
    "It does not know every anti-cheat: \"not recognized\" does not mean \"not there\".";
inline constexpr char RISK_MANGOHUD_TITLE[] = "Without the probe";
inline constexpr char RISK_MANGOHUD[] =
    "Those games can still be captured without the probe: from the kernel, with an NVIDIA card, or with MangoHud, which is itself loaded "
    "into the game. Nobody can promise that an anti-cheat accepts either. Stuttometer hides nothing from an anti-cheat.";
inline constexpr char RISK_YOURS_TITLE[] = "Your part";
inline constexpr char DISCLAIMER_CHECKBOX[] = "I have read this. I use Stuttometer with my own games and accounts, at my own risk.";
inline constexpr char DISCLAIMER_ACCEPT[] = "Accept and choose a game";
inline constexpr char BACK_TO_GAMES[] = "Back to the games";
inline constexpr char DISCLAIMER_SHOW[] = "Read the risks again";

// List of games
inline constexpr char GAMES_TITLE[] = "Which game stutters?";
inline constexpr char GAMES_CHOOSE[] = "Choose a game from the list";
inline constexpr char GAMES_CHOOSE_DETAIL[] =
    "Stuttometer watches the game while you play. When a frame comes late, it notes how long the frame took and what most likely held it up.";
inline constexpr char GAMES_EMPTY[] = "No Steam games found";
inline constexpr char GAMES_EMPTY_DETAIL[] =
    "Choose the folder where the game is installed. Or start the game first, then pick it from the running programs.";
inline constexpr char OTHER_FOLDER[] = "Choose a game folder...";
inline constexpr char OTHER_PROCESS[] = "Pick a running game...";
inline constexpr char PROCESS_TITLE[] = "Which program is the game?";
inline constexpr char PROCESS_FILTER[] = "Type part of the name";
inline constexpr char PROCESS_NO_MATCH[] = "No running program has this in its name.";
inline constexpr char PROCESS_CHOOSE[] = "Use this program";
inline constexpr char CANCEL[] = "Cancel";
inline constexpr char PROCESS_ENTRY[] = "%1 (process %2)";

// Verdict: short for the list, long for the page. %1 is the game, %2 the anti-cheat.
inline constexpr char SHORT_PENDING[] = "Checking...";
inline constexpr char SHORT_NONE[] = "No anti-cheat recognized";
inline constexpr char SHORT_ANTI_CHEAT[] = "Has an anti-cheat";
inline constexpr char SHORT_UNDETERMINED[] = "Could not be checked";
inline constexpr char VERDICT_PENDING[] = "Checking %1 for an anti-cheat";
inline constexpr char VERDICT_PENDING_DETAIL[] = "You can start a capture when the check has finished.";
inline constexpr char VERDICT_NONE[] = "No anti-cheat recognized in %1";
inline constexpr char VERDICT_NONE_DETAIL[] =
    "You can use the probe. But \"not recognized\" does not mean \"not there\": if you know that this game has an anti-cheat, "
    "choose one of the other two ways.";
inline constexpr char VERDICT_ANTI_CHEAT[] = "%1 has an anti-cheat: %2";
inline constexpr char VERDICT_ANTI_CHEAT_UNNAMED[] = "%1 has an anti-cheat";
inline constexpr char VERDICT_ANTI_CHEAT_DETAIL[] =
    "The probe is blocked, because it could get your account banned. You can capture without it.";
inline constexpr char VERDICT_UNDETERMINED[] = "%1 could not be checked";
inline constexpr char VERDICT_UNDETERMINED_DETAIL[] =
    "It may have an anti-cheat, so the probe is blocked. You can capture without it.";
inline constexpr char VERDICT_NO_ANSWER[] = "The stuttometer program gave no valid answer about this game.";
inline constexpr char VERDICT_FROM_CAPTURE[] = "This came up in a capture, which was stopped.";

// Mode
inline constexpr char MODE_TITLE[] = "Capture with";
inline constexpr char MODE_PROBE[] = "The probe";
inline constexpr char MODE_PROBE_DETAIL[] = "Finds every cause, shader compilation included.";
inline constexpr char MODE_PROBE_BLOCKED[] = "Blocked for this game.";
inline constexpr char MODE_PROBE_WAITING[] = "Blocked until the check has finished.";
inline constexpr char MODE_KERNEL[] = "The kernel, without the probe";
inline constexpr char MODE_KERNEL_DETAIL[] = "New. Nothing is placed in the game. Cannot see shader compilation.";
inline constexpr char MODE_KERNEL_MISSING[] = "Needs the NVIDIA driver, which is not in use here.";
inline constexpr char MODE_MANGOHUD[] = "MangoHud, without the probe";
inline constexpr char MODE_MANGOHUD_DETAIL[] = "Stuttometer does not touch the game, and cannot see shader compilation.";
inline constexpr char MANGOHUD_STEP_1[] = "1. In Steam, open the Properties of the game and paste this line into Launch Options:";
inline constexpr char MANGOHUD_STEP_2[] = "2. Start the capture here, then start the game from Steam.";
inline constexpr char MANGOHUD_NOTE[] =
    "MangoHud is loaded into the game: nobody can promise that an anti-cheat accepts it. It writes its log to ~/stuttometer-logs.";
inline constexpr char COPY_LINE[] = "Copy line";
inline constexpr char COPIED[] = "Copied";

// Options
inline constexpr char PROCESS_NAME[] = "Game program";
inline constexpr char PROCESS_NAME_DETAIL[] = "A guess from the files of the game. Correct it if the capture keeps waiting for the game.";
inline constexpr char REFRESH_RATE[] = "Refresh rate";
inline constexpr char REFRESH_AUTOMATIC[] = "Automatic";
inline constexpr char REFRESH_DETAIL[] = "Of the screen the game is on. Automatic takes your fastest screen.";
inline constexpr char REPORT_FOLDER[] = "Report folder";
inline constexpr char CHANGE_FOLDER[] = "Change...";
inline constexpr char REDACT[] = "Prepare reports for sharing";
inline constexpr char REDACT_DETAIL[] = "Leaves out folders, your user name and process numbers.";
inline constexpr char START_CAPTURE[] = "Start capture";
inline constexpr char START_HINT[] = "Your system will ask for your password. If you can, start the capture before the game.";

} // namespace text

} // namespace stuttometer::launcher

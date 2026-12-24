#pragma once

// Guesses which program of a game folder is the game, to propose it for --target-process.

#include <QString>
#include <QStringList>

namespace stuttometer::launcher {

// Best guess first, at most ten. The search is limited in depth, number and time: it runs in the
// thread of the window.
QStringList propose_program_names(const QString& game_folder, const QString& game_name);

} // namespace stuttometer::launcher

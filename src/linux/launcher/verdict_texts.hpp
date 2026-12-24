#pragma once

// What is known about the anti-cheat of a game, in words and as a sign.

#include <QString>

#include "linux/launcher/game_verdict.hpp"
#include "linux/launcher/sign_band.hpp"

namespace stuttometer::launcher {

Sign sign_of(const GameVerdict& verdict) noexcept;
QString short_verdict(const GameVerdict& verdict);  // for a line of the list
// A block always comes with the program's own message, which says what was found and where.
void show_verdict(SignBand& band, const QString& game_name, const GameVerdict& verdict);

} // namespace stuttometer::launcher

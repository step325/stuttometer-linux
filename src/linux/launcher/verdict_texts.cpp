#include "linux/launcher/verdict_texts.hpp"

#include "linux/launcher/files.hpp"
#include "linux/launcher/strings.hpp"

namespace stuttometer::launcher {

namespace {

constexpr qsizetype MAX_NAME = 100;

QString program_message(const GameVerdict& verdict) {
    if (verdict.is_from_capture()) return say(text::VERDICT_FROM_CAPTURE);
    if (!verdict.message().isEmpty()) return verdict.message();
    return verdict.findings().isEmpty() ? say(text::VERDICT_NO_ANSWER) : verdict.findings();
}

} // namespace

Sign sign_of(const GameVerdict& verdict) noexcept {
    switch (verdict.state()) {
        case VerdictState::PENDING: return Sign::WAITING;
        case VerdictState::NONE_RECOGNIZED: return Sign::OPEN;
        case VerdictState::ANTI_CHEAT: return Sign::STOP;
        case VerdictState::UNDETERMINED: break;
    }
    return Sign::DOUBT;
}

QString short_verdict(const GameVerdict& verdict) {
    switch (verdict.state()) {
        case VerdictState::PENDING: return say(text::SHORT_PENDING);
        case VerdictState::NONE_RECOGNIZED: return say(text::SHORT_NONE);
        case VerdictState::ANTI_CHEAT: return say(text::SHORT_ANTI_CHEAT);
        case VerdictState::UNDETERMINED: break;
    }
    return say(text::SHORT_UNDETERMINED);
}

void show_verdict(SignBand& band, const QString& game_name, const GameVerdict& verdict) {
    const QString name = clean_line(game_name, MAX_NAME);
    const Sign sign = sign_of(verdict);
    switch (verdict.state()) {
        case VerdictState::PENDING:
            band.show_sign(sign, say(text::VERDICT_PENDING).arg(name), say(text::VERDICT_PENDING_DETAIL));
            return;
        case VerdictState::NONE_RECOGNIZED:
            band.show_sign(sign, say(text::VERDICT_NONE).arg(name), say(text::VERDICT_NONE_DETAIL));
            return;
        case VerdictState::ANTI_CHEAT: {
            const QString title = verdict.anti_cheats().isEmpty() ? say(text::VERDICT_ANTI_CHEAT_UNNAMED).arg(name)
                                                                  : say(text::VERDICT_ANTI_CHEAT).arg(name, verdict.anti_cheats());
            band.show_sign(sign, title, say(text::VERDICT_ANTI_CHEAT_DETAIL), program_message(verdict));
            return;
        }
        case VerdictState::UNDETERMINED: break;
    }
    band.show_sign(sign, say(text::VERDICT_UNDETERMINED).arg(name), say(text::VERDICT_UNDETERMINED_DETAIL), program_message(verdict));
}

} // namespace stuttometer::launcher

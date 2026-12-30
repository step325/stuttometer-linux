#include "linux/launcher/capture_command.hpp"

#include <algorithm>

#include <QDir>

namespace stuttometer::launcher {

namespace {

constexpr qsizetype MAX_NAME_BYTES = 255;   // of a file name
constexpr qsizetype MAX_PATH_BYTES = 4000;  // below PATH_MAX, with room for the names of the reports
constexpr double MIN_REFRESH_HZ = 20, MAX_REFRESH_HZ = 1000;  // as --refresh-hz

bool has_control_characters(const QString& text) {
    return std::any_of(text.begin(), text.end(), [](QChar c) {
        return c.category() == QChar::Other_Control || c.category() == QChar::Separator_Line ||
               c.category() == QChar::Separator_Paragraph;
    });
}

bool is_process_name(const QString& name) {
    return !name.trimmed().isEmpty() && name.toUtf8().size() <= MAX_NAME_BYTES && !name.contains('/') && !has_control_characters(name);
}

bool is_report_folder(const QString& path) {
    return QDir::isAbsolutePath(path) && path.toUtf8().size() <= MAX_PATH_BYTES && !has_control_characters(path);
}

bool is_refresh_rate(double hz) { return hz >= MIN_REFRESH_HZ && hz <= MAX_REFRESH_HZ; }  // false for NaN

QString frame_source_option(FrameMode mode) {
    switch (mode) {
        case FrameMode::PROBE: return QStringLiteral("--frame-source=probe");
        case FrameMode::KERNEL: return QStringLiteral("--frame-source=kernel");
        case FrameMode::MANGOHUD: break;
    }
    return QStringLiteral("--frame-source=mangohud");
}

CommandRefusal find_refusal(const CaptureRequest& request) {
    if (!request.disclaimer_accepted) return CommandRefusal::DISCLAIMER_NOT_ACCEPTED;
    if (request.mode == FrameMode::PROBE) {
        if (request.verdict.state() == VerdictState::PENDING) return CommandRefusal::VERDICT_MISSING;
        if (request.verdict.target() != request.target) return CommandRefusal::VERDICT_MISSING;
        if (!request.verdict.allows_probe()) return CommandRefusal::PROBE_NOT_ALLOWED;
    }
    if (request.target.pid <= 0 && !is_process_name(request.process_name)) return CommandRefusal::BAD_PROCESS_NAME;
    if (request.refresh_hz && !is_refresh_rate(*request.refresh_hz)) return CommandRefusal::BAD_REFRESH_RATE;
    return is_report_folder(request.report_folder) ? CommandRefusal::NONE : CommandRefusal::BAD_REPORT_FOLDER;
}

// Fish reads \' and \\ also inside single quotes, a POSIX shell does not. So these two characters always stand outside,
// where both read them alike, and everything else inside.
QString quote_for_shell(const QString& word) {
    QString quoted;
    bool is_inside = false;
    const auto set_inside = [&](bool inside) {
        if (is_inside != inside) quoted += '\'';
        is_inside = inside;
    };
    for (const QChar c : word) {
        const bool is_special = c == '\'' || c == '\\';
        set_inside(!is_special);
        if (is_special) quoted += '\\';
        quoted += c;
    }
    set_inside(false);
    return word.isEmpty() ? QStringLiteral("''") : quoted;
}

} // namespace

CaptureCommand build_capture_command(const CaptureRequest& request) {
    CaptureCommand command{.refusal = find_refusal(request), .arguments = {}};
    if (command.refusal != CommandRefusal::NONE) return command;
    // "--option=value" in one argument: a value that begins with "-" cannot become an option.
    command.arguments += request.target.pid > 0 ? "--target-pid=" + QString::number(request.target.pid)
                                                : "--target-process=" + request.process_name;
    command.arguments += frame_source_option(request.mode);
    command.arguments += "--output-dir=" + request.report_folder;
    if (request.refresh_hz) command.arguments += "--refresh-hz=" + QString::number(*request.refresh_hz, 'f', 2);
    if (request.redact) command.arguments += "--redact";
    return command;
}

QString as_terminal_line(const QString& program, const QStringList& arguments) {
    QStringList words{QStringLiteral("sudo"), quote_for_shell(program)};
    for (const QString& argument : arguments) words += quote_for_shell(argument);
    return words.join(' ');
}

} // namespace stuttometer::launcher

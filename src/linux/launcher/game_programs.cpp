#include "linux/launcher/game_programs.hpp"

#include <algorithm>
#include <tuple>
#include <vector>

#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include "linux/launcher/files.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int MAX_DEPTH = 6;
constexpr int MAX_ENTRIES = 20'000;
constexpr qint64 MAX_MILLISECONDS = 400;
constexpr qsizetype MAX_NAMES = 10;

struct Candidate {
    QString name;
    bool is_second_choice{false};
    bool is_unreal_game{false};  // the program that draws; the one beside it only starts it
    bool resembles_game{false};
    int depth{0};
    qint64 size{0};
};

QRegularExpression pattern(const char* text) {
    return QRegularExpression(QLatin1String(text), QRegularExpression::CaseInsensitiveOption);
}

bool is_helper(const QString& name) {
    static const QRegularExpression HELPERS = pattern(
        "crash|^unins|redist|^dxsetup|^dotnet|setup|install|webengine|cefprocess|subprocess|createdump|ffmpeg|^7z|report(er|client)");
    return name.contains(HELPERS);
}

// Never the game, even when the game is called Crash or Setup something.
bool is_surely_helper(const QString& name) {
    static const QRegularExpression HELPERS = pattern(
        "crash_?-?(report|handler|pad|sender|dump|client)|^unins|redist|^dxsetup|^dotnet|^setup\\.|^install(er)?\\.|webengine|cefprocess|"
        "subprocess|createdump|ffmpeg|^7z|report(er|client)");
    return name.contains(HELPERS);
}

// Steam marks many data files as executable: names decide first, since opening each one takes too long.
bool is_program(const QFileInfo& file) {
    const QString suffix = file.suffix().toLower();
    if (suffix == "exe") return true;
    const bool may_be_native = suffix.isEmpty() || suffix == "x86_64" || suffix == "x86" || suffix == "bin";
    if (!may_be_native || !file.isExecutable()) return false;
    QFile content(file.filePath());
    return content.open(QIODevice::ReadOnly) && content.read(4) == QByteArray("\x7f" "ELF");
}

QString letters_only(const QString& text) {
    QString result;
    for (const QChar c : text) {
        if (c.isLetterOrNumber()) result += c.toLower();
    }
    return result;
}

Candidate describe(const QFileInfo& file, int depth, const QString& game_name) {
    Candidate item{.name = file.fileName(), .depth = depth, .size = file.size()};
    static const QRegularExpression SECOND_CHOICE = pattern("launcher|server|config|editor|tool|bench|util|service|diagnos|compiler");
    item.is_second_choice = item.name.contains(SECOND_CHOICE);
    item.is_unreal_game = item.name.contains("-shipping", Qt::CaseInsensitive);
    const QString wanted = letters_only(game_name), found = letters_only(file.completeBaseName());
    item.resembles_game = !wanted.isEmpty() && !found.isEmpty() && (found.startsWith(wanted) || wanted.startsWith(found));
    return item;
}

// Folder by folder from the top: a limit then cuts off what is deep, not what is last in the alphabet.
std::vector<Candidate> collect(const QString& root, const QString& game_name) {
    std::vector<Candidate> found;
    QStringList folders{root};
    QElapsedTimer clock;
    clock.start();
    int entries = 0;
    for (int depth = 0; depth < MAX_DEPTH; ++depth) {
        QStringList below;
        for (const QString& folder : folders) {
            QDirIterator items(folder, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
            while (items.hasNext()) {
                if (++entries > MAX_ENTRIES || clock.elapsed() > MAX_MILLISECONDS) return found;
                const QFileInfo item = items.nextFileInfo();
                if (item.isDir()) {
                    below += item.filePath();
                } else if (is_program(item) && clean_line(item.fileName()) == item.fileName()) {
                    const Candidate program = describe(item, depth, game_name);
                    const bool is_left_out = program.resembles_game ? is_surely_helper(program.name) : is_helper(program.name);
                    if (!is_left_out) found.push_back(program);
                }
            }
        }
        folders = below;
    }
    return found;
}

} // namespace

QStringList propose_program_names(const QString& game_folder, const QString& game_name) {
    std::vector<Candidate> found = collect(game_folder, game_name);
    const auto rank = [](const Candidate& item) {
        return std::tuple(item.is_second_choice, !item.is_unreal_game, !item.resembles_game, item.depth, -item.size, item.name);
    };
    std::sort(found.begin(), found.end(), [&](const Candidate& a, const Candidate& b) { return rank(a) < rank(b); });
    QStringList names;
    for (const Candidate& item : found) {
        if (names.size() < MAX_NAMES && !names.contains(item.name)) names += item.name;
    }
    return names;
}

} // namespace stuttometer::launcher

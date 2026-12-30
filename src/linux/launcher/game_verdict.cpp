#include "linux/launcher/game_verdict.hpp"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include "linux/anticheat/game_location.hpp"
#include "linux/launcher/files.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int JSON_SCHEMA = 1;
constexpr int EXIT_ANTI_CHEAT = 4;
constexpr qsizetype MAX_FINDINGS = 5;

// The program searches the whole game: for a folder inside a Steam game that is the root of the game.
bool is_about(const CheckTarget& target, const QJsonObject& json) {
    if (target.pid > 0) return true;  // the answer names the folder of the process, which only the program knows
    const std::string folder = target.folder.toStdString(), root = linux_port::steam_game_root(folder);
    const QString asked = QString::fromStdString(root.empty() ? folder : root), answered = json["game_dir"].toString();
    // The program names the real folder, also of a game that was moved and linked back.
    return !asked.isEmpty() && !answered.isEmpty() && (answered == asked || answered == QFileInfo(asked).canonicalFilePath());
}

VerdictState judge(const CheckTarget& target, int exit_code, const QJsonObject& json) {
    const QString verdict = json["verdict"].toString();
    if (exit_code == EXIT_ANTI_CHEAT || verdict == "anti_cheat") return VerdictState::ANTI_CHEAT;
    // Everything must agree. Whatever is missing, of another type or from another version is a doubt.
    const bool is_allowed = exit_code == 0 && json["schema"].toInt() == JSON_SCHEMA && verdict == "none_recognized" &&
                            json["probe_allowed"].isBool() && json["probe_allowed"].toBool() && is_about(target, json);
    return is_allowed ? VerdictState::NONE_RECOGNIZED : VerdictState::UNDETERMINED;
}

QString list_findings(const QJsonArray& findings) {
    QStringList texts;
    for (const QJsonValue& item : findings) {
        if (texts.size() == MAX_FINDINGS) break;
        const QString name = clean_line(item["name"].toString(), 60), evidence = clean_line(item["evidence"].toString(), 120);
        if (!name.isEmpty()) texts += evidence.isEmpty() ? name : name + " (" + evidence + ")";
    }
    return texts.join(", ");
}

QString list_names(const QJsonArray& findings) {
    QStringList names;
    for (const QJsonValue& item : findings) {
        const QString name = clean_line(item["name"].toString(), 60);
        if (!name.isEmpty() && names.size() < MAX_FINDINGS && !names.contains(name)) names += name;
    }
    return names.join(", ");
}

} // namespace

GameVerdict GameVerdict::from_answer(const CheckTarget& target, int exit_code, const QByteArray& output) {
    const QJsonObject json = QJsonDocument::fromJson(output).object();
    GameVerdict verdict;
    verdict.target_ = target;
    verdict.state_ = judge(target, exit_code, json);
    verdict.message_ = clean_line(json["message"].toString(), 600);
    verdict.findings_ = list_findings(json["findings"].toArray());
    verdict.anti_cheats_ = list_names(json["findings"].toArray());
    return verdict;
}

GameVerdict GameVerdict::from_refused_capture(const CheckTarget& target, int exit_code) {
    GameVerdict verdict;
    verdict.target_ = target;
    verdict.is_from_capture_ = true;
    verdict.state_ = exit_code == EXIT_ANTI_CHEAT ? VerdictState::ANTI_CHEAT : VerdictState::UNDETERMINED;
    return verdict;
}

} // namespace stuttometer::launcher

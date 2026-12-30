#pragma once

#include <optional>
#include <vector>

#include <QListWidget>
#include <QWidget>

#include "linux/launcher/capture_command.hpp"
#include "linux/launcher/game_verdict.hpp"

namespace stuttometer::launcher {

struct GameEntry {
    QString name;  // cleaned
    CheckTarget target;
    GameVerdict verdict;
    std::optional<FrameMode> mode{};        // what the user chose for this game, if anything
    std::optional<QString> program_name{};  // as it was left
};

// The games on the left: name, and below it what is known about its anti-cheat.
class GameList : public QWidget {
    Q_OBJECT

public:
    explicit GameList(QWidget* parent = nullptr);

    void add(const GameEntry& game);         // once for each target
    // Added again by the user: its answer may be old or missing. What a capture found out stays.
    void ask_again(const CheckTarget& target, const QString& name);
    GameEntry* find(const CheckTarget& target);
    void select(const CheckTarget& target);
    void set_verdict(const GameVerdict& verdict);
    const GameEntry* selected() const;
    bool is_empty() const noexcept { return games_.empty(); }

signals:
    void selection_changed();
    void folder_requested();
    void process_requested();
    void risks_requested();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void show_entry(size_t index);

    std::vector<GameEntry> games_;  // in the order of the lines
    QListWidget* list_;
};

} // namespace stuttometer::launcher

#pragma once

#include <QLabel>
#include <QPushButton>
#include <QWidget>

#include "linux/launcher/capture_options.hpp"
#include "linux/launcher/game_checker.hpp"
#include "linux/launcher/game_list.hpp"
#include "linux/launcher/mode_chooser.hpp"
#include "linux/launcher/sign_band.hpp"

namespace stuttometer::launcher {

// Choice of the game and of how to capture it.
class SetupPage : public QWidget {
    Q_OBJECT

public:
    SetupPage(const QString& home, const QString& capture_program, bool has_nvidia_driver, QWidget* parent = nullptr);

    void load_games();                             // from Steam; each one is then checked
    void add_folder(const QString& folder);        // and selects it
    void add_process(qint64 pid, const QString& name);
    void set_verdict(const GameVerdict& verdict);  // answers of the program and of a refused capture
    void show_problem(const QString& text);
    void pause_checks(bool paused) { checker_.set_paused(paused); }  // reading every game would disturb a capture

signals:
    // Without the disclaimer, which this page knows nothing about.
    void start_requested(const stuttometer::launcher::CaptureRequest& request, const QString& game_name);
    void disclaimer_requested();

private:
    QWidget* make_details();
    QWidget* make_choices();
    QWidget* make_foot();
    QWidget* make_first_steps();
    void add_and_select(const GameEntry& game);
    void show_selected();
    void request_start();
    void choose_folder();
    void choose_process();

    const QString home_;
    GameChecker checker_;
    GameList* games_;
    SignBand* band_;
    QLabel* hint_;
    QLabel* problem_;  // in the place of the hint
    ModeChooser* mode_;
    CaptureOptions* options_;
    QWidget* choices_{nullptr};
    QWidget* foot_{nullptr};
    QWidget* first_steps_{nullptr};  // without any game
    QPushButton* start_;
    CheckTarget shown_;
};

} // namespace stuttometer::launcher

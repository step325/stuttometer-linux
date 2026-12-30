#include "linux/launcher/setup_page.hpp"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QVBoxLayout>

#include "linux/anticheat/game_location.hpp"
#include "linux/launcher/files.hpp"
#include "linux/launcher/game_programs.hpp"
#include "linux/launcher/look.hpp"
#include "linux/launcher/process_dialog.hpp"
#include "linux/launcher/steam_library.hpp"
#include "linux/launcher/strings.hpp"
#include "linux/launcher/verdict_texts.hpp"
#include "linux/launcher/widgets.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int LIST_WIDTH = 272;

} // namespace

SetupPage::SetupPage(const QString& home, const QString& capture_program, bool has_nvidia_driver, QWidget* parent)
    : QWidget(parent), home_(home), checker_(capture_program), games_(new GameList), band_(new SignBand("verdict")),
      hint_(make_label(say(text::START_HINT), TextRole::HINT, "start_hint")), problem_(make_label({}, TextRole::HEADING, "problem")),
      mode_(new ModeChooser(has_nvidia_driver)), options_(new CaptureOptions(home + "/stuttometer-reports")),
      start_(make_button(say(text::START_CAPTURE), "start_capture")) {
    games_->setFixedWidth(LIST_WIDTH);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(games_);
    layout->addWidget(make_details(), 1);

    connect(&checker_, &GameChecker::answered, this, &SetupPage::set_verdict);
    connect(games_, &GameList::selection_changed, this, &SetupPage::show_selected);
    connect(games_, &GameList::folder_requested, this, &SetupPage::choose_folder);
    connect(games_, &GameList::process_requested, this, &SetupPage::choose_process);
    connect(games_, &GameList::risks_requested, this, &SetupPage::disclaimer_requested);
    connect(mode_, &ModeChooser::chosen_by_user, this, [this](FrameMode mode) {
        if (GameEntry* game = games_->find(shown_)) game->mode = mode;
    });
    connect(start_, &QPushButton::clicked, this, &SetupPage::request_start);
    show_selected();
}

QWidget* SetupPage::make_details() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(band_);
    layout->addWidget(make_choices(), 1);
    layout->addWidget(make_first_steps(), 1);
    layout->addStretch();  // only while neither of the two is there
    layout->addWidget(make_foot());
    return page;
}

QWidget* SetupPage::make_choices() {
    auto* inside = new QWidget;
    auto* layout = new QVBoxLayout(inside);
    layout->setContentsMargins(measure::MARGIN, measure::MARGIN, measure::MARGIN, measure::MARGIN);
    layout->setSpacing(measure::GAP);
    layout->addWidget(mode_);
    layout->addWidget(options_);
    layout->addStretch();
    auto* scroll = new QScrollArea;
    scroll->setWidget(inside);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setFocusPolicy(Qt::NoFocus);  // the fields inside have it
    return choices_ = scroll;
}

QWidget* SetupPage::make_first_steps() {
    auto* folder = make_button(say(text::OTHER_FOLDER), "first_folder");
    auto* process = make_button(say(text::OTHER_PROCESS), "first_process");
    connect(folder, &QPushButton::clicked, this, &SetupPage::choose_folder);
    auto* risks = make_button(say(text::DISCLAIMER_SHOW), "first_risks");
    risks->setFlat(true);
    connect(process, &QPushButton::clicked, this, &SetupPage::choose_process);
    connect(risks, &QPushButton::clicked, this, &SetupPage::disclaimer_requested);
    first_steps_ = new QWidget;
    auto* row = new QHBoxLayout(first_steps_);
    row->setContentsMargins(measure::MARGIN, measure::MARGIN, measure::MARGIN, measure::MARGIN);
    row->setSpacing(measure::NEAR);
    for (QPushButton* button : {folder, process, risks}) row->addWidget(button, 0, Qt::AlignTop);
    row->addStretch();
    first_steps_->hide();
    return first_steps_;
}

QWidget* SetupPage::make_foot() {
    start_->setMinimumWidth(160);
    start_->setDefault(true);
    problem_->hide();
    foot_ = new QWidget;
    auto* row = new QHBoxLayout(foot_);
    row->setContentsMargins(measure::MARGIN, measure::MARGIN / 2, measure::MARGIN, measure::MARGIN / 2);
    row->setSpacing(measure::GAP);
    row->addWidget(hint_, 1);
    row->addWidget(problem_, 1);
    row->addWidget(start_);
    return foot_;
}

void SetupPage::load_games() {
    for (const SteamGame& game : find_installed_games(find_steam_roots(home_))) {
        const CheckTarget target{game.folder, 0};
        games_->add({game.name, target, {}});
        checker_.check(target);
    }
    show_selected();
}

void SetupPage::add_folder(const QString& folder) {
    const QString real = QFileInfo(folder).canonicalFilePath();
    if (real.isEmpty()) return;
    // A game moved elsewhere and linked back is known to Steam only by the path below its library.
    const QString chosen = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());
    const bool is_in_library = !linux_port::steam_game_root(chosen.toStdString()).empty();
    const QString path = is_in_library ? chosen : real;
    add_and_select({clean_line(QFileInfo(path).fileName(), 120), {path, 0}, {}});
}

void SetupPage::add_and_select(const GameEntry& game) {
    if (games_->find(game.target) != nullptr) {
        games_->ask_again(game.target, game.name);
    } else {
        games_->add(game);
    }
    games_->select(game.target);
    show_selected();  // also when it was the selected one already
}

void SetupPage::add_process(qint64 pid, const QString& name) {
    const CheckTarget target{QString(), pid};
    add_and_select({clean_line(say(text::PROCESS_ENTRY).arg(name, QString::number(pid)), 160), target, {}});
}

void SetupPage::set_verdict(const GameVerdict& verdict) {
    games_->set_verdict(verdict);
    const GameEntry* game = games_->selected();
    if (game != nullptr && game->target == verdict.target()) show_selected();
}

void SetupPage::show_problem(const QString& text) {
    problem_->setText(text);
    problem_->setVisible(!text.isEmpty());
    hint_->setVisible(text.isEmpty());
}

void SetupPage::show_selected() {
    const bool has_games = !games_->is_empty();
    games_->setVisible(has_games);
    const GameEntry* game = games_->selected();
    first_steps_->setVisible(!has_games);
    choices_->setVisible(game != nullptr);
    foot_->setVisible(game != nullptr);
    start_->setEnabled(game != nullptr && game->verdict.state() != VerdictState::PENDING);
    if (game == nullptr) {
        band_->show_sign(Sign::PLAIN, say(has_games ? text::GAMES_CHOOSE : text::GAMES_EMPTY),
                         say(has_games ? text::GAMES_CHOOSE_DETAIL : text::GAMES_EMPTY_DETAIL));
        return;
    }
    show_problem({});
    show_verdict(*band_, game->name, game->verdict);
    mode_->set_verdict(game->verdict);
    if (game->mode) mode_->choose(*game->mode);
    options_->show_program_name(game->target.pid == 0);
    if (game->verdict.state() == VerdictState::PENDING) checker_.check_first(game->target);
    if (shown_ == game->target) return;
    if (GameEntry* left = games_->find(shown_); left != nullptr && shown_.pid == 0) left->program_name = options_->program_name();
    shown_ = game->target;
    options_->set_program_names(shown_.pid == 0 ? propose_program_names(shown_.folder, game->name) : QStringList());
    if (game->program_name) options_->set_program_name(*game->program_name);
}

void SetupPage::request_start() {
    const GameEntry* game = games_->selected();
    if (game == nullptr) return;
    CaptureRequest request;
    request.target = game->target;
    request.verdict = game->verdict;
    request.mode = mode_->mode();
    options_->fill(request);
    emit start_requested(request, game->name);
}

void SetupPage::choose_folder() {
    const QString folder = QFileDialog::getExistingDirectory(this, say(text::OTHER_FOLDER), home_);
    if (!folder.isEmpty()) add_folder(folder);
}

void SetupPage::choose_process() {
    ProcessDialog dialog(list_own_programs(), this);
    if (dialog.exec() != QDialog::Accepted) return;
    if (const auto program = dialog.chosen()) add_process(program->pid, program->name);
}

} // namespace stuttometer::launcher

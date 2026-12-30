// What the window says about a capture from the messages of the program, and what it remembers of each game.
// Nearest existing test: test_launcher_flow. Its captures say nothing, and it uses each game once.
#include "window_fixture.hpp"

#include "linux/launcher/game_programs.hpp"

using namespace launcher_test;

static constexpr char WATCHING[] = "info: [STUTTOMETER] Watching the frames of process 5 (2 probes).\n";

class LauncherMessagesTest : public WindowTest {
    Q_OBJECT

    void capture(const QByteArray& lines, const char* running, const char* at_end, bool shows_messages) {
        qputenv("FAKE_LINES", lines);
        open(true);
        select("Alpha Quest");
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::STATE_RUNNING));
        QTRY_VERIFY(find<QPlainTextEdit>(*window_, "output")->toPlainText().contains(QString::fromUtf8(lines).trimmed()));
        QTRY_COMPARE(label(*window_, "report_summary"), say(running));
        click(*window_, "stop_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::END_NORMAL));
        QCOMPARE(label(*window_, "report_summary"), say(at_end));
        QCOMPARE(find<QCheckBox>(*window_, "show_messages")->isChecked(), shows_messages);
    }

private slots:
    void the_game_was_never_seen() { capture("", text::NO_STUTTERS, text::NO_GAME_AT_END, true); }
    void the_game_ran_well() { capture(WATCHING, text::NO_STUTTERS, text::NO_STUTTERS_AT_END, false); }
    void its_frames_were_missing() {
        capture(QByteArray(WATCHING) + "warn: [STUTTOMETER] No frames seen from process 5 in 10 s.\n", text::NO_FRAMES,
                text::NO_FRAMES_AT_END, true);
    }

    void the_game_has_closed() {
        qputenv("FAKE_LINES", "warn: [STUTTOMETER] The target has ended: process 5.\n");
        open(true);
        window_->setup_page().add_process(4242, "Game.exe");
        QTRY_VERIFY(find<QPushButton>(*window_, "start_capture")->isEnabled());
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_detail"), say(text::STATE_TARGET_ENDED));
        QCOMPARE(label(*window_, "capture_title"), say(text::STATE_RUNNING));  // it says so and goes on
    }

    void remembers_mode_and_program_of_each_game() {
        open(true);
        for (const char* mode : {"mode_mangohud", "mode_kernel"}) {
            select("Alpha Quest");
            find<QRadioButton>(*window_, mode)->click();
            find<QComboBox>(*window_, "process_name")->setEditText("Other.exe");
            select("Beta Arena");
            QVERIFY(find<QRadioButton>(*window_, "mode_mangohud")->isChecked());  // the usual one of a blocked game
            select("Alpha Quest");
            QVERIFY(find<QRadioButton>(*window_, mode)->isChecked());
            QCOMPARE(find<QComboBox>(*window_, "process_name")->currentText(), QStringLiteral("Other.exe"));
        }
    }

    void a_failed_check_can_be_repeated() {
        const QString folder = dir_->path() + "/solo";
        QVERIFY(QDir().mkpath(folder));
        write_file(folder + "/fake_verdict", "garbage");
        open(true);
        window_->setup_page().add_folder(folder);
        QTRY_VERIFY(label(*window_, "verdict_title").contains("could not be checked"));
        write_file(folder + "/fake_verdict", "none");
        window_->setup_page().add_folder(folder);
        QTRY_VERIFY(label(*window_, "verdict_title").contains("No anti-cheat"));
    }

    void proposes_games_with_crash_in_their_name() {
        const QString folder = dir_->path() + "/Crash Bandicoot 4";
        QVERIFY(QDir().mkpath(folder));
        for (const char* name : {"CrashBandicoot4.exe", "CrashReportClient.exe", "UnityCrashHandler64.exe", "setup.exe"}) {
            write_file(folder + "/" + name, "x");
        }
        for (const char* game : {"Crash Bandicoot 4", "Crash"}) {
            QCOMPARE(propose_program_names(folder, game), QStringList{"CrashBandicoot4.exe"});
        }
    }
};

QTEST_MAIN(LauncherMessagesTest)
#include "test_launcher_messages.moc"

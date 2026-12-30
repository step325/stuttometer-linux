// The way from the start button to the reports, and every other way a capture can end in the window.
// Nearest existing test: test_launcher_window, which stops before a capture; together they would be too long for one file.
#include "window_fixture.hpp"

#include "linux/launcher/quit_signals.hpp"
#include "linux/launcher/trace_view.hpp"

using namespace launcher_test;

class LauncherFlowTest : public WindowTest {
    Q_OBJECT

    // Twelve minutes of a game: shaders at the beginning, the disk from time to time, one long freeze.
    static void write_many_reports(const QString& folder) {
        struct Item { int at_s; const char* cause; double duration_ms; };
        const char* const shader = "d3d12_shader_pso_compilation_stall";
        const char* const disk = "disk_io_stall";
        const char* const cpu = "context_switch_interference";
        const Item items[] = {
            {14, shader, 48.2}, {19, shader, 61.7}, {23, shader, 38.4}, {41, shader, 92.5}, {44, shader, 55.1}, {66, disk, 71.3},
            {92, shader, 44.0}, {97, shader, 67.9}, {130, "gpu_pipeline_stall", 29.6}, {171, shader, 35.2}, {188, disk, 84.8},
            {214, cpu, 31.0}, {239, "page_fault_stall", 42.7}, {262, disk, 1840.0}, {301, shader, 58.3}, {322, cpu, 27.4},
            {355, "frame_pacing_judder", 24.9}, {377, disk, 66.0}, {401, cpu, 33.8}, {438, "dpc_isr_spike", 26.1}, {470, shader, 40.6},
            {498, disk, 78.2}, {533, "gpu_pipeline_stall", 36.3}, {561, cpu, 30.5}, {604, "low_memory_working_set_trim_stall", 97.4},
            {640, disk, 59.9}, {689, shader, 47.7}};
        const QDateTime start = QDateTime::currentDateTimeUtc().addSecs(-720);
        int number = 0;
        for (const Item& item : items) {
            const QByteArray time = start.addSecs(item.at_s).toString(Qt::ISODateWithMs).toUtf8();
            ++number;
            write_file(folder + QString("/stutto_report_%1_%2.json").arg(number).arg(1000 + number), report(item.cause, item.duration_ms, time));
        }
    }

private slots:
    void captures_with_a_probe_and_lists_the_reports() {
        open(true);
        select("Alpha Quest");
        QCOMPARE(find<QComboBox>(*window_, "process_name")->currentText(), QStringLiteral("AlphaQuest.exe"));
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::STATE_RUNNING));
        const QString reports = dir_->path() + "/stuttometer-reports";
        QCOMPARE(QString::fromUtf8(read_file(dir_->path() + "/log")),
                 STT_FAKE_STUTTOMETER "\n--target-process=AlphaQuest.exe\n--frame-source=probe\n--output-dir=" + reports + "\n");
        QCOMPARE(QFile::permissions(reports) & (QFile::ReadGroup | QFile::ReadOther | QFile::ExeOther), QFile::Permissions());

        write_file(reports + "/stutto_report_1_10.json", report("d3d12_shader_pso_compilation_stall", 48.2, "2026-12-24T20:15:30.120Z"));
        write_file(reports + "/stutto_report_2_20.json", report("d3d12_shader_pso_compilation_stall", 61.7, "2026-12-24T20:16:02.500Z"));
        write_file(reports + "/stutto_report_3_30.json", report("disk_io_stall", 112.9, "2026-12-24T20:18:44.000Z"));
        auto* table = find<QTableWidget>(*window_, "reports");
        QTRY_COMPARE(table->rowCount(), 3);
        QCOMPARE(table->item(0, 1)->text(), QStringLiteral("Slow disk"));  // the newest one
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("112.9 ms"));
        QCOMPARE(table->item(0, 3)->text(), QStringLiteral("6.9 ms"));
        QCOMPARE(label(*window_, "report_summary"), QStringLiteral("Shader compilation: 2 of 3 stutters"));
        QCOMPARE(find<QWidget>(*window_, "trace")->accessibleDescription(), QStringLiteral("Shader compilation 2, Slow disk 1"));
        QVERIFY(find<QPlainTextEdit>(*window_, "output")->toPlainText().contains("Active."));

        click(*window_, "stop_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::END_NORMAL));
        click(*window_, "new_capture");
        QVERIFY(find<QListWidget>(*window_, "games")->isVisible());
    }

    void the_trace_and_the_table_show_the_same_stutter() {
        open(true);
        select("Alpha Quest");
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::STATE_RUNNING));
        QCOMPARE(label(*window_, "report_summary"), say(text::NO_STUTTERS));
        save_image(*window_, "6a-no-stutter-yet");
        write_many_reports(dir_->path() + "/stuttometer-reports");
        auto* table = find<QTableWidget>(*window_, "reports");
        QTRY_COMPARE(table->rowCount(), 27);
        QCOMPARE(label(*window_, "report_summary"), QStringLiteral("Shader compilation: 11 of 27 stutters"));

        auto* trace = window_->findChild<TraceView*>("trace");
        QSignalSpy chosen(table, SIGNAL(stutter_chosen(int)));
        table->setCurrentCell(4, 0);
        QCOMPARE(chosen.takeLast().front().toInt(), 23);
        save_image(*window_, "6-capture-running");
        emit trace->spike_chosen(1);
        QCOMPARE(table->currentRow(), 26);
        // The mouse finds a spike somewhere on the first line.
        chosen.clear();
        for (int x = 0; x < trace->width(); x += 8) QTest::mouseClick(trace, Qt::LeftButton, {}, {x, trace->fontMetrics().height() + 30});
        QVERIFY(chosen.size() >= 5);
    }

    void captures_without_a_probe() {
        open(true);
        select("Beta Arena");
        auto* line = find<QLineEdit>(*window_, "launch_options");
        QCOMPARE(line->text(), QStringLiteral("MANGOHUD_CONFIG=autostart_log=1,output_folder=~/stuttometer-logs mangohud %command%"));
        save_image(*window_, "5-without-probe");
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::STATE_RUNNING));
        QVERIFY(read_file(dir_->path() + "/log").contains("--frame-source=mangohud\n"));
        QCOMPARE(QFile::permissions(dir_->path() + "/stuttometer-logs") & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
    }

    void captures_from_the_kernel() {
        open(true);
        select("Beta Arena");  // also for a game whose probe is blocked
        find<QRadioButton>(*window_, "mode_kernel")->click();
        QVERIFY(!find<QWidget>(*window_, "mangohud_steps")->isVisible());
        save_image(*window_, "5-from-the-kernel");
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::STATE_RUNNING));
        QVERIFY(read_file(dir_->path() + "/log").contains("--frame-source=kernel\n"));
        QVERIFY(!QFile::exists(dir_->path() + "/stuttometer-logs"));  // only MangoHud needs it
    }

    void the_kernel_needs_the_nvidia_driver() {
        has_nvidia_driver_ = false;
        open(true);
        select("Beta Arena");
        auto* kernel = find<QRadioButton>(*window_, "mode_kernel");
        QTest::mouseClick(kernel, Qt::LeftButton);
        QVERIFY(!kernel->isEnabled() && !kernel->isChecked() && find<QRadioButton>(*window_, "mode_mangohud")->isChecked());
    }

    void a_capture_that_finds_an_anticheat_blocks_the_probe() {
        qputenv("FAKE_CAPTURE", "exit 4");
        open(true);
        select("Alpha Quest");
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::END_ANTI_CHEAT));
        save_image(*window_, "7-stopped-by-anti-cheat");
        click(*window_, "new_capture");
        QVERIFY(!find<QRadioButton>(*window_, "mode_probe")->isEnabled() && !find<QRadioButton>(*window_, "mode_probe")->isChecked());
    }

    void offers_the_terminal_when_not_authorized() {
        qputenv("FAKE_STARTER", "deny");
        open(true);
        select("Alpha Quest");
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::END_NOT_AUTHORIZED));
        auto* line = find<QLineEdit>(*window_, "terminal_line");
        QVERIFY(line->isVisible() && line->text().contains("'--frame-source=probe'") && line->text().contains(STT_FAKE_STUTTOMETER));
        save_image(*window_, "8-not-authorized");
    }

    // It was fine when the window opened, and it is looked at again before root gets it.
    void a_program_changed_meanwhile_is_not_started() {
        const QString folder = dir_->path() + "/app";
        QVERIFY(QDir().mkpath(folder) && QFile::copy(program_, folder + "/stuttometer"));
        const QFile::Permissions safe = QFile::permissions(folder + "/stuttometer"), safe_folder = QFile::permissions(folder);
        program_ = folder + "/stuttometer";
        open(true);
        select("Alpha Quest");
        const auto is_refused = [this] {
            click(*window_, "start_capture");
            return label(*window_, "problem") == say(text::REFUSED_PROGRAM) && find<QListWidget>(*window_, "games")->isVisible();
        };
        QVERIFY(QFile::setPermissions(program_, safe | QFile::WriteOther) && is_refused());
        QVERIFY(QFile::setPermissions(program_, safe) && QFile::setPermissions(folder, safe_folder | QFile::WriteGroup) && is_refused());
        QVERIFY(QFile::setPermissions(folder, safe_folder) && QFile::rename(program_, folder + "/other") && is_refused());
        QVERIFY(QFile::link(folder + "/other", program_) && is_refused());
        QVERIFY(!QFile::exists(dir_->path() + "/log"));

        save_image(*window_, "10-program-changed");

        // Also between the question for the password and the line for the terminal.
        QVERIFY(QFile::remove(program_) && QFile::rename(folder + "/other", program_));
        qputenv("FAKE_STARTER", "deny");
        click(*window_, "start_capture");
        QVERIFY(QFile::setPermissions(program_, safe | QFile::WriteOther));
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::END_NOT_AUTHORIZED));
        QCOMPARE(label(*window_, "capture_detail"), say(text::REFUSED_PROGRAM));
        QVERIFY(!find<QLineEdit>(*window_, "terminal_line")->isVisible() && find<QLineEdit>(*window_, "terminal_line")->text().isEmpty());
    }

    void a_running_game_uses_its_process_id() {
        open(true);
        window_->setup_page().add_process(4242, "Game.exe");
        QTRY_VERIFY(find<QPushButton>(*window_, "start_capture")->isEnabled());
        QVERIFY(!find<QComboBox>(*window_, "process_name")->isVisible());
        click(*window_, "start_capture");  // the fake check knows no process: undetermined, so without a probe
        QTRY_VERIFY(read_file(dir_->path() + "/log").contains("--target-pid=4242\n--frame-source=mangohud\n"));
    }

    void closing_stops_the_capture_first() {
        open(true);
        select("Alpha Quest");
        click(*window_, "start_capture");
        QTRY_COMPARE(label(*window_, "capture_title"), say(text::STATE_RUNNING));
        const QuitSignals watcher(nullptr, [this] { window_->close(); });
        ::raise(SIGTERM);
        QTRY_VERIFY(!window_->isVisible());
        QVERIFY(find<QPlainTextEdit>(*window_, "output")->toPlainText().contains("Done."));  // it ended by itself
    }
};

QTEST_MAIN(LauncherFlowTest)
#include "test_launcher_flow.moc"

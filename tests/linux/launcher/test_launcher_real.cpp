// The launcher with the real stuttometer beside it, without root: its answers are understood, its option
// parser takes the command lines, and the launcher itself refuses to run as root.
// Nearest existing test: test_unprivileged_cli. It holds the answers against fixed texts and knows no launcher; a
// change of the program that the launcher does not understand fails here.
#include "launcher_fixture.hpp"

#include <QJsonDocument>
#include <QJsonObject>

#include "linux/launcher/capture_command.hpp"
#include "linux/launcher/game_checker.hpp"

using namespace stuttometer::launcher;
using namespace launcher_test;

namespace {

struct Result {
    int exit_code;
    QByteArray output;
    QByteArray errors;
};

Result run(const QString& program, const QStringList& arguments) {
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForFinished(30'000) || process.exitStatus() != QProcess::NormalExit) return {-1, {}, process.readAllStandardError()};
    return {process.exitCode(), process.readAllStandardOutput(), process.readAllStandardError()};
}

} // namespace

class LauncherRealTest : public QObject {
    Q_OBJECT

private slots:
    void understands_the_real_answers() {
        QTemporaryDir dir;
        write_file(dir.path() + "/banned/BattlEye/BEService.exe", "x");
        write_file(dir.path() + "/clean/game.exe", "x");
        const QString part = QFileInfo(dir.path()).canonicalFilePath() + "/steamapps/common/One \u00e8/bin";
        write_file(part + "/game.exe", "x");
        GameChecker checker(STT_REAL_STUTTOMETER);
        QList<GameVerdict> verdicts;
        connect(&checker, &GameChecker::answered, this, [&](const GameVerdict& verdict) { verdicts += verdict; });
        checker.check({dir.path() + "/banned", 0});
        checker.check({dir.path() + "/clean", 0});
        checker.check({dir.path() + "/missing", 0});
        checker.check({part, 0});  // the answer names the root of the game
        QTRY_COMPARE_WITH_TIMEOUT(verdicts.size(), 4, 30'000);
        QCOMPARE(int(verdicts[0].state()), int(VerdictState::ANTI_CHEAT));
        QVERIFY(verdicts[0].findings().startsWith("BattlEye (") && verdicts[0].message().contains("BattlEye"));
        QCOMPARE(int(verdicts[1].state()), int(VerdictState::NONE_RECOGNIZED));
        QVERIFY(verdicts[1].allows_probe() && !verdicts[1].message().isEmpty());
        QCOMPARE(int(verdicts[2].state()), int(VerdictState::UNDETERMINED));
        QVERIFY(verdicts[3].allows_probe());
        QVERIFY(run(STT_REAL_STUTTOMETER, {"--disclaimer"}).output.contains("without warranty"));
    }

    void the_real_parser_takes_the_command() {
        CaptureRequest request;
        request.disclaimer_accepted = true;
        request.target.folder = "/g";
        request.refresh_hz = 59.94;
        for (const QString& name : {QString("Game.exe"), QString("-t"), QString("--redact"), QString("[a,b] 'c' \"d\" = $x")}) {
            request.process_name = name;
            request.report_folder = "/tmp/a = b, [c]";
            const Result result = run(STT_REAL_STUTTOMETER, build_capture_command(request).arguments + QStringList{"--dump-effective-config"});
            QVERIFY2(result.exit_code == 0, result.errors.constData());
            const QJsonObject config = QJsonDocument::fromJson(result.output).object();
            QCOMPARE(config["target_process_name"].toString(), name);
            QCOMPARE(config["output_dir"].toString(), request.report_folder);
        }
    }

    // install.sh starts it like this to learn whether it can run here: no display, and it must end by itself.
    void prints_its_version_without_a_display() {
        qputenv("QT_QPA_PLATFORM", "none-of-them");
        const Result launcher = run(STT_LAUNCHER, {"--version"}), program = run(STT_REAL_STUTTOMETER, {"--version"});
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QVERIFY2(launcher.exit_code == 0, launcher.errors.constData());
        QVERIFY(program.output.startsWith("Stuttometer v"));
        QCOMPARE(launcher.output, program.output);
    }

    // Root of a user namespace only: no privilege on this system.
    void does_not_run_as_root() {
        if (run("unshare", {"-r", "true"}).exit_code != 0) QSKIP("this system has no user namespaces for users");
        const Result result = run("unshare", {"-r", STT_LAUNCHER});
        QCOMPARE(result.exit_code, 1);
        QVERIFY2(result.errors.contains("root"), result.errors.constData());
    }
};

QTEST_GUILESS_MAIN(LauncherRealTest)
#include "test_launcher_real.moc"

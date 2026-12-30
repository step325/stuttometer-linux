// The second barrier: what the answer of the program allows, and which command lines can exist.
// Nearest existing test: test_unprivileged_cli (test_anticheat_commands). It checks what the program answers;
// this checks what the launcher makes of an answer, also a wrong one.
#include <QtTest>

#include "linux/launcher/capture_command.hpp"

using namespace stuttometer::launcher;

namespace {

const CheckTarget GAME{QStringLiteral("/games/one"), 0};

QByteArray answer(const char* verdict, const char* allowed, const char* schema = "1", const QByteArray& folder = "\"/games/one\"") {
    return QByteArray("{\"schema\":") + schema + ",\"verdict\":\"" + verdict + "\",\"probe_allowed\":" + allowed +
           ",\"findings\":[{\"name\":\"BattlEye\",\"kind\":\"file\",\"evidence\":\"BE\\n/x\"}],\"game_dir\":" + folder +
           ",\"message\":\"text\"}";
}

CaptureRequest allowed_request() {
    CaptureRequest request;
    request.disclaimer_accepted = true;
    request.target = GAME;
    request.verdict = GameVerdict::from_answer(GAME, 0, answer("none_recognized", "true"));
    request.mode = FrameMode::PROBE;
    request.process_name = QStringLiteral("Game.exe");
    request.report_folder = QStringLiteral("/home/me/reports");
    return request;
}

} // namespace

class LauncherCommandTest : public QObject {
    Q_OBJECT

private slots:
    void believes_only_a_whole_answer_data() {
        QTest::addColumn<int>("exit_code");
        QTest::addColumn<QByteArray>("output");
        QTest::addColumn<int>("state");
        const int none = int(VerdictState::NONE_RECOGNIZED), found = int(VerdictState::ANTI_CHEAT);
        const int unclear = int(VerdictState::UNDETERMINED);
        QTest::newRow("clean") << 0 << answer("none_recognized", "true") << none;
        QTest::newRow("anti-cheat") << 4 << answer("anti_cheat", "false") << found;
        QTest::newRow("undetermined") << 5 << answer("undetermined", "false") << unclear;
        QTest::newRow("allowed, but code 4") << 4 << answer("none_recognized", "true") << found;
        QTest::newRow("allowed, but code 5") << 5 << answer("none_recognized", "true") << unclear;
        QTest::newRow("code 0, but not allowed") << 0 << answer("none_recognized", "false") << unclear;
        QTest::newRow("code 0, but anti-cheat") << 0 << answer("anti_cheat", "true") << found;
        QTest::newRow("allowed as text") << 0 << answer("none_recognized", "\"true\"") << unclear;
        QTest::newRow("allowed as number") << 0 << answer("none_recognized", "1") << unclear;
        QTest::newRow("unknown verdict") << 0 << answer("fine", "true") << unclear;
        QTest::newRow("newer schema") << 0 << answer("none_recognized", "true", "2") << unclear;
        QTest::newRow("another game") << 0 << answer("none_recognized", "true", "1", "\"/games/two\"") << unclear;
        QTest::newRow("a shorter name") << 0 << answer("none_recognized", "true", "1", "\"/games/o\"") << unclear;
        QTest::newRow("a part of the game") << 0 << answer("none_recognized", "true", "1", "\"/games/one/bin\"") << unclear;
        QTest::newRow("the folder around it") << 0 << answer("none_recognized", "true", "1", "\"/games\"") << unclear;
        QTest::newRow("no folder") << 0 << answer("none_recognized", "true", "1", "null") << unclear;
        QTest::newRow("another game with anti-cheat") << 4 << answer("anti_cheat", "false", "1", "\"/games/two\"") << found;
        QTest::newRow("empty") << 0 << QByteArray() << unclear;
        QTest::newRow("cut off") << 0 << answer("none_recognized", "true").chopped(3) << unclear;
        QTest::newRow("a list") << 0 << QByteArray("[true]") << unclear;
        QTest::newRow("deep") << 0 << QByteArray(500'000, '[') << unclear;
        QTest::newRow("crashed") << -1 << answer("none_recognized", "true") << unclear;
        QTest::newRow("usage error") << 2 << QByteArray() << unclear;
    }
    void believes_only_a_whole_answer() {
        QFETCH(int, exit_code);
        QFETCH(QByteArray, output);
        QFETCH(int, state);
        const GameVerdict verdict = GameVerdict::from_answer(GAME, exit_code, output);
        QCOMPARE(int(verdict.state()), state);
        QCOMPARE(verdict.allows_probe(), state == int(VerdictState::NONE_RECOGNIZED));
        QVERIFY(verdict.target() == GAME);
    }

    // The program goes up to the root of a Steam game, and no further.
    void knows_the_root_of_a_steam_game() {
        const CheckTarget part{QStringLiteral("/s/steamapps/common/One/bin"), 0};
        const auto allows = [&](const QByteArray& folder) {
            return GameVerdict::from_answer(part, 0, answer("none_recognized", "true", "1", folder)).allows_probe();
        };
        QVERIFY(allows("\"/s/steamapps/common/One\""));
        for (const char* folder : {"\"/s/steamapps/common/One/bin\"", "\"/s/steamapps/common\"", "\"/s/steamapps/common/Two\"", "\"/s/steamapps/common/On\"", "\"/\"", "7"}) {
            QVERIFY2(!allows(folder), folder);
        }
        const CheckTarget running{QString(), 77};  // a running game has no folder to compare
        QVERIFY(GameVerdict::from_answer(running, 0, answer("none_recognized", "true", "1", "null")).allows_probe());
    }

    void keeps_message_and_findings() {
        const GameVerdict verdict = GameVerdict::from_answer(GAME, 4, answer("anti_cheat", "false"));
        QCOMPARE(verdict.message(), QStringLiteral("text"));
        QCOMPARE(verdict.findings(), QStringLiteral("BattlEye (BE /x)"));
        QCOMPARE(verdict.anti_cheats(), QStringLiteral("BattlEye"));
        const GameVerdict twice = GameVerdict::from_answer(GAME, 4, R"({"findings":[{"name":"A","evidence":"1"},{"name":"B"},{"name":"A"}]})");
        QCOMPARE(twice.anti_cheats(), QStringLiteral("A, B"));
    }

    void builds_a_probe_command_when_allowed() {
        CaptureRequest request = allowed_request();
        request.refresh_hz = 143.99;
        request.redact = true;
        const CaptureCommand command = build_capture_command(request);
        QCOMPARE(int(command.refusal), int(CommandRefusal::NONE));
        QCOMPARE(command.arguments, (QStringList{"--target-process=Game.exe", "--frame-source=probe", "--output-dir=/home/me/reports",
                                                 "--refresh-hz=143.99", "--redact"}));
        request.target = {QString(), 77};
        request.verdict = GameVerdict::from_answer(request.target, 0, answer("none_recognized", "true"));
        QCOMPARE(build_capture_command(request).arguments.value(0), QStringLiteral("--target-pid=77"));
    }

    void never_builds_a_forbidden_probe_command_data() {
        QTest::addColumn<GameVerdict>("verdict");
        QTest::addColumn<int>("refusal");
        const CheckTarget other{QStringLiteral("/games/two"), 0};
        const int missing = int(CommandRefusal::VERDICT_MISSING), forbidden = int(CommandRefusal::PROBE_NOT_ALLOWED);
        QTest::newRow("no verdict yet") << GameVerdict() << missing;
        QTest::newRow("verdict of another game") << GameVerdict::from_answer(other, 0, answer("none_recognized", "true")) << missing;
        QTest::newRow("anti-cheat") << GameVerdict::from_answer(GAME, 4, answer("anti_cheat", "false")) << forbidden;
        QTest::newRow("undetermined") << GameVerdict::from_answer(GAME, 5, answer("undetermined", "false")) << forbidden;
        QTest::newRow("no answer") << GameVerdict::from_answer(GAME, -1, {}) << forbidden;
        QTest::newRow("refused by a capture") << GameVerdict::from_refused_capture(GAME, 4) << forbidden;
    }
    void never_builds_a_forbidden_probe_command() {
        QFETCH(GameVerdict, verdict);
        QFETCH(int, refusal);
        CaptureRequest request = allowed_request();
        request.verdict = verdict;
        const CaptureCommand command = build_capture_command(request);
        QCOMPARE(int(command.refusal), refusal);
        QVERIFY(command.arguments.isEmpty());

        // Without a probe the same game is fine, and the command says so.
        for (const auto& [mode, option] : {std::pair(FrameMode::MANGOHUD, "--frame-source=mangohud"), std::pair(FrameMode::KERNEL, "--frame-source=kernel")}) {
            request.mode = mode;
            const CaptureCommand without = build_capture_command(request);
            QCOMPARE(int(without.refusal), int(CommandRefusal::NONE));
            QVERIFY(without.arguments.contains(option) && !without.arguments.join(' ').contains("probe"));
        }
    }

    void refuses_bad_values() {
        CaptureRequest request = allowed_request();
        request.disclaimer_accepted = false;
        QCOMPARE(int(build_capture_command(request).refusal), int(CommandRefusal::DISCLAIMER_NOT_ACCEPTED));
        for (const QString& name : {QString(), QString("  "), QString("a/b"), QString("a\nb"), QString::fromLatin1("a\0b", 3), QString(300, 'x')}) {
            request = allowed_request();
            request.process_name = name;
            QCOMPARE(int(build_capture_command(request).refusal), int(CommandRefusal::BAD_PROCESS_NAME));
        }
        for (const double rate : {0.0, -1.0, 19.0, 1001.0, qQNaN(), qInf()}) {
            request = allowed_request();
            request.refresh_hz = rate;
            QCOMPARE(int(build_capture_command(request).refusal), int(CommandRefusal::BAD_REFRESH_RATE));
        }
        for (const QString& folder : {QString(), QString("relative"), QString("/a\nb")}) {
            request = allowed_request();
            request.report_folder = folder;
            QCOMPARE(int(build_capture_command(request).refusal), int(CommandRefusal::BAD_REPORT_FOLDER));
        }
    }
};

QTEST_GUILESS_MAIN(LauncherCommandTest)
#include "test_launcher_command.moc"

// Steam's files, the programs of a game folder, and the small file helpers.
// Nearest existing test: test_anticheat (test_steam_metadata). It reads one value of one manifest with
// parse_app_manifest() and cannot see names, libraries or malformed trees; the launcher needs those.
#include <QtTest>

#include "linux/launcher/files.hpp"
#include "linux/launcher/game_programs.hpp"
#include "linux/launcher/steam_library.hpp"
#include "linux/launcher/vdf.hpp"

#include <sys/stat.h>

using namespace stuttometer::launcher;

namespace {

void write_file(const QString& path, const QByteArray& content, bool executable = false) {
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
    file.close();
    if (executable) QVERIFY(file.setPermissions(file.permissions() | QFile::ExeOwner));
}

QByteArray manifest(const QByteArray& id, const QByteArray& name, const QByteArray& folder, const QByteArray& flags = "4") {
    return "\"AppState\"\n{\n\t\"appid\"\t\t\"" + id + "\"\n\t\"name\"\t\t\"" + name + "\"\n\t\"StateFlags\"\t\t\"" + flags +
           "\"\n\t\"installdir\"\t\t\"" + folder + "\"\n}\n";
}

std::string_view view(const QByteArray& bytes) { return {bytes.constData(), static_cast<size_t>(bytes.size())}; }

} // namespace

class LauncherFilesTest : public QObject {
    Q_OBJECT

private slots:
    void parses_vdf() {
        const auto document = parse_vdf("// c\n\"A\" { \"k\" \"v \\\"q\\\" \\\\ x\" plain word \"B\" { \"n\" \"\" } }\n");
        QVERIFY(document);
        const auto a = document->find_section(-1, "a");
        QVERIFY(a);
        QCOMPARE(document->find_value(*a, "K"), std::optional<std::string>("v \"q\" \\ x"));
        QCOMPARE(document->find_value(*a, "plain"), std::optional<std::string>("word"));
        QVERIFY(document->find_section(*a, "B") && !document->find_value(*a, "B") && !document->find_value(-1, "k"));
    }

    void rejects_hostile_vdf_data() {
        QTest::addColumn<QByteArray>("text");
        QTest::newRow("open string") << QByteArray("\"A\" { \"k");
        QTest::newRow("open section") << QByteArray("\"A\" { \"k\" \"v\"");
        QTest::newRow("extra brace") << QByteArray("\"A\" { } }");
        QTest::newRow("brace without key") << QByteArray("{ }");
        QTest::newRow("key without value") << QByteArray("\"A\" { \"k\" }");
        QTest::newRow("last key alone") << QByteArray("\"A\"");
        QTest::newRow("escape at the end") << QByteArray("\"A\" \"v\\");
        QTest::newRow("too deep") << QByteArray("\"a\"{").repeated(100'000) + QByteArray("}").repeated(100'000);
        QTest::newRow("too many") << "\"A\" {" + QByteArray("\"k\" \"v\"\n").repeated(50'000) + "}";
        QTest::newRow("long token") << "\"A\" \"" + QByteArray("x").repeated(100'000) + "\"";
        QTest::newRow("zeros") << QByteArray(4096, '\0');
    }
    void rejects_hostile_vdf() {
        QFETCH(QByteArray, text);
        QVERIFY(!parse_vdf(view(text)));
    }

    // Nothing to compare: the sanitizers and the assertions of the library are the judges.
    void survives_every_cut_and_changed_byte() {
        const QByteArray whole = manifest("730", "A \\\"b\\\"", "Game");
        for (qsizetype i = 0; i < whole.size(); ++i) {
            (void)parse_vdf(view(whole.first(i)));
            for (const char byte : {'"', '{', '}', '\\', '\0', '\xff'}) {
                QByteArray changed = whole;
                changed[i] = byte;
                (void)parse_vdf(view(changed));
            }
        }
    }

    void finds_installed_games() {
        QTemporaryDir dir;
        const QString root = dir.path() + "/.local/share/Steam", other = dir.path() + "/disk two";
        write_file(root + "/steamapps/libraryfolders.vdf", "\"libraryfolders\" { \"0\" { \"path\" \"" + root.toUtf8() +
                   "\" } \"1\" { \"path\" \"" + other.toUtf8() + "\" } \"2\" { \"path\" \"/nowhere\" } \"3\" { \"path\" \"relative\" } }");
        write_file(root + "/steamapps/appmanifest_1.acf", manifest("1", "Zeta", "Zeta"));
        write_file(other + "/steamapps/appmanifest_2.acf", manifest("2", "alpha\x01\xE2\x80\xAE<b>x</b>", "Alpha"));
        write_file(root + "/steamapps/appmanifest_3.acf", manifest("3", "Proton 9", "Proton 9"));
        write_file(root + "/steamapps/appmanifest_228980.acf", manifest("228980", "Steamworks Common Redistributables", "Shared"));
        write_file(root + "/steamapps/appmanifest_4.acf", manifest("4", "Not there", "Missing"));
        write_file(root + "/steamapps/appmanifest_5.acf", manifest("5", "Escape", "../../.."));
        write_file(root + "/steamapps/appmanifest_6.acf", "\"AppState\" { \"appid\" ");
        write_file(root + "/steamapps/appmanifest_7.acf", manifest("7", "Still downloading", "Down", "1026"));
        for (const char* name : {"Zeta", "Proton 9", "Shared", "Down"}) QVERIFY(QDir().mkpath(root + "/steamapps/common/" + name));
        write_file(root + "/steamapps/common/Proton 9/toolmanifest.vdf", "\"manifest\" { }");
        QVERIFY(QDir().mkpath(other + "/steamapps/common/Alpha"));
        QCOMPARE(::mkfifo((root + "/steamapps/appmanifest_8.acf").toUtf8().constData(), 0600), 0);

        const QStringList roots = find_steam_roots(dir.path());
        QCOMPARE(roots, QStringList{QFileInfo(root).canonicalFilePath()});
        const std::vector<SteamGame> games = find_installed_games(roots);
        QCOMPARE(games.size(), size_t{2});
        QCOMPARE(games[0].name, QStringLiteral("alpha  <b>x</b>"));
        QCOMPARE(games[0].app_id, 2U);
        QCOMPARE(games[0].folder, QFileInfo(other).canonicalFilePath() + "/steamapps/common/Alpha");
        QCOMPARE(games[1].name, QStringLiteral("Zeta"));
    }

    void has_no_games_without_steam() {
        QTemporaryDir dir;
        QVERIFY(find_steam_roots(dir.path()).isEmpty());
        QVERIFY(find_installed_games({dir.path() + "/none"}).empty());
    }

    void proposes_the_game_program() {
        QTemporaryDir dir;
        const QString game = dir.path() + "/My Game";
        write_file(game + "/UnityCrashHandler64.exe", QByteArray(900, 'x'));
        write_file(game + "/MyGameLauncher.exe", QByteArray(800, 'x'));
        write_file(game + "/redist/vcredist_x64.exe", QByteArray(9000, 'x'));
        write_file(game + "/MyGame.exe", "x");
        write_file(game + "/readme.txt", "x");
        write_file(game + "/run.sh", "#!/bin/sh\n", true);
        const QStringList names = propose_program_names(game, "My Game");
        QCOMPARE(names, (QStringList{"MyGame.exe", "MyGameLauncher.exe"}));

        write_file(game + "/engine/Binaries/Win64/MyGame-Win64-Shipping.exe", QByteArray(5000, 'x'));
        QCOMPARE(propose_program_names(game, "My Game").front(), QStringLiteral("MyGame-Win64-Shipping.exe"));
    }

    void proposes_native_programs() {
        QTemporaryDir dir;
        write_file(dir.path() + "/Golf.x86_64", QByteArray("\x7f" "ELF") + QByteArray(100, '\0'), true);
        write_file(dir.path() + "/libgame.so", QByteArray("\x7f" "ELF") + QByteArray(100, '\0'), true);
        write_file(dir.path() + "/Golf_s.debug", QByteArray("\x7f" "ELF") + QByteArray(100, '\0'), true);
        QCOMPARE(propose_program_names(dir.path(), "Golf"), QStringList{"Golf.x86_64"});
        QVERIFY(propose_program_names(dir.path() + "/none", "Golf").isEmpty());
    }

    void creates_private_folders() {
        QTemporaryDir dir;
        const QString folder = dir.path() + "/logs";
        QVERIFY(create_private_folder(folder) && create_private_folder(folder));
        struct stat info {};
        QCOMPARE(::stat(folder.toUtf8().constData(), &info), 0);
        QCOMPARE(info.st_mode & 07777, 0700U);
        write_file(dir.path() + "/file", "x");
        QVERIFY(!create_private_folder(dir.path() + "/file") && !create_private_folder("relative"));
    }

    void cleans_lines() {
        QCOMPARE(clean_line(QStringLiteral("a\nb\x1b[31m\u202Ec")), QStringLiteral("a b [31m c"));
        QCOMPARE(clean_line(QString(500, 'x'), 10), QString(10, 'x') + "...");
    }
};

QTEST_GUILESS_MAIN(LauncherFilesTest)
#include "test_launcher_files.moc"

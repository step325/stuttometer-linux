#pragma once

// A temporary home with games and the fake programs, shared by the launcher tests.

#include <QtTest>

#include "linux/launcher/programs.hpp"

namespace launcher_test {

inline void write_file(const QString& path, const QByteArray& content) {
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

inline QByteArray read_file(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

inline stuttometer::launcher::Programs fake_programs() {
    return {QStringLiteral(STT_FAKE_STUTTOMETER), {QStringLiteral(STT_FAKE_STARTER), {QStringLiteral("--disable-internal-agent")}}};
}

// A folder of a game whose check gives this verdict: "none", "anti_cheat", "undetermined", "garbage", "hang", "slow".
inline QString add_game(const QString& home, const QString& id, const QString& name, const QByteArray& verdict) {
    const QString apps = home + "/.local/share/Steam/steamapps";
    write_file(apps + "/appmanifest_" + id + ".acf", "\"AppState\" { \"appid\" \"" + id.toUtf8() + "\" \"name\" \"" + name.toUtf8() +
               "\" \"StateFlags\" \"4\" \"installdir\" \"" + name.toUtf8() + "\" }");
    write_file(apps + "/common/" + name + "/fake_verdict", verdict);
    write_file(apps + "/common/" + name + "/" + QString(name).remove(' ') + ".exe", "x");
    return apps + "/common/" + name;
}

inline QByteArray report(const QByteArray& cause, double duration_ms, const QByteArray& time = "2026-12-24T20:15:30.120Z") {
    return "{\"schema_version\":\"1.6\",\"timestamp_utc\":\"" + time + "\",\"trigger\":{\"duration_ms\":" + QByteArray::number(duration_ms) +
           ",\"baseline_avg_ms\":6.9},\"diagnoses\":[{\"rank\":2,\"hypothesis\":\"other\"},{\"rank\":1,\"hypothesis\":\"" + cause + "\",\"confidence\":0.8}]}";
}

inline void clear_fake_settings() {
    for (const char* name : {"FAKE_LOG", "FAKE_CAPTURE", "FAKE_LINES", "FAKE_STARTER", "FAKE_DISCLAIMER"}) qunsetenv(name);
}

} // namespace launcher_test

// The stutters of a capture as lanes on one clock: order, folding, scale and time axis.
// Nearest existing test: test_launcher_answers. It ends where a report has been read; this begins there.
#include <QtTest>

#include "linux/launcher/trace_model.hpp"

using namespace stuttometer::launcher;

namespace {

constexpr qint64 START = 1'798'142'400'000;  // a full hour
constexpr qint64 MINUTE = 60'000;

ReportEntry stutter(const char* cause, double duration_ms, qint64 after_ms) {
    ReportEntry entry;
    entry.time = QDateTime::fromMSecsSinceEpoch(START + after_ms, QTimeZone::UTC);
    entry.duration_ms = duration_ms;
    entry.cause = QString::fromLatin1(cause);
    return entry;
}

} // namespace

class LauncherTraceTest : public QObject {
    Q_OBJECT

private slots:
    void puts_the_most_frequent_cause_first() {
        TraceModel model;
        model.begin(START);
        QVERIFY(model.lanes(5).empty() && model.total() == 0);
        QCOMPARE(model.add(stutter("disk_io_stall", 80, 1000)), 1);
        QCOMPARE(model.add(stutter("gpu_pipeline_stall", 30, 2000)), 2);
        QCOMPARE(model.add(stutter("gpu_pipeline_stall", 45, 3000)), 3);
        QCOMPARE(model.add(stutter("frame_pacing_judder", 20, 4000)), 4);
        const auto lanes = model.lanes(5);
        QCOMPARE(lanes.size(), size_t{3});
        QCOMPARE(lanes[0].cause, cause_label("gpu_pipeline_stall"));
        QCOMPARE(lanes[0].count, 2);
        QCOMPARE(lanes[0].longest_ms, 45.0);
        QCOMPARE(lanes[0].spikes[1].number, 3);
        QCOMPARE(lanes[1].cause, cause_label("disk_io_stall"));  // as many as the next one, but earlier
        QCOMPARE(model.total(), 4);
        model.begin(START);
        QVERIFY(model.lanes(5).empty() && model.total() == 0);
    }

    void folds_the_rest_into_one_lane() {
        TraceModel model;
        model.begin(START);
        for (const char* cause : {"a", "a", "a", "b", "b", "c", "d"}) model.add(stutter(cause, cause[0] == 'd' ? 90 : 20, 1000));
        QCOMPARE(model.lanes(4).size(), size_t{4});  // all of them fit
        const auto lanes = model.lanes(3);
        QCOMPARE(lanes.size(), size_t{3});
        QCOMPARE(lanes[0].cause, QStringLiteral("a"));
        QCOMPARE(lanes[1].cause, QStringLiteral("b"));
        QVERIFY(lanes[2].cause != "c" && lanes[2].cause != "d");
        QCOMPARE(lanes[2].count, 2);
        QCOMPARE(lanes[2].longest_ms, 90.0);
        QCOMPARE(lanes[2].spikes.size(), size_t{2});
    }

    void one_freeze_does_not_flatten_the_others() {
        TraceModel model;
        model.begin(START);
        model.add(stutter("a", 12, 1000));
        QCOMPARE(model.top_ms(), 50.0);  // a small stutter looks small
        for (int i = 0; i < 5; ++i) model.add(stutter("a", 40, 2000 + i));
        QCOMPARE(model.top_ms(), 50.0);
        model.add(stutter("a", 90, 3000));
        QCOMPARE(model.top_ms(), 80.0);  // twice the usual one
        model.add(stutter("a", 2400, 4000));
        QCOMPARE(model.top_ms(), 80.0);
        QCOMPARE(model.height(40), 0.5);
        QCOMPARE(model.height(2400), 1.0);
        QCOMPARE(model.height(0), 0.0);
    }

    void the_clock_covers_every_stutter() {
        TraceModel model;
        model.begin(START);
        QCOMPARE(model.end_ms(), START + MINUTE);
        model.advance(START + 10 * MINUTE);
        QCOMPARE(model.position(START), 0.0);
        QCOMPARE(model.position(START + 5 * MINUTE), 0.5);
        model.add(stutter("a", 20, 20 * MINUTE));  // the clock was set back in the meantime
        model.add(stutter("a", 20, -20 * MINUTE));
        QCOMPARE(model.start_ms(), START - 20 * MINUTE);
        QCOMPARE(model.end_ms(), START + 20 * MINUTE);
        QCOMPARE(model.position(START), 0.5);
    }

    void counts_a_stutter_without_a_time() {
        TraceModel model;
        model.begin(START);
        ReportEntry entry;
        entry.cause = "a";
        model.add(entry);
        QCOMPARE(model.lanes(3).front().count, 1);
        QVERIFY(model.lanes(3).front().spikes.empty());
        QCOMPARE(model.start_ms(), START);
    }

    void marks_round_times() {
        TraceModel model;
        model.begin(START + 30'000);
        model.advance(START + 21 * MINUTE);
        QCOMPARE(model.ticks(5, 0), (std::vector<qint64>{START + 5 * MINUTE, START + 10 * MINUTE, START + 15 * MINUTE, START + 20 * MINUTE}));
        // Half an hour beside UTC: round on the clock of the user, not on that of the report.
        model.advance(START + 100 * MINUTE);
        QCOMPARE(model.ticks(2, 5 * 3600 + 1800), (std::vector<qint64>{START + 30 * MINUTE, START + 90 * MINUTE}));
        model.advance(START + 2000 * 60 * MINUTE);
        QVERIFY(model.ticks(6, 0).size() <= 6);
        QVERIFY(model.ticks(0, 0).empty());
    }
};

QTEST_GUILESS_MAIN(LauncherTraceTest)
#include "test_launcher_trace.moc"

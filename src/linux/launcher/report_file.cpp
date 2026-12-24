#include "linux/launcher/report_file.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "linux/launcher/files.hpp"
#include "linux/launcher/strings.hpp"

namespace stuttometer::launcher {

namespace {

struct Cause {
    const char* identifier;
    const char* label;
};

constexpr Cause CAUSES[] = {
    {"dpc_isr_spike", text::CAUSE_INTERRUPTS},
    {"disk_io_stall", text::CAUSE_DISK},
    {"context_switch_interference", text::CAUSE_CPU},
    {"gpu_pipeline_stall", text::CAUSE_GPU},
    {"page_fault_stall", text::CAUSE_PAGE_FAULT},
    {"thermal_throttle", text::CAUSE_THERMAL},
    {"d3d12_shader_pso_compilation_stall", text::CAUSE_SHADER},
    {"virtual_memory_allocation_stall", text::CAUSE_ALLOCATION},
    {"low_memory_working_set_trim_stall", text::CAUSE_SWAP},
    {"physical_memory_allocation_latency", text::CAUSE_RECLAIM},
    {"frame_pacing_judder", text::CAUSE_JUDDER},
    {"unprofiled_hardware_or_smi_stall", text::CAUSE_HARDWARE},
    {"insufficient_evidence", text::CAUSE_UNKNOWN},
};

} // namespace

std::optional<ReportEntry> parse_report(std::string_view json) {
    const QJsonDocument document = QJsonDocument::fromJson(QByteArray(json.data(), static_cast<qsizetype>(json.size())));
    const QJsonObject root = document.object();
    if (!root["schema_version"].isString() || !root["trigger"].isObject() || !root["diagnoses"].isArray()) return std::nullopt;
    ReportEntry entry;
    entry.time = QDateTime::fromString(root["timestamp_utc"].toString(), Qt::ISODateWithMs);
    const QJsonObject trigger = root["trigger"].toObject();
    entry.duration_ms = trigger["duration_ms"].toDouble();
    entry.usual_ms = trigger["baseline_avg_ms"].toDouble();
    for (const QJsonValue& item : root["diagnoses"].toArray()) {
        const QJsonObject diagnosis = item.toObject();
        if (diagnosis["rank"].toInt() == 1) entry.cause = clean_line(diagnosis["hypothesis"].toString(), 80);
    }
    return entry;
}

QString cause_label(const QString& cause) {
    if (cause.isEmpty()) return say(text::CAUSE_UNKNOWN);
    for (const Cause& known : CAUSES) {
        if (cause == QLatin1String(known.identifier)) return say(known.label);
    }
    return cause;  // a newer program: its identifier says more than nothing
}

} // namespace stuttometer::launcher

#pragma once

#include <ostream>
#include <string>
#include <string_view>

#include "stuttometer/correlator.hpp"
#include "stuttometer/json_reporter.hpp"

namespace stuttometer::linux_port {

// Rewrites the readable texts of a report made by the shared correlator: summaries, driver
// modules, extra information and the blamed process. Hypothesis names, event types and all
// numbers stay as they are, because tools that read the reports depend on them.
void localize_report(DiagnosticReport& report);

// The console summary of the shared reporter with its labels and codes in Linux words. The
// reporter itself prints the same text on every platform.
void print_report_summary(const JsonReporter& reporter, const DiagnosticReport& report, std::ostream& out, bool redact);
std::string localize_console_summary(std::string_view text);

} // namespace stuttometer::linux_port

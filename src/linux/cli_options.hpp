#pragma once

#include <ostream>

namespace CLI {
class App;
}

namespace stuttometer::linux_port {

// Adapts the shared command line to Linux: descriptions, --run-as, --refresh-hz.
void adapt_options(CLI::App& app);

// After parsing: says which of the given options do nothing here.
void warn_about_options(const CLI::App& app, std::ostream& err);

} // namespace stuttometer::linux_port

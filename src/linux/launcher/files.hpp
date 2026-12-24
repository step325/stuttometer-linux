#pragma once

// Small helpers for files and texts that others wrote.

#include <optional>
#include <string>

#include <QString>

namespace stuttometer::launcher {

// A regular file up to 1 MiB; nullopt for anything else, a FIFO or a device included.
std::optional<std::string> read_small_file(const QString& path);

// One line fit for a label: no control characters, nothing that changes the direction of the text
// or hides a part of it, limited in length.
QString clean_line(const QString& text, qsizetype max_length = 300);

// True when the folder exists afterwards. A new one is readable by this user only; one that
// exists keeps its permissions.
bool create_private_folder(const QString& path);

} // namespace stuttometer::launcher

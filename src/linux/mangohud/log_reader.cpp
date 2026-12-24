#include "linux/mangohud/log_reader.hpp"

#include <cmath>
#include <cstring>

#include <sys/stat.h>
#include <unistd.h>

#include "stuttometer/privilege_utils.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr uint64_t NO_CHANGE = 0;
constexpr uint32_t DESCRIPTOR_BIAS = 2;  // -1, no file, becomes 1

uint64_t pack(uint32_t pid, int fd) noexcept {
    return static_cast<uint64_t>(pid) << 32 | (static_cast<uint32_t>(fd) + DESCRIPTOR_BIAS);
}
int unpack_descriptor(uint64_t packed) noexcept {
    return static_cast<int>(static_cast<uint32_t>(packed) - DESCRIPTOR_BIAS);
}

} // namespace

MangoHudLogReader::~MangoHudLogReader() {
    const uint64_t packed = pending_.load(std::memory_order_acquire);
    if (packed != NO_CHANGE) const UniqueFd unused(unpack_descriptor(packed));
}

void MangoHudLogReader::follow(uint32_t pid, UniqueFd file) noexcept {
    const uint64_t previous = pending_.exchange(pack(pid, file.release()), std::memory_order_acq_rel);
    if (previous != NO_CHANGE) const UniqueFd unused(unpack_descriptor(previous));
}

void MangoHudLogReader::adopt() noexcept {
    const uint64_t packed = pending_.exchange(NO_CHANGE, std::memory_order_acq_rel);
    if (packed == NO_CHANGE) return;
    file_.reset(unpack_descriptor(packed));
    pid_ = static_cast<uint32_t>(packed >> 32);
    offset_ = last_elapsed_ns_ = 0;
    used_ = 0;
    odd_rows_ = checked_rows_ = 0;
    is_live_ = drops_line_ = false;
    parser_ = {};
    clock_ = {};
    set_state(file_ ? LogState::CALIBRATING : LogState::NO_LOG);
}

// Rows older than the reader tell nothing about now. Their number has no limit, so they are not read.
void MangoHudLogReader::skip_backlog() noexcept {
    is_live_ = true;
    if (!parser_.has_header()) return set_state(LogState::INVALID);
    struct stat info {};
    if (fstat(file_.get(), &info) != 0 || static_cast<uint64_t>(info.st_size) <= offset_) return;
    offset_ = static_cast<uint64_t>(info.st_size);
    used_ = 0;
    drops_line_ = true;  // most likely in the middle of a row
}

void MangoHudLogReader::poll(Emit emit, void* context) noexcept {
    adopt();
    if (!file_ || state() == LogState::INVALID || state() == LogState::NOT_PER_FRAME) return;
    for (int i = 0; i < MAX_READS; ++i) {
        const size_t space = buffer_.size() - used_;
        const ssize_t count = pread(file_.get(), buffer_.data() + used_, space, static_cast<off_t>(offset_));
        if (count <= 0) return;
        const uint64_t read_ns = get_current_qpc();
        offset_ += static_cast<uint64_t>(count);
        used_ += static_cast<size_t>(count);
        split_lines(read_ns, emit, context);
        if (!is_live_) return skip_backlog();
        if (static_cast<size_t>(count) < space) return;
    }
}

void MangoHudLogReader::split_lines(uint64_t read_ns, Emit emit, void* context) noexcept {
    std::string_view text(buffer_.data(), used_);
    for (size_t end = text.find('\n'); end != std::string_view::npos; end = text.find('\n')) {
        if (!drops_line_) on_line(text.substr(0, end), read_ns, emit, context);
        drops_line_ = false;
        text.remove_prefix(end + 1);
    }
    if (drops_line_ || text.size() > MangoHudParser::MAX_LINE_BYTES) {
        drops_line_ = true;
        text = {};
    }
    if (!text.empty()) std::memmove(buffer_.data(), text.data(), text.size());
    used_ = text.size();
}

// The time between two rows is the frame time that the row states, when there is a row for every frame.
bool MangoHudLogReader::check_cadence(const MangoHudRow& row) noexcept {
    if (last_elapsed_ns_ != 0) {
        const double interval_ms = static_cast<double>(row.elapsed_ns - last_elapsed_ns_) / 1e6;
        ++checked_rows_;
        if (std::abs(interval_ms - row.frametime_ms) > 0.25 * row.frametime_ms + 0.2) ++odd_rows_;
    }
    return odd_rows_ * 2 <= checked_rows_;
}

void MangoHudLogReader::on_line(std::string_view line, uint64_t read_ns, Emit emit, void* context) noexcept {
    MangoHudRow row;
    if (parser_.parse(line, row) != MangoHudParser::Line::ROW || !is_live_) return;
    if (row.elapsed_ns <= last_elapsed_ns_ || state() == LogState::NOT_PER_FRAME) return;
    if (row.elapsed_ns > read_ns) return;  // longer than the system runs
    clock_.observe(row.elapsed_ns, read_ns);
    if (state() == LogState::CALIBRATING) {
        const bool is_per_frame = check_cadence(row);
        if (clock_.is_ready()) set_state(is_per_frame ? LogState::READING : LogState::NOT_PER_FRAME);
        last_elapsed_ns_ = row.elapsed_ns;
        return;
    }
    last_elapsed_ns_ = row.elapsed_ns;
    // The log names no thread and no processor: 0 and the highest number stand for "unknown".
    stt_event event{};
    event.kind = STT_KIND_PRESENT;
    event.ts_ns = clock_.to_monotonic(row.elapsed_ns);
    event.pid = pid_;
    event.cpu = UINT32_MAX;
    event.c = STT_API_VK_PRESENT;
    emit(context, event);
}

} // namespace stuttometer::linux_port

#include "view/diagnostics_log.hpp"

#include <algorithm>
#include <fstream>
#include <string>

#include "core/error.hpp"

namespace eh::view {

namespace {

void split(const std::string& line, std::vector<std::string>& out) {
    out.clear();
    std::size_t start = 0;
    for (;;) {
        const std::size_t comma = line.find(',', start);
        out.push_back(line.substr(start, comma - start));
        if (comma == std::string::npos) return;
        start = comma + 1;
    }
}

}  // namespace

DiagnosticsLog DiagnosticsLog::load(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) throw IoError("cannot read: " + path.string());
    std::string line;
    if (!std::getline(in, line)) throw IoError("empty diagnostics file: " + path.string());
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::vector<std::string> fields;
    split(line, fields);
    const std::size_t columns = fields.size();
    auto find = [&](const char* name) -> std::optional<std::size_t> {
        const auto it = std::find(fields.begin(), fields.end(), name);
        if (it == fields.end()) return std::nullopt;
        return static_cast<std::size_t>(it - fields.begin());
    };
    const auto step = find("step"), drift = find("energy_drift"), bodies = find("bodies");
    const auto ratio = find("d_over_rs"), speed = find("v_over_c");
    if (!step || !drift || !bodies) {
        throw IoError("diagnostics file lacks a step, energy_drift or bodies column: " + path.string());
    }

    DiagnosticsLog log;
    std::size_t line_number = 1;
    while (std::getline(in, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        split(line, fields);
        const auto bad = [&] {
            return IoError(path.string() + ":" + std::to_string(line_number) + ": malformed diagnostics row");
        };
        if (fields.size() != columns) throw bad();
        DiagnosticsRow row;
        try {
            row.step = std::stoull(fields[*step]);
            row.energy_drift = std::stod(fields[*drift]);
            row.bodies = std::stoull(fields[*bodies]);
            if (ratio) row.d_over_rs = std::stod(fields[*ratio]);
            if (speed) row.v_over_c = std::stod(fields[*speed]);
        } catch (const std::logic_error&) {
            throw bad();
        }
        if (!log.rows_.empty() && row.step < log.rows_.back().step) throw bad();
        log.rows_.push_back(row);
    }
    return log;
}

const DiagnosticsRow* DiagnosticsLog::at(std::uint64_t step) const {
    const auto it = std::upper_bound(rows_.begin(), rows_.end(), step,
                                     [](std::uint64_t s, const DiagnosticsRow& r) { return s < r.step; });
    return it == rows_.begin() ? nullptr : &*(it - 1);
}

std::uint64_t DiagnosticsLog::merges_at(std::uint64_t step) const {
    const DiagnosticsRow* row = at(step);
    if (!row || row->bodies > rows_.front().bodies) return 0;
    return rows_.front().bodies - row->bodies;
}

}  // namespace eh::view

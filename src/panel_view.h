#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>

namespace zfm {
// The cursor and the top row are independent. Changing the cursor inside
// the visible area must not move any row under the mouse pointer.
struct PanelView {
    size_t top = 0;
    size_t scroll(size_t cursor, size_t count, size_t rows) {
        if (!rows || !count) return top = 0;
        cursor = std::min(cursor, count - 1);
        top = std::min(top, count > rows ? count - rows : 0);
        if (cursor < top) top = cursor;
        else if (cursor - top >= rows) top = cursor - rows + 1;
        return top;
    }

    // Scroll the list, retaining the current file until it leaves the viewport.
    void wheel(size_t& cursor, size_t count, size_t rows, int steps) {
        if (!rows || !count || !steps) return;
        const auto limit = count > rows ? count - rows : 0;
        top = std::min(top, limit);
        const size_t distance = 3 * size_t(steps < 0 ? -int64_t(steps) : steps);
        if (steps < 0) top -= std::min(distance, top);
        else top += std::min(distance, limit - top);
        cursor = std::clamp(cursor, top, top + std::min(count, rows) - 1);
    }

    using Clock = std::chrono::steady_clock;
    Clock::time_point expires{};
    std::filesystem::space_info disk{};
    void invalidateSpace() { expires = {}; }
    const std::filesystem::space_info& space(const std::filesystem::path& path) {
        if (Clock::now() >= expires) {
            std::error_code ec;
            disk = std::filesystem::space(path, ec);
            if (ec) disk = {};
            expires = Clock::now() + std::chrono::seconds(3);
        }
        return disk;
    }
};

inline std::string spaceAmount(std::uintmax_t bytes, bool ru, bool shortForm = false) {
    constexpr const char* labels[][5] = {
        {"B","KB","MB","GB","TB"}, {"Б","КБ","МБ","ГБ","ТБ"}
    };
    unsigned unit = 0;
    std::uintmax_t scale = 1;
    while (unit < 4 && bytes / scale >= 1024) { scale *= 1024; ++unit; }
    // Only the remainder is multiplied, so very large volumes cannot overflow.
    auto whole = bytes / scale;
    auto fraction = ((bytes % scale) * 100 + scale / 2) / scale;
    if (fraction == 100) { ++whole; fraction = 0; }
    if (whole == 1024 && unit < 4) { ++unit; whole = 1; }
    std::string value = std::to_string(whole);
    if (fraction) value += std::string(fraction < 10 ? ".0" : ".") + std::to_string(fraction);
    return value + (shortForm ? "" : " ") + labels[ru][unit];
}
}

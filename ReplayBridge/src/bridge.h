#pragma once
#include "wire.h"
#include <cstdint>
#include <vector>
#include <string>
#include <filesystem>
#include <functional>
#include <span>
#include <stdexcept>
namespace rb {
using Bytes = std::vector<uint8_t>;
using View = std::span<const uint8_t>;
struct Stats {
    uint64_t packets{}, kept{}, skipped{}, items{}, custom{}, pruned{}, blocks{}, chunks{}, aux{}, ticks{},
        inputBytes{}, outputBytes{}, reused{}, inventoryEvents{}, unparsed{};
};
using Progress = std::function<bool(int, const std::wstring &)>; // percent 0..100, false to cancel
Stats convert(const std::filesystem::path &input, const std::filesystem::path &output,
              Progress progress); // throws std::runtime_error UTF-8, refuses existing output
bool cleanTag(View src, Bytes& out, Stats& stats);
bool cleanItems(uint32_t id, View body, Bytes &out, Stats &stats, unsigned entityKind=UINT32_MAX);
bool splitInventory(View rawBody, std::vector<Bytes> &slots, Stats &stats);
bool cleanWorld(uint32_t id, View body, Bytes &out, Stats &stats, unsigned expectedSections = 0, const Wire& wire = protocols[5]);
int gui(const std::wstring &initialFile);
} // namespace rb

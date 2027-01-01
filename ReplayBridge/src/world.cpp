#include "bridge.h"
#include <algorithm>
#include <array>
#include <bit>

namespace rb {
namespace {
// Per-call wire profile: registry bounds differ across 1.21.x.
constexpr unsigned maxSections = 24;

[[noreturn]] void fail(const char* message) {
    throw std::runtime_error(std::string("区块或方块数据异常：") + message);
}

struct Reader {
    View rest;
    View take(size_t n) {
        if (n > rest.size()) fail("数据截断");
        const auto bytes = rest.first(n);
        rest = rest.subspan(n);
        return bytes;
    }
    uint8_t byte() { return take(1)[0]; }
    uint64_t fixed(size_t n) {
        uint64_t v = 0;
        for (uint8_t b : take(n)) v = (v << 8) | b;
        return v;
    }
    uint64_t varLong() {
        uint64_t v = 0;
        for (unsigned shift = 0; shift <= 63; shift += 7) {
            const uint8_t b = byte();
            if (shift == 63 && b > 1) fail("VarLong 溢出");
            v |= uint64_t(b & 127) << shift;
            if (!(b & 128)) return v;
        }
        fail("VarLong 过长");
    }
    uint32_t var() {
        const size_t before = rest.size();
        const auto v = varLong();
        if (v > UINT32_MAX || before - rest.size() > 5) fail("VarInt 溢出");
        return static_cast<uint32_t>(v);
    }
};

void append(Bytes& dst, View src) { dst.insert(dst.end(), src.begin(), src.end()); }
void putVar(Bytes& dst, uint64_t v) {
    while (v >= 128) {
        dst.push_back(static_cast<uint8_t>(v | 128));
        v >>= 7;
    }
    dst.push_back(static_cast<uint8_t>(v));
}
void putLong(Bytes& dst, uint64_t v) {
    for (int i = 56; i >= 0; i -= 8) dst.push_back(static_cast<uint8_t>(v >> i));
}

// Block entity NBT is never forwarded. Walk it just far enough to locate light
// data; skip arrays without allocating, and bound recursion and list iteration.
void skipNbt(Reader& src, unsigned type, unsigned depth) {
    if (depth > 64) fail("方块实体 NBT 嵌套过深");
    constexpr unsigned widths[] = {0, 1, 2, 4, 8, 4, 8};
    if (type >= 1 && type <= 6) { src.take(widths[type]); return; }
    switch (type) {
    case 7: case 11: case 12: {
        const size_t n = src.fixed(4);
        src.take(n * (type == 7 ? 1 : type == 11 ? 4 : 8));
        break;
    }
    case 8: src.take(src.fixed(2)); break;
    case 9: {
        const unsigned child = src.byte();
        const size_t n = src.fixed(4);
        if (child > 12 || (!child && n) || n > src.rest.size()) fail("方块实体 NBT 列表无效");
        if (child <= 6) src.take(n * widths[child]);
        else for (size_t i = 0; i < n; ++i) skipNbt(src, child, depth + 1);
        break;
    }
    case 10:
        while (const unsigned child = src.byte()) {
            src.take(src.fixed(2)); // name
            skipNbt(src, child, depth + 1);
        }
        break;
    default: fail("方块实体 NBT 类型无效");
    }
}

uint32_t sanitize(const Wire& wire, uint64_t state, uint64_t& replaced, unsigned cells = 1) {
    if (state <= wire.lastState) return static_cast<uint32_t>(state);
    replaced += cells;
    return 0;
}
bool isAir(const Wire& wire, uint32_t state) { return !state || state == wire.air || state == wire.air+1; }

// There is no long-count prefix in 772. Entries never cross a 64-bit word;
// the low bits hold the first cell. Dedup before remapping, preserving bit
// width so every index remains representable (including unused palette slots).
unsigned container(const Wire& wire, Reader& src, Bytes& dst, bool biome, uint64_t& replaced) {
    const unsigned size = biome ? 64 : 4096;
    const unsigned bits = src.byte();
    dst.push_back(static_cast<uint8_t>(bits));
    if (!bits) {
        auto id = src.var();
        if (biome && id >= wire.biomes) fail("单值生物群系超出原版范围");
        if (!biome) id = sanitize(wire, id, replaced, size);
        putVar(dst, id);
        if (wire.protocol < 770) { if (src.var() != 0) fail("单值调色板含冗余数据"); putVar(dst,0); }
        return isAir(wire, id) ? 0 : size;
    }
    const bool direct = bits == (biome ? (wire.biomes==64 ? 6u : 7u) : 15u);
    if (!direct && (bits < (biome ? 1u : 4u) || bits > (biome ? 3u : 8u)))
        fail(biome ? "生物群系位宽无效" : "方块状态位宽无效");

    std::array<uint32_t, 256> original, palette;
    std::array<unsigned, 256> remap;
    unsigned count = 0, unique = 0;
    if (!direct) {
        count = src.var();
        if (!count || count > (1u << bits)) fail("调色板长度无效");
        for (unsigned i = 0; i < count; ++i) {
            const auto id = original[i] = src.var();
            if (biome && id >= wire.biomes) fail("生物群系调色板超出原版范围");
            const uint32_t value = id > wire.lastState ? 0 : id;
            unsigned j = 0;
            while (j < unique && palette[j] != value) ++j;
            if (j == unique) palette[unique++] = value;
            remap[i] = j;
        }
        putVar(dst, unique);
        for (unsigned i = 0; i < unique; ++i) putVar(dst, palette[i]);
    }

    const unsigned width = 64 / bits, mask = (1u << bits) - 1;
    if (wire.protocol < 770) {
        auto words = src.var();
        if (words != (size + width - 1) / width) fail("区段长整型数组长度错误");
        putVar(dst,words);
    }
    unsigned nonAir = 0;
    for (unsigned first = 0; first < size; first += width) {
        const uint64_t packed = src.fixed(8);
        uint64_t result = 0;
        const unsigned n = std::min(width, size - first);
        for (unsigned i = 0; i < n; ++i) {
            const unsigned shift = i * bits;
            const unsigned index = static_cast<unsigned>(packed >> shift) & mask;
            if (!direct && index >= count) fail("调色板索引越界");
            auto id = direct ? index : original[index];
            if (biome) {
                if (id >= wire.biomes) fail("生物群系直接索引超出原版范围");
            } else {
                id = sanitize(wire, id, replaced);
                if (!isAir(wire, id)) ++nonAir;
            }
            result |= uint64_t(direct ? id : remap[index]) << shift;
        }
        putLong(dst, result);
    }
    return nonAir;
}

void lights(Reader& src, unsigned sections) {
    // A layer above and below the world are legal in addition to its sections.
    std::array<uint64_t, 4> masks{};
    for (auto& m : masks) {
        const auto words = src.var();
        if (words > 1) fail("光照掩码过长");
        if (words) m = src.fixed(8);
        if (m >> (sections + 2)) fail("光照掩码超出维度高度");
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (masks[i] & masks[i+2]) fail("光照掩码与空层掩码冲突");
        const auto count = src.var();
        if (count != static_cast<unsigned>(std::popcount(masks[i]))) fail("光照数组数量错误");
        for (unsigned j = 0; j < count; ++j) {
            if (src.var() != 2048) fail("光照层应为 2048 字节");
            src.take(2048);
        }
    }
}

void chunk(const Wire& wire, Reader& src, Bytes& dst, Stats& changes, unsigned expected) {
    const auto original = src.rest;
    src.take(8); // x, z
    if (wire.protocol < 770) {
        if (src.byte() != 10) fail("缺少高度图");
        skipNbt(src,10,0);
    }
    const auto heightMaps = wire.protocol < 770 ? 0u : src.var();
    if (heightMaps > 6) fail("高度图数量异常");
    unsigned seen = 0, largest = 0;
    for (unsigned i = 0; i < heightMaps; ++i) {
        const unsigned type = src.var();
        // Both 256- and 384-block dimensions need 9 bits per column.
        if (type > 5 || (seen & (1u << type)) || src.var() != 37) fail("高度图类型或长度异常");
        seen |= 1u << type;
        for (unsigned col = 0; col < 256; col += 7) {
            auto word = src.fixed(8);
            for (unsigned j = 0; j < 7 && col+j < 256; ++j, word >>= 9)
                largest = std::max(largest, static_cast<unsigned>(word & 511));
        }
    }
    append(dst, original.first(original.size() - src.rest.size()));

    const auto length = src.var();
    if (length > 2 * 1024 * 1024) fail("区段数据过长");
    Reader sections{src.take(length)};
    Bytes encoded;
    encoded.reserve(length);
    unsigned count = 0;
    while (!sections.rest.empty()) {
        if (++count > maxSections) fail("区段数量过多");
        sections.take(2); // Never trust the old non-air count, even on unchanged palettes.
        const size_t at = encoded.size();
        encoded.resize(at + 2);
        const unsigned nonAir = container(wire, sections, encoded, false, changes.blocks);
        encoded[at] = static_cast<uint8_t>(nonAir >> 8);
        encoded[at + 1] = static_cast<uint8_t>(nonAir);
        container(wire, sections, encoded, true, changes.blocks);
    }
    if (count != 16 && count != 24) fail("非原版区段数量，应为 16 或 24");
    if (expected && count != expected) fail("区块高度与当前维度不符");
    if (largest > count * 16) fail("高度图超出维度范围");
    putVar(dst, encoded.size());
    append(dst, encoded);

    const auto entities = src.var();
    if (entities > 4096 * count || entities > src.rest.size() / 5) fail("方块实体数量异常");
    putVar(dst,entities);
    for (unsigned i = 0; i < entities; ++i) {
        auto start = src.rest;
        src.take(3); // packed x/z and signed y
        src.var();   // type
        append(dst, start.first(start.size()-src.rest.size()));
        start=src.rest;
        const auto tag = src.byte();
        if (tag && tag != 10) fail("方块实体 NBT 根类型异常");
        if (tag) skipNbt(src, tag, 0);
        Bytes safe;
        if (!cleanTag(start.first(start.size()-src.rest.size()),safe,changes)) fail("方块实体物品清理失败");
        append(dst,safe);
    }
    const auto tail = src.rest;
    lights(src, count);
    append(dst, tail);
    changes.aux += entities;
    ++changes.chunks;
}
} // namespace

bool cleanWorld(uint32_t id, View body, Bytes& out, Stats& stats, unsigned expectedSections, const Wire& wire) {
    Reader src{body};
    Bytes dst;
    Stats changes{};
    switch (id) {
    case 0x06: {
        append(dst,src.take(8)); putVar(dst,src.var());
        Bytes safe;
        if (!cleanTag(src.rest,safe,changes)) fail("无法清理方块实体更新");
        append(dst,safe); src.take(src.rest.size()); ++changes.aux; break;
    }
    case 0x08: // block update
        append(dst, src.take(8));
        putVar(dst, sanitize(wire, src.var(), changes.blocks));
        break;
    case 0x4d: { // section blocks update: VarLong records, local position in low 12 bits
        append(dst, src.take(8));
        const auto count = src.var();
        if (count > 4096) fail("多方块更新数量过多");
        putVar(dst, count);
        for (unsigned i = 0; i < count; ++i) {
            const auto record = src.varLong();
            const auto state = sanitize(wire, record >> 12, changes.blocks);
            putVar(dst, (uint64_t(state) << 12) | (record & 4095));
        }
        break;
    }
    case 0x27:
        chunk(wire, src, dst, changes, expectedSections);
        break;
    case 0x2a:
        src.var(); src.var(); // signed chunk x and z, encoded as VarInt
        lights(src, expectedSections ? expectedSections : maxSections);
        append(dst, body);
        break;
    default: return false;
    }
    if (!src.rest.empty()) fail("封包末尾有多余数据");
    // Commit only after full validation, even if out owns body.
    out.swap(dst);
    stats.blocks += changes.blocks;
    stats.chunks += changes.chunks;
    stats.aux += changes.aux;
    stats.custom+=changes.custom; stats.pruned+=changes.pruned; stats.items+=changes.items;
    return true;
}
} // namespace rb

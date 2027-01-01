// Standalone C++20 test. Compile with src/world.cpp; no replay or ZIP library needed.
#include "../src/bridge.h"
#include <iostream>

namespace {
using namespace rb;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("check failed: " #expr); } while (0)

void add(Bytes& b, const Bytes& v) { b.insert(b.end(), v.begin(), v.end()); }
void var(Bytes& b, uint64_t n) {
    for (; n > 127; n >>= 7) b.push_back(uint8_t(128 | (n & 127)));
    b.push_back(uint8_t(n));
}
void word(Bytes& b, uint64_t n) {
    for (int i = 56; i >= 0; i -= 8) b.push_back(uint8_t(n >> i));
}

// Protocol 772 has no long-count prefix. Use explicit 16-section chunks.
Bytes chunk(const Bytes& blocks, unsigned nonAir, const Bytes& biomes = {0, 64},
            const Bytes& entities = {0}, const Bytes& lights = Bytes(6)) {
    Bytes sections{uint8_t(nonAir >> 8), uint8_t(nonAir)};
    add(sections, blocks); add(sections, biomes);
    sections.resize(sections.size() + 15 * 6);
    Bytes out(9); // x, z and no height maps
    var(out, sections.size()); add(out, sections);
    add(out, entities); add(out, lights);
    return out;
}
void expect(uint32_t id, const Bytes& body, const Bytes& expected,
            uint64_t cells = 0, uint64_t entities = 0) {
    Stats stats{};
    Bytes result{0xff};
    CHECK(cleanWorld(id, body, result, stats));
    CHECK(result == expected);
    CHECK(stats.chunks == (id == 0x27) && stats.blocks == cells && stats.aux == entities);
    Stats second{};
    CHECK(cleanWorld(id, result, result, second)); // aliased input and output
    CHECK(result == expected && !second.blocks && second.aux == entities);
}
void reject(uint32_t id, View body) {
    Stats stats{};
    Bytes result{123};
    try { cleanWorld(id, body, result, stats); }
    catch (const std::runtime_error& e) {
        CHECK(*e.what() && !stats.chunks && !stats.blocks && !stats.aux);
        CHECK(result == Bytes{123});
        return;
    }
    throw std::runtime_error("invalid world packet accepted");
}

void palettes() {
    Bytes single{0}; var(single, 27946);
    expect(0x27, chunk(single, 4096), chunk({0, 0}, 0), 4096);
    for (unsigned id : {0, 1, 14013, 14014, 27945}) {
        Bytes palette{0}; var(palette, id);
        expect(0x27, chunk(palette, 65535), chunk(palette, (id == 1 || id == 27945) ? 4096 : 0));
    }
    // Duplicate air plus unused bad entries; one bad reference and two good
    // non-air references, one in the final partially-filled word.
    for (unsigned bits = 4; bits <= 8; ++bits) {
        Bytes src{uint8_t(bits), 6, 0};
        var(src, 27946); add(src, {0, 1, 1}); var(src, 32767);
        Bytes dst{uint8_t(bits), 2, 0, 1};
        const unsigned width = 64 / bits;
        const unsigned words = (4096 + width - 1) / width;
        word(src, 1 | (2ull << bits) | (4ull << (2 * bits)));
        word(dst, 1ull << (2 * bits));
        src.resize(src.size() + (words - 2) * 8);
        dst.resize(dst.size() + (words - 2) * 8);
        const unsigned last = (4095 % width) * bits;
        word(src, 3ull << last); word(dst, 1ull << last);
        expect(0x27, chunk(src, 3), chunk(dst, 2), 1);
        src.back() = 6;
        reject(0x27, chunk(src, 3));
    }

    Bytes direct{15}, clean{15};
    const uint64_t valid = (14013ull << 15) | (27945ull << 30);
    word(direct, 27946 | valid | (32767ull << 45)); word(clean, valid);
    direct.resize(1 + 1024 * 8); clean.resize(direct.size());
    Bytes biomes{7}; word(biomes, 64); biomes.resize(1 + 8 * 8);
    expect(0x27, chunk(direct, 3, biomes), chunk(clean, 1, biomes), 2);
    biomes[8] = 65;
    reject(0x27, chunk(direct, 3, biomes));
    reject(0x27, chunk({0, 1}, 4096, {0, 65}));
    reject(0x27, chunk({0, 1}, 4096, {1, 1, 65}));
    reject(0x27, chunk({0, 1}, 4096, {1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1}));
    reject(0x27, chunk({0, 1}, 4096, {4}));
    reject(0x27, chunk({9}, 0));
    reject(0x27, chunk({4, 0}, 0));
    reject(0x27, chunk({4, 17}, 0));
}

void metadata() {
    // Two entities: a nameless compound with a list of compounds, and null NBT.
    const Bytes entities{2, 0, 0, 64, 5, 10, 9, 0, 1, 65, 10, 0, 0, 0, 1,
                         7, 0, 1, 66, 0, 0, 0, 2, 42, 99, 0, 0, 1, 0, 32, 2, 0};
    const auto src = chunk({0, 1}, 12, {0, 2}, entities);
    expect(0x27, src, chunk({0, 1}, 4096, {0, 2}, entities), 0, 2);
    for (size_t i = 0; i < src.size(); ++i) reject(0x27, View(src).first(i));
    Bytes extra = src; extra.push_back(0);
    reject(0x27, extra);
    reject(0x27, chunk({0, 0}, 0, {0, 2}, {1, 1, 0, 0, 1, 10, 9, 0, 0, 0, 0, 0, 0, 1, 0}));
    reject(0x27, chunk({0, 0}, 0, {0, 2}, {1, 1, 0, 0, 1, 10, 7, 0, 0, 255, 255, 255, 255}));
    Bytes map(8); add(map, {1, 1, 37}); map.resize(map.size() + 37 * 8);
    auto flat = chunk({0, 0}, 0);
    map.insert(map.end(), flat.begin() + 9, flat.end());
    expect(0x27, map, map);
    map[17] = 1; map[18] = 1; // height 257 in a 16-section world
    reject(0x27, map);
    map[10] = 36;
    reject(0x27, map);
    flat[9] = 90; flat.resize(flat.size() - 6);
    reject(0x27, flat); // 15 sections
}

void lightUpdates() {
    Bytes light{1}; word(light, 1ull << 17); add(light, {0, 0, 0, 1});
    var(light, 2048); light.resize(light.size() + 2048, 55); light.push_back(0);
    Bytes coords; var(coords, UINT32_MAX); var(coords, 1024);
    Bytes update = coords; add(update, light);
    expect(0x2a, update, update);
    auto full = chunk({0, 0}, 0, {0, 1}, {0}, light);
    expect(0x27, full, full);
    light[6] = 4; // bit 18 exceeds height+2 for this chunk
    reject(0x27, chunk({0, 0}, 0, {0, 1}, {0}, light));
    update[coords.size() + 5] = 4; // bit 26 even outside overworld
    reject(0x2a, update);
    update[coords.size() + 5] = 0; update[coords.size() + 12] = 0;
    reject(0x2a, update); // nonzero mask with absent array
    update[coords.size() + 12] = 1; update[coords.size() + 13] = 129;
    reject(0x2a, update); // 2049-byte layer
    Bytes conflict{0, 0, 1}; word(conflict, 1); add(conflict, {0, 1});
    word(conflict, 1); add(conflict, {0, 0, 0});
    reject(0x2a, conflict);
}

void updates() {
    Bytes original(8, 7), expected = original;
    var(original, 27946); var(expected, 0);
    expect(0x08, original, expected, 1);
    original.resize(8); var(original, 27945);
    expect(0x08, original, original);
    original.resize(8); add(original, {128, 128, 128, 128, 128, 0});
    reject(0x08, original);
    original.resize(8); expected.resize(8);
    var(original, 3); var(expected, 3);
    var(original, (27945ull << 12) | 23); var(expected, (27945ull << 12) | 23);
    var(original, (27946ull << 12) | 0xabc); var(expected, 0xabc);
    var(original, UINT64_MAX); var(expected, 4095);
    expect(0x4d, original, expected, 2);
    original.back() = 2; reject(0x4d, original);
    original.resize(8); var(original, 4097); reject(0x4d, original);
    Stats stats{};
    reject(0x06, {});
    Bytes be(9); add(be,{10,0});
    expect(0x06,be,be,0,1);
    CHECK(!cleanWorld(0x03, {}, expected, stats));
}
} // namespace

int main() {
    try {
        palettes(); metadata(); lightUpdates(); updates();
        std::cout << "world_test: PASS\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}

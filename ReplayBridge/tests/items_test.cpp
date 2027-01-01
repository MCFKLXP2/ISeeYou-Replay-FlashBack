#include "../src/bridge.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string_view>

namespace {
using namespace rb;
#define EXPECT(cond) do { if (!(cond)) { std::fprintf(stderr, "failed at line %d: %s\n", __LINE__, #cond); std::abort(); } } while (false)

Bytes cat(std::initializer_list<Bytes> parts) {
    Bytes dst;
    for (const auto& p : parts) dst.insert(dst.end(), p.begin(), p.end());
    return dst;
}

Bytes word(std::string_view s) {
    EXPECT(s.size() <= 65535);
    Bytes b{uint8_t(s.size() >> 8), uint8_t(s.size())};
    b.insert(b.end(), s.begin(), s.end()); return b;
}
Bytes field(uint8_t type, std::string_view key, const Bytes& data) {
    return cat({{type}, word(key), data});
}
Bytes list(std::string_view key, std::initializer_list<Bytes> values) {
    EXPECT(values.size() < 256);
    return field(9, key, cat({{10, 0, 0, 0, uint8_t(values.size())}, cat(values)}));
}
Bytes item(std::string_view id, const Bytes& components) {
    // Deliberately place the id after the recursively nested components.
    return cat({field(10, "components", cat({components, {0}})),
                field(3, "count", {0, 0, 0, 1}), field(8, "id", word(id)), {0}});
}
void rejectTag(const Bytes& body) {
    Stats stats; stats.items = 7; Bytes out{42};
    EXPECT(!cleanTag(body, out, stats));
    EXPECT(out.empty() && stats.items == 7 && !stats.custom && !stats.pruned);
}
Stats verifyTag(const Bytes& body, const Bytes& expected) {
    Stats stats, second; Bytes out, again;
    EXPECT(cleanTag(body, out, stats) && out == expected);
    EXPECT(cleanTag(out, again, second) && again == out && !second.custom && !second.pruned);
    for (size_t n = 0; n < body.size(); ++n) rejectTag(Bytes(body.begin(), body.begin() + n));
    rejectTag(cat({body, {0}}));
    return stats;
}

void reject(uint32_t id, const Bytes& body) {
    Stats stats; Bytes out{42};
    EXPECT(!cleanItems(id, body, out, stats));
    EXPECT(out.empty() && !stats.items && !stats.custom && !stats.pruned && !stats.blocks);
}

Stats verify(uint32_t id, const Bytes& body, const Bytes& expected) {
    Stats stats, second; Bytes out, repeat;
    EXPECT(cleanItems(id, body, out, stats));
    EXPECT(out == expected);
    EXPECT(cleanItems(id, out, repeat, second));
    EXPECT(out == repeat && !second.custom && !second.pruned && !second.blocks);
    // Every strict prefix is malformed, including a partial final slot.
    for (size_t n = 0; n < body.size(); ++n) reject(id, Bytes(body.begin(), body.begin() + n));
    reject(id, cat({body, {0}}));
    return stats;
}

void testSlots() {
    // Anonymous compound with an untrusted byte array (not a text-marker search).
    const Bytes custom{0, 10, 7, 0, 1, 'x', 0, 0, 0, 4, 0xff, 0, 1, 0, 0};
    const Bytes safe{3, 0x81, 1, 10, 1, 5, 3, 35, 0, 1, 2, 3};
    const auto raw = cat({{2, 0xa0, 7, 4, 1}, custom, safe, {18}});
    const auto clean = cat({{2, 0xa0, 7, 3, 1}, safe, {18}});
    auto s = verify(0x59, raw, clean);
    EXPECT(s.items == 1 && s.custom == 1 && !s.pruned);
    verify(0x65, cat({{40}, raw}), cat({{40}, clean}));
    reject(0x66, cat({{40}, raw}));
    reject(0x65, cat({{41}, raw}));
    const Bytes hdr{0, 0x85, 0x01, 0, 12};
    verify(0x14, cat({hdr, raw}), cat({hdr, clean}));
    const Bytes eq{0x80, 1, 0x80};
    verify(0x5f, cat({eq, raw, {5, 0}}), cat({eq, clean, {5, 0}}));
    reject(0x5f, cat({eq, raw, {0, 0}})); // duplicate equipment slot
    auto inv = cat({{0, 42, 2, 0}, raw, raw});
    verify(0x12, inv, cat({{0, 42, 2, 0}, clean, clean}));
    std::vector<Bytes> slots; Stats stats;
    EXPECT(splitInventory(inv, slots, stats));
    EXPECT(slots.size() == 2 && slots[0] == Bytes{0} && slots[1] == clean);
    EXPECT(stats.items == 2 && stats.custom == 2);
    inv[0] = 1;
    EXPECT(!splitInventory(inv, slots, stats) && slots.empty());
    inv[0] = 0; inv.pop_back();
    EXPECT(!splitInventory(inv, slots, stats) && slots.empty() && stats.items == 2);
    // All four recursive component forms: root + 3 nested survive; nested level 4 is removed.
    for (uint8_t type : Bytes{22, 40, 41, 66}) {
        Bytes parent{1, 3, 2, 0, type};
        if (type != 22) parent.push_back(1);
        auto deep = cat({parent, {1, 4, 3, 0, 66, 2, 0}, raw, custom, {4, 18, 1}});
        auto expected = cat({parent, {1, 4, 2, 0, 66, 2, 0}, clean, {4, 18, 1}});
        s = verify(0x59, deep, expected);
        EXPECT(s.items == 3 && s.custom == 2 && !s.pruned);
        const Bytes outer{1, 1, 1, 0, 66, 1, 1, 2, 1, 0, 41, 1};
        auto fourth = cat({outer, parent, raw, {3, 1}});
        Bytes third{1, 3, uint8_t(type == 22 ? 1 : 2), 0};
        if (type != 22) third = cat({third, {type}, type == 66 ? Bytes{1, 0} : Bytes{0}});
        s = verify(0x59, fourth, cat({outer, parent, clean, {3, 1}}));
        EXPECT(s.items == 4 && s.custom == 1 && !s.pruned);
        const Bytes wrapper{1, 1, 1, 0, 66, 1};
        s = verify(0x59, cat({wrapper, fourth}), cat({wrapper, outer, third, {3, 1}}));
        EXPECT(s.items == 5 && s.custom == 1 && s.pruned == 1);
    }
    verify(0x59, {1, 1, 1, 0, 66, 2, 0, 1, 2, 0, 0}, {1, 1, 1, 0, 66, 2, 0, 1, 2, 0, 0});
    reject(0x59, {1, 1, 1, 0, 66, 1, 1, 0xff, 0x7f, 0, 0});
    verify(0x59, {1, 1, 0, 1, 0}, {1, 1, 0, 0});
    verify(0x59, {1, 1, 1, 0, 5, 8, 0, 1, 'x'}, {1, 1, 1, 0, 5, 8, 0, 1, 'x'});
    Bytes colored{1, 1, 1, 0, 5, 10, 8, 0, 4, 't', 'e', 'x', 't', 0, 1, 'x',
                  8, 0, 5, 'c', 'o', 'l', 'o', 'r', 0, 3, 'r', 'e', 'd', 0};
    verify(0x59, colored, colored);
    Bytes mixed{1, 1, 1, 0, 5, 9, 10, 0, 0, 0, 2, 8, 0, 0, 0, 1, 'x', 0,
                8, 0, 4, 't', 'e', 'x', 't', 0, 1, 'y', 0};
    verify(0x59, mixed, mixed);
    colored[colored.size() - 2] = 'z';
    verify(0x59, colored, colored);
    Bytes rich{1, 1, 1, 0, 5, 10, 8, 0, 3, 'n', 'b', 't', 0, 1, 'x', 0};
    verify(0x59, rich, rich);
    verify(0x59, {1, 1, 2, 0, 51, 10, 0, 4}, {1, 1, 2, 0, 51, 10, 0, 4});
    reject(0x59, {1, 1, 1, 0, 96});
    reject(0x59, {1, 1, 1, 1, 4, 4});
    reject(0x59, {1, 1, 1, 0, 0, 9, 0, 0, 0, 0, 1});
    reject(0x59, {1, 1, 1, 0, 0, 7, 255, 255, 255, 255});
    reject(0x59, {128, 128, 128, 128, 128, 0});
    Bytes nest{1, 1, 0, 0};
    for (int j = 0; j < 20; ++j) nest = cat({{1, 1, 1, 0, 22}, nest});
    reject(0x59, nest);
}

void testComponents() {
    // Potion contents (42): instant health (5), amplifier 125, 2000 ticks,
    // hidden details, custom color and custom name. No base potion required.
    const Bytes potion{42, 0, 1, 1, 2, 3, 4, 1, 5, 125, 0xd0, 0x0f, 0, 1, 1, 1,
                       3, 5, 1, 0, 0, 0, 1, 2, 'h', 'p'};
    const Bytes dirty = cat({{1, 42, 3, 0, 0, 10, 0}, potion, {43, 0x3f, 0x80, 0, 0}});
    const Bytes pure = cat({{1, 42, 2, 0}, potion, {43, 0x3f, 0x80, 0, 0}});
    verify(0x65, cat({{40}, dirty}), cat({{40}, pure}));
    verify(0x5c, cat({{1, 8, 7}, dirty, {255}}), cat({{1, 8, 7}, pure, {255}}));
    verify(0x5f, cat({{1, 0x80}, dirty, {1}, dirty}), cat({{1, 0x80}, pure, {1}, pure}));
    auto inv = cat({{0, 0, 1}, dirty, {0}});
    Stats stats; std::vector<Bytes> slots;
    EXPECT(splitInventory(inv, slots, stats) && slots.size() == 1 && slots[0] == pure);
    const auto trans = field(8, "translate", word("item.minecraft.bow"));
    const auto rich = cat({{10}, trans, {0}});
    const auto tagged = cat({{10}, trans, field(10, "minecraft:custom_data", {0}), {0}});
    auto patch = [&](const Bytes& text) {
        return cat({{100, 1, 8, 3, 8, 2}, text, rich,  // lore, including rich text
                    {10, 1, 43, 0xff, 1, 34, 1, 2, 1}, // enchantments
                    {13, 1, 5, 3, 'a', ':', 'b'}, Bytes(8), {1, 2, 2}, text, // attribute override
                    {14, 0, 1, 1, 1, 3, 'x', 'y', 'z', 0}, // custom_model_data
                    {45, 1, 1, 'a', 1, 1, 'b'}, // writable book
                    {46, 1, 'T', 1, 1, 'F', 1, 'A', 1, 2}, text, rich, rich, {0, 1}, // written book
                    {51}, text, {1, 17, 61}}); // block data, then patch deletions
    };
    auto s = verify(0x59, patch(tagged), patch(rich));
    EXPECT(s.custom == 4 && !s.pruned);
    const Bytes exact{1, 1, 1, 0, 11, 1, 0, 0, 0, 2, 0, 10, 0, 3, 1, 0};
    verify(0x59, exact, {1, 1, 1, 0, 11, 1, 0, 0, 0, 1, 3, 1, 0});
    reject(0x59, {1, 1, 1, 0, 11, 1, 0, 0, 0, 0, 1, 7}); // unsupported predicate codec
    Bytes big{1, 1, 1, 0, 8, 1, 8, 40, 0};
    big.resize(9 + 10240, uint8_t(120));
    Bytes out; EXPECT(cleanItems(0x59, big, out, stats) && out == big);
}

void testNbt() {
    verifyTag({0}, {0});
    verifyTag({10, 0}, {10, 0});
    rejectTag({10, 13, 0, 1, 120, 0});
    rejectTag({9, 10, 255, 255, 255, 255});
    rejectTag({10, 1, 0, 2, 0xc1, 0xa1, 0, 0}); // disguised ASCII key
    Bytes deep{0};
    for (int i = 0; i < 70; ++i) deep = cat({field(10, "x", deep), {0}});
    rejectTag(cat({{10}, deep}));
    const auto custom = field(10, "minecraft:custom_data", {0});
    const auto bare = field(10, "custom_data", {0});
    const auto model = field(10, "minecraft:custom_model_data", {0});
    const auto note = field(8, "text", word("minecraft:custom_data"));
    const auto leaf = item("a:four", list("minecraft:bundle_contents", {item("a:five", {})}));
    const auto kept4 = item("a:four", list("minecraft:bundle_contents", {}));
    const auto third = item("a:three", cat({custom, model, list("minecraft:bundle_contents", {leaf})}));
    const auto kept3 = item("a:three", cat({model, list("minecraft:bundle_contents", {kept4})}));
    const auto second = item("a:two", cat({bare, field(10, "minecraft:use_remainder", third)}));
    const auto kept2 = item("a:two", field(10, "minecraft:use_remainder", kept3));
    auto entry = [](const Bytes& value) {
        return cat({field(3, "slot", {0, 0, 0, 7}), field(10, "item", value), {0}});
    };
    const auto first = item("a:one", cat({custom, list("minecraft:container", {entry(second)})}));
    const auto kept1 = item("a:one", list("minecraft:container", {entry(kept2)}));
    auto chest = [&](const Bytes& value) {
        return cat({{10}, field(8, "id", word("minecraft:chest")), field(10, "components", {0}),
                    list("Items", {value}), note, {0}});
    };
    auto s = verifyTag(chest(first), chest(kept1));
    EXPECT(s.items == 5 && s.custom == 3 && s.pruned == 1);
    // A root stack without count still takes level one.
    auto rootItem = [](const Bytes& contents) {
        return cat({{10}, field(8, "id", word("a:one")), field(10, "components",
                    cat({list("minecraft:bundle_contents", {contents}), {0}})), {0}});
    };
    verifyTag(rootItem(second), rootItem(kept2));
    verify(0x5c, cat({{2, 9, 16}, chest(first), {255}}), cat({{2, 9, 16}, chest(kept1), {255}}));
    // Component 51 is part of the containing item: the chest itself is not
    // a stack. The NBT items start at level 2 and share the wire depth.
    const Bytes outer{1, 1, 1, 0, 51};
    auto shorter = item("a:one", list("minecraft:container", {entry(item("a:two", {}))}));
    const auto limit3 = item("a:three", cat({model, list("minecraft:bundle_contents", {})}));
    const auto limit2 = item("a:two", field(10, "minecraft:use_remainder", limit3));
    const auto limit1 = item("a:one", list("minecraft:container", {entry(limit2)}));
    verify(0x59, cat({outer, chest(first)}), cat({outer, chest(limit1)}));
    const Bytes level2{1, 1, 1, 0, 41, 1, 1, 2, 1, 0, 51};
    const auto empty = item("a:one", list("minecraft:container", {}));
    verify(0x59, cat({level2, chest(first)}), cat({level2, chest(shorter)}));
    const Bytes extra{1, 1, 1, 0, 66, 1};
    verify(0x59, cat({extra, level2, chest(first)}), cat({extra, level2, chest(empty)}));
    const auto event = cat({field(8, "action", word("show_item")), field(8, "id", word("a:x")), {0}});
    const Bytes at3{1, 1, 1, 0, 41, 1, 1, 2, 1, 0, 22, 1, 3, 1, 0, 5, 10};
    const auto hover = cat({at3, note, field(10, "hover_event", event), {0}});
    verify(0x59, hover, hover);
    verify(0x59, cat({extra, hover}), cat({extra, at3, note, {0}}));
    const auto deleted = field(10, "!minecraft:custom_data", {0});
    verifyTag(cat({{10}, note, deleted, model, {0}}), cat({{10}, note, model, {0}}));
}

void testMetadata() {
    // The same key can have incompatible serializers on a player vs. an item entity.
    Stats typed; Bytes typedOut;
    EXPECT(cleanItems(0x5c, { }, typedOut, typed, 69) == false);
    const Bytes drop{1, 8, 7, 1, 42, 0, 0, 255};
    EXPECT(cleanItems(0x5c, drop, typedOut, typed, 69) && typedOut == drop);
    EXPECT(!cleanItems(0x5c, drop, typedOut, typed, 149));
    EXPECT(!cleanItems(0x5c, Bytes{1, 9, 0, 1, 255}, typedOut, typed, 69));
    const Bytes raw{1, 42, 1, 0, 0, 10, 0}, clean{1, 42, 0, 0};
    const Bytes prefix{1, 0, 0, 1, 2, 6, 1, 8, 0, 1, 'x', 8, 7};
    auto src = cat({prefix, raw, {9, 16, 10, 0, 10, 14, 255, 255, 1, 11, 18, 2, 0, 46}, raw, {255}});
    auto dst = cat({prefix, clean, {9, 16, 10, 0, 10, 14, 0, 11, 18, 2, 0, 46}, clean, {255}});
    auto s = verify(0x5c, src, dst);
    EXPECT(s.items == 2 && s.custom == 2 && s.blocks == 1 && !s.pruned);
    reject(0x5c, {1, 0, 35, 255});
    reject(0x5c, {1, 0, 0, 0, 0, 0, 0, 255});
    verify(0x29, cat({Bytes(46), {46}, raw}), cat({Bytes(46), {46}, clean}));
    verify(0x20, cat({Bytes(25), {46}, raw, {1}}), cat({Bytes(25), {46}, clean, {1}}));
}
} // namespace

int main() {
    testSlots(); testMetadata(); testComponents(); testNbt();
    std::puts("PASS items: 8 packet kinds, split inventory, wire + NBT root plus 3 nested levels, potion/book/lore/attributes, truncation, idempotence");
}

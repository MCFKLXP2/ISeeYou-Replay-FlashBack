#include "bridge.h"
#include "metadata772.h"
#include <array>
#include <bit>
#include <cmath>
#include <string_view>
#include <utility>

namespace rb {
namespace {
// Java 1.21.8 (protocol 772) only. Component values have NO length prefix.
// Unknown layouts, truncated fields or exhausted budgets invalidate the packet.
struct Invalid {};
void check(bool ok) { if (!ok) throw Invalid{}; }
void var(Bytes& dst, uint32_t n) {
    while (n >= 128) { dst.push_back(uint8_t(n | 128)); n >>= 7; }
    dst.push_back(uint8_t(n));
}
void append(Bytes& dst, View src) { dst.insert(dst.end(), src.begin(), src.end()); }

constexpr uint32_t lastItem = 1415, lastState = 27945, componentCount = 96;
constexpr unsigned keepDepth = 1 + 3, wireDepth = 16; // root stack plus three nested levels
constexpr size_t maxPacket = 2 * 1024 * 1024, maxTag = 256 * 1024;

// For compound keys, reject overlong ASCII encodings (DataInput.readUTF can
// otherwise decode a disguised component name). MUTF-8 surrogates are legal.
bool canonicalKey(std::string_view key) {
    for (size_t i = 0; i < key.size();) {
        auto a = uint8_t(key[i++]);
        if (a < 128) continue;
        if (a < 0xc0 || a >= 0xf0 || i == key.size()) return false;
        auto b = uint8_t(key[i++]);
        if ((b & 0xc0) != 0x80) return false;
        if (a < 0xc2 && !(a == 0xc0 && b == 0x80)) return false;
        if (a >= 0xe0) {
            if (a == 0xe0 && b < 0xa0) return false;
            if (i == key.size() || (uint8_t(key[i++]) & 0xc0) != 0x80) return false;
        }
    }
    return true;
}

std::string_view vanilla(std::string_view key) {
    if (key.starts_with("minecraft:")) key.remove_prefix(10);
    return key;
}
bool customData(std::string_view key) {
    if (key.starts_with("!")) key.remove_prefix(1); // component patch deletion
    return vanilla(key) == "custom_data";
}

// NBT has no field ordering guarantee. Index the bounded tree before deciding
// whether a compound is an item; its id/count can come AFTER its components.
// Raw spans preserve all scalar payloads, keys and string encodings verbatim.
struct Node {
    uint8_t type;
    size_t begin, body, end;
    std::string_view key, text;
    std::vector<Node> children;

    const Node* field(std::string_view name) const {
        for (const auto& c : children) if (c.key == name) return &c;
        return nullptr;
    }
    bool showsItem() const {
        auto action = field("action");
        return action && vanilla(action->text) == "show_item";
    }
    // Block entities may save id + components too. A container inventory
    // or block position distinguishes them from a count-omitted stack.
    bool hasEntityFields() const {
        return field("Items") || field("Inventory") || field("equipment") ||
               (field("x") && field("y") && field("z"));
    }
};

enum class Role { Generic, Stack, FixedSlots, Container, Equipment, Entity };
Role fieldRole(std::string_view key) {
    key = vanilla(key);
    if (key == "container") return Role::Container; // [{slot, item: {...}}]
    if (key == "ArmorItems" || key == "HandItems") return Role::FixedSlots;
    if (key == "equipment") return Role::Equipment;
    if (key == "block_entity_data" || key == "entity_data" || key == "bucket_entity_data")
        return Role::Entity;
    for (auto name : {"item", "Item", "Items", "items", "Inventory", "inventory", "EnderItems",
                      "RecordItem", "Book", "book", "SaddleItem", "ArmorItem", "DecorItem",
                      "FireworksItem", "SelectedItem", "buy", "buyB", "sell", "display_item",
                      "use_remainder", "bundle_contents", "charged_projectiles"})
        if (key == name) return Role::Stack;
    return Role::Generic;
}

bool resource(std::string_view s) {
    if (s.empty() || s.size() > 256 || s.front() == ':' || s.back() == ':') return false;
    bool colon = false, slash = false;
    for (char ch : s) {
        if (ch == ':') { if (colon || slash) return false; colon = true; }
        else if (ch == '/') slash = true;
        else if (!(ch >= 'a' && ch <= 'z') && !(ch >= '0' && ch <= '9') &&
                 ch != '.' && ch != '-' && ch != '_') return false;
    }
    return true;
}

struct Cleaner {
    View src;
    size_t pos = 0;
    uint32_t budget = 131072, slots = 8192;
    Stats delta{};

    void commit(Stats& stats) const {
        stats.items += delta.items;
        stats.custom += delta.custom;
        stats.pruned += delta.pruned;
        stats.blocks += delta.blocks;
    }

    View take(size_t n) {
        check(n <= src.size() - pos);
        auto v = src.subspan(pos, n); pos += n; return v;
    }
    void copy(Bytes& dst, size_t from) const { append(dst, src.subspan(from, pos - from)); }
    uint8_t byte() { return take(1)[0]; }
    bool flag() { auto b = byte(); check(b <= 1); return b != 0; }
    uint32_t vi() {
        uint32_t v = 0;
        for (unsigned shift = 0; ; shift += 7) {
            auto b = byte();
            check(shift < 28 || b < 16);
            v |= uint32_t(b & 127) << shift;
            if (!(b & 128)) return v;
        }
    }
    void varLong() {
        for (unsigned i = 0; ; ++i) {
            auto b = byte(); check(i < 9 || b <= 1);
            if (!(b & 128)) return;
        }
    }
    uint32_t be32() {
        uint32_t v = 0;
        for (auto b : take(4)) v = (v << 8) | b;
        return v;
    }
    void floats(unsigned n) {
        while (n--) check(std::isfinite(std::bit_cast<float>(be32())));
    }
    void vector3d() {
        for (int i = 0; i < 3; ++i) {
            uint64_t hi = be32();
            check(std::isfinite(std::bit_cast<double>((hi << 32) | be32())));
        }
    }
    uint32_t bounded(uint32_t max) { auto n = vi(); check(n <= max); return n; }
    void spend(uint32_t n) { check(n <= budget); budget -= n; }
    uint32_t count(uint32_t max = 1024) { auto n = bounded(max); spend(n); return n; }
    std::string_view str(bool nbt = false) {
        size_t n;
        if (nbt) { auto h = byte(); n = (h << 8) | byte(); }
        else n = bounded(98301);
        auto v = take(n);
        return {reinterpret_cast<const char*>(v.data()), v.size()};
    }

    Node payload(uint8_t type, unsigned level, size_t begin, std::string_view key = {}) {
        check(level <= 64); spend(1);
        Node node{type, begin, pos, pos, key, {}, {}};
        switch (type) {
        case 1: case 2: case 3: case 4: case 5: case 6:
            take(type < 5 ? 1u << (type - 1) : type == 5 ? 4 : 8); break;
        case 7: case 11: case 12: {
            auto n = be32(); check(n <= maxTag);
            take(size_t(n) * (type == 7 ? 1 : type == 11 ? 4 : 8)); break;
        }
        case 8: node.text = str(true); break;
        case 9: {
            auto t = byte(); auto n = be32();
            check(t <= 12 && (t != 0 || !n) && n <= 16384 && n <= budget);
            while (n--) node.children.push_back(payload(t, level + 1, pos));
            break;
        }
        case 10:
            while (auto t = byte()) {
                auto at = pos - 1; auto name = str(true);
                check(canonicalKey(name));
                node.children.push_back(payload(t, level + 1, at, name));
            }
            break;
        default: throw Invalid{};
        }
        node.end = pos;
        return node;
    }

    // Return false only for a discarded stack (or its required wrapper).
    // NBT lists/compounds do not consume item depth: only stacks do.
    bool emit(Bytes& dst, const Node& node, unsigned depth, Role role) {
        const bool compound = node.type == 10;
        const bool hover = compound && node.showsItem();
        const bool explicitStack = role == Role::Stack || role == Role::FixedSlots || role == Role::Container;
        const bool item = (node.type == 8 && explicitStack) ||
            (compound && node.field("id") && (explicitStack || hover || node.field("count") ||
             node.field("Count") || node.field("Slot") || node.field("tag") ||
             (role != Role::Entity && node.field("components") && !node.hasEntityFields())));
        if (item) {
            check(slots != 0); --slots; ++delta.items;
            if (++depth > keepDepth) { ++delta.pruned; return false; }
        }
        if (!compound && node.type != 9) {
            append(dst, src.subspan(node.begin, node.end - node.begin));
            return true;
        }
        auto mark = dst.size();
        append(dst, src.subspan(node.begin, node.body - node.begin));
        if (node.type == 9) {
            dst.push_back(src[node.body]); // element type, even for an empty list
            auto at = dst.size(); dst.resize(at + 4); uint32_t countOut = 0;
            for (const auto& child : node.children) {
                if (emit(dst, child, depth, role)) ++countOut;
                else if (role == Role::FixedSlots) {
                    check(child.type == 10); dst.push_back(0); ++countOut;
                }
            }
            for (int i = 3; i >= 0; --i) { dst[at + i] = uint8_t(countOut); countOut >>= 8; }
            return true;
        }
        for (const auto& child : node.children) {
            if (customData(child.key)) { ++delta.custom; continue; }
            bool hoverValue = hover && child.key == "contents";
            auto childRole = hoverValue || role == Role::Equipment ? Role::Stack : fieldRole(child.key);
            if (!emit(dst, child, depth, childRole) &&
                (hoverValue || (child.key == "item" && (role == Role::Container || node.field("slot"))))) {
                dst.resize(mark); return false; // no orphan slot record / invalid hover event
            }
        }
        dst.push_back(0); return true;
    }

    void tag(Bytes& dst, unsigned depth, bool optional = false, Role role = Role::Generic) {
        auto at = pos; auto type = byte();
        if (optional && !type) { dst.push_back(0); return; }
        auto root = payload(type, 1, at);
        check(pos - at <= maxTag && emit(dst, root, depth, role));
    }

    void idSet() {
        auto n = bounded(4097);
        if (!n) { str(); return; }
        spend(--n); while (n--) vi();
    }
    void sound() {
        if (!bounded(1728)) { check(resource(str())); if (flag()) floats(1); }
    }
    void effect() {
        bounded(38); unsigned depth = 0;
        do {
            check(++depth <= 16); vi(); vi(); flag(); flag(); flag();
        } while (flag());
    }
    void consumeEffects() {
        for (auto i = count(128); i; --i) {
            switch (bounded(4)) {
            case 0: for (auto n = count(128); n; --n) effect(); take(4); break;
            case 1: idSet(); break;
            case 3: take(4); break;
            case 4: sound(); break;
            }
        }
    }
    // Scalar prefixes around NBT are copied untouched, never from the original
    // span of a rewritten tag. Also used for inline registry values.
    struct Fields {
        Cleaner& c;
        Bytes& dst;
        unsigned depth;
        size_t from;
        void flush() { c.copy(dst, from); from = c.pos; }
        void tag(bool optional = false, Role role = Role::Generic) {
            flush(); c.tag(dst, depth, optional, role); from = c.pos;
        }
    };
    void trimMaterial(Fields& f) {
        if (vi()) return;
        str(); for (auto n = count(); n; --n) { str(); str(); }
        f.tag();
    }
    void painting(Fields& f) {
        if (vi()) return;
        take(8); str(); if (flag()) f.tag(); if (flag()) f.tag();
    }
    void explosion() {
        bounded(4);
        for (int i = 0; i < 2; ++i) take(4 * count());
        flag(); flag();
    }

    // The outer stack is depth 1. Even discarded stacks must be consumed
    // exactly: component payloads have no enclosing length on the wire.
    bool slot(Bytes& dst, unsigned depth = 1) {
        check(depth <= wireDepth && slots != 0); --slots;
        auto amount = bounded(0x7fffffff);
        if (!amount) { dst.push_back(0); return false; }
        ++delta.items;
        auto id = bounded(lastItem); check(id != 0);
        auto added = count(componentCount), removed = count(componentCount);
        check(added + removed <= componentCount);
        std::array<bool, componentCount> seen{};
        Bytes data; uint32_t kept = 0, erased = 0;
        for (uint32_t i = 0; i < added + removed; ++i) {
            auto type = bounded(componentCount - 1);
            check(!seen[type]); seen[type] = true;
            if (i < added) {
                if (component(data, type, depth, 0)) ++kept;
            } else if (type == 0) ++delta.custom;
            else { var(data, type); ++erased; } // patch deletions have no value
        }
        if (depth > keepDepth) { ++delta.pruned; dst.push_back(0); return false; }
        var(dst, amount); var(dst, id); var(dst, kept); var(dst, erased); append(dst, data);
        return true;
    }

    // Exact component matchers use the same unframed values as the item patch.
    // Unknown partial matcher codecs must fail, not copy unexamined bytes.
    void matchers(Fields& f, unsigned nesting) {
        f.flush();
        Bytes values; uint32_t kept = 0;
        std::array<bool, componentCount> seen{};
        for (auto n = count(componentCount); n; --n) {
            auto type = bounded(componentCount - 1);
            check(!seen[type]); seen[type] = true;
            if (component(values, type, f.depth, nesting + 1)) ++kept;
        }
        var(f.dst, kept); append(f.dst, values);
        f.from = pos;
        check(vi() == 0);
    }

    bool component(Bytes& dst, uint32_t type, unsigned depth, unsigned nesting) {
        check(nesting <= 8);
        if (type == 0) {
            auto at = pos; auto t = byte();
            payload(t, 1, at); check(pos - at <= maxTag);
            ++delta.custom; return false;
        }
        auto mark = dst.size(); var(dst, type);
        if (type == 22 || type == 40 || type == 41 || type == 66) {
            bool single = type == 22, container = type == 66;
            auto n = single ? 1u : count(1024);
            // Container slots are positional. Bundles and charged projectiles
            // require non-empty stacks; use an empty list at the boundary.
            if (!single) var(dst, container || depth < keepDepth ? n : 0);
            for (uint32_t j = 0; j < n; ++j) {
                auto before = dst.size();
                if (!slot(dst, depth + 1) && !container) {
                    check(depth >= keepDepth);
                    if (single) { dst.resize(mark); return false; }
                    dst.resize(before);
                }
            }
            return true;
        }
        Fields f{*this, dst, depth, pos};
        switch (type) {
        case 5: case 6: case 19: case 38: case 48: case 57: case 69: case 70:
            f.tag(); break;
        case 49: case 50: case 51: f.tag(false, Role::Entity); break;
        case 1: case 2: case 3: case 16: case 27: case 37: case 39: case 54: vi(); break;
        case 4: case 17: case 30: break;
        case 7: case 24: case 31: case 56: case 62: str(); break;
        case 8: for (auto n = count(256); n; --n) f.tag(); break;
        case 9: bounded(3); break;
        case 10: case 34: case 44: // enchantments, stored enchantments, stew effects
            for (auto n = count(256); n; --n) { vi(); vi(); }
            break;
        case 11: case 12:
            for (auto i = count(256); i; --i) {
                if (flag()) idSet();
                if (flag()) for (auto n = count(128); n; --n) {
                    str(); bool exact = flag(); str(); if (!exact) str();
                }
                f.tag(true); matchers(f, nesting);
            }
            break;
        case 13: // attributes, including override text
            for (auto n = count(256); n; --n) {
                vi(); str(); take(8); bounded(2); bounded(10); if (bounded(2) == 2) f.tag();
            }
            break;
        case 14: // custom_model_data is NOT custom_data
            floats(count());
            for (auto n = count(); n; --n) flag();
            for (auto n = count(); n; --n) str();
            take(4 * count()); break;
        case 15: flag(); for (auto n = count(); n; --n) vi(); break;
        case 18: flag(); break;
        case 20: vi(); take(4); flag(); break;
        case 21: take(4); vi(); sound(); flag(); consumeEffects(); break;
        case 23: take(4); if (flag()) str(); break;
        case 25:
            for (auto n = count(); n; --n) {
                idSet(); if (flag()) take(4); if (flag()) flag();
            }
            take(4); vi(); flag(); break;
        case 26: vi(); take(4); break;
        case 28:
            vi(); sound(); if (flag()) str(); if (flag()) str(); if (flag()) idSet();
            flag(); flag(); flag(); flag(); flag(); sound(); break;
        case 29: idSet(); break;
        case 32: consumeEffects(); break;
        case 33:
            take(8);
            for (auto n = count(); n; --n) { take(4); if (flag()) idSet(); take(8); }
            take(12); if (flag()) str(); if (flag()) sound(); if (flag()) sound();
            break;
        case 35: case 36: case 43: take(4); break;
        case 42: // base potion, color, all custom effects (including hidden), custom name
            if (flag()) vi();
            if (flag()) take(4);
            for (auto n = count(256); n; --n) effect();
            if (flag()) str();
            break;
        case 45:
            for (auto n = count(256); n; --n) { str(); if (flag()) str(); }
            break;
        case 46:
            str(); if (flag()) str(); str(); vi();
            for (auto n = count(256); n; --n) { f.tag(); f.tag(true); }
            flag(); break;
        case 47:
            trimMaterial(f);
            if (!vi()) { str(); f.tag(); flag(); }
            break;
        case 52: case 53: case 55:
            if (!flag()) str();
            else if (type == 53) trimMaterial(f);
            else if (!vi()) {
                sound();
                if (type == 52) { take(8); f.tag(); } else { f.tag(); take(4); vi(); }
            }
            break;
        case 58: if (flag()) { str(); take(8); } flag(); break;
        case 59: explosion(); break;
        case 60: vi(); for (auto n = count(256); n; --n) explosion(); break;
        case 61: // player profile, including signatures and texture URLs
            if (flag()) str();
            if (flag()) take(16);
            for (auto n = count(256); n; --n) { str(); str(); if (flag()) str(); }
            break;
        case 63:
            for (auto n = count(256); n; --n) {
                if (!vi()) { str(); str(); }
                bounded(15);
            }
            break;
        case 64: bounded(15); break;
        case 65: for (auto n = count(); n; --n) vi(); break;
        case 67: for (auto n = count(); n; --n) { str(); str(); } break;
        case 68: for (auto n = count(256); n; --n) { f.tag(false, Role::Entity); vi(); vi(); } break;
        case 71: sound(); break;
        case 86: if (flag()) vi(); else str(); break;
        case 89: painting(f); break;
        default: check(type >= 72 && type < componentCount); vi(); break;
        }
        f.flush(); return true;
    }

    void state(Bytes& dst) {
        auto id = vi();
        if (id > lastState) { id = 0; ++delta.blocks; }
        var(dst, id);
    }
    void particle(Bytes& dst) {
        auto id = bounded(113); var(dst, id); auto start = pos;
        switch (id) {
        case 1: case 2: case 28: case 108: case 112: state(dst); return;
        case 13: take(4); floats(1); break;
        case 14: take(8); floats(1); break;
        case 20: case 35: take(4); break;
        case 37: floats(1); break;
        case 46: check(slot(dst)); return; // item particles require non-empty stacks
        case 47:
            if (bounded(1)) { vi(); floats(1); } else take(8);
            bounded(1000000); break;
        case 48: vector3d(); take(4); bounded(1000000); break;
        case 102: bounded(1000000); break;
        }
        copy(dst, start);
    }

    void metadata(Bytes& dst, unsigned kind) {
        var(dst, vi());
        std::array<bool, 255> seen{};
        for (;;) {
            auto key = byte();
            if (key == 255) { dst.push_back(key); return; }
            check(!seen[key]); seen[key] = true;
            auto type = bounded(34);
            check(kind==UINT32_MAX || metadataMatches(kind,key,type));
            dst.push_back(key); var(dst, type);
            size_t start = pos;
            switch (type) {
            case 0: byte(); break;
            case 1: case 20: case 22: case 23: case 24: case 25:
            case 26: case 27: case 28: vi(); break;
            case 2: varLong(); break;
            case 3: floats(1); break;
            case 4: str(); break;
            case 5: case 16: tag(dst, 0); continue;
            case 6:
                if (flag()) { dst.push_back(1); tag(dst, 0); }
                else dst.push_back(0);
                continue;
            case 7: slot(dst); continue;
            case 8: flag(); break;
            case 9: case 33: floats(3); break;
            case 10: take(8); break;
            case 11: if (flag()) take(8); break;
            case 12: bounded(5); break;
            case 13: if (flag()) take(16); break;
            case 14: case 15: state(dst); continue;
            case 17: particle(dst); continue;
            case 18: {
                auto n = count(256); var(dst, n);
                while (n--) particle(dst);
                continue;
            }
            case 19: vi(); vi(); vi(); break;
            case 21: bounded(17); break;
            case 29: if (flag()) { check(resource(str())); take(8); } break;
            case 30: { Fields f{*this, dst, 0, pos}; painting(f); f.flush(); continue; }
            case 31: bounded(6); break;
            case 32: bounded(3); break;
            case 34: floats(4); break;
            }
            copy(dst, start);
        }
    }

    void packet(uint32_t id, Bytes& dst, unsigned kind) {
        check(src.size() <= maxPacket);
        switch (id) {
        case 0x12: { // container contents and carried item
            vi(); vi(); auto n = count(1024); copy(dst, 0);
            for (uint32_t i = 0; i <= n; ++i) slot(dst);
            break;
        }
        case 0x14: vi(); vi(); take(2); copy(dst, 0); slot(dst); break;
        case 0x20: { // explosion
            vector3d(); if (flag()) vector3d(); copy(dst, 0);
            particle(dst); auto start = pos; sound(); copy(dst, start); break;
        }
        case 0x29: // world particles
            flag(); flag(); vector3d(); floats(4); check(be32() <= 16384);
            copy(dst, 0); particle(dst); break;
        case 0x59: slot(dst); break;
        case 0x5c: metadata(dst, kind); break;
        case 0x5f: {
            var(dst, vi()); unsigned mask = 0;
            for (;;) {
                auto b = byte(); unsigned index = b & 127;
                check(index < 8 && !(mask & (1u << index))); mask |= 1u << index;
                dst.push_back(b); slot(dst);
                if (!(b & 128)) break;
            }
            break;
        }
        case 0x65: var(dst, bounded(40)); slot(dst); break; // 0x66 is teams!
        default: throw Invalid{};
        }
        check(pos == src.size() && dst.size() <= maxPacket);
    }
};
} // namespace

bool cleanTag(View src, Bytes& out, Stats& stats) {
    Cleaner c{src};
    Bytes result;
    try {
        check(src.size() <= maxTag);
        c.tag(result, 0, true); // network unnamed NBT, including the single End byte
        check(c.pos == src.size());
    } catch (const Invalid&) { out.clear(); return false; }
    out = std::move(result);
    c.commit(stats);
    return true;
}

bool cleanItems(uint32_t id, View body, Bytes& out, Stats& stats, unsigned entityKind) {
    Cleaner cleaner{body};
    Bytes result;
    try { cleaner.packet(id, result, entityKind); }
    catch (const Invalid&) { out.clear(); return false; }
    out = std::move(result);
    cleaner.commit(stats);
    return true;
}

bool splitInventory(View rawBody, std::vector<Bytes>& slots, Stats& stats) {
    Cleaner c{rawBody};
    std::vector<Bytes> result;
    try {
        check(rawBody.size() <= maxPacket && c.vi() == 0);
        c.vi(); // state ID
        result.resize(c.count(46)); // menu order: craft, armor, inventory, hotbar, offhand
        for (auto& slot : result) c.slot(slot);
        Bytes carried; c.slot(carried); // validate cursor but never expose as a menu slot
        check(c.pos == rawBody.size());
    } catch (const Invalid&) { slots.clear(); return false; }
    slots = std::move(result);
    c.commit(stats);
    return true;
}
} // namespace rb

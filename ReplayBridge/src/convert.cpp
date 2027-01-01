#include "archive.h"
#include <bit>
#include <array>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cwchar>
#include <limits>
#include <cctype>
#include <string_view>
#include <cstring>
namespace rb {
namespace {
using std::runtime_error;
using std::string;
using std::string_view;
constexpr size_t maxStream = 512ull << 20;
void need(bool ok, const char *msg = "数据包字段异常或不完整，无法安全转换。") {
    if (!ok)
        throw runtime_error(msg);
}
struct Read {
    View b;
    size_t i = 0;
    View get(size_t n) {
        need(n <= b.size() - i);
        auto v = b.subspan(i, n);
        i += n;
        return v;
    }
    View rest() const { return b.subspan(i); }
    void end() const { need(i == b.size()); }
    uint8_t u8() { return get(1)[0]; }
    bool flag() {
        auto v = u8();
        need(v <= 1);
        return v != 0;
    }
    uint16_t u16() {
        auto p = get(2);
        return uint16_t((p[0] << 8) | p[1]);
    }
    uint32_t u32() {
        auto h = u16();
        return (uint32_t(h) << 16) | u16();
    }
    uint32_t vi(uint32_t cap = UINT32_MAX) {
        uint32_t v = 0;
        for (int shift = 0; shift <= 28; shift += 7) {
            auto x = u8();
            need(shift < 28 || x <= 15);
            v |= uint32_t(x & 127) << shift;
            if (x < 128) {
                need(v <= cap);
                return v;
            }
        }
        throw runtime_error("无效的变长整数。");
    }
    string str(uint32_t cap = 256) {
        auto s = get(vi(cap));
        return {reinterpret_cast<const char *>(s.data()), s.size()};
    }
    string resource() {
        auto v = str();
        need(!v.empty() && v.find("..") == string::npos &&
                 v.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789:./_-") == string::npos,
             "资源或维度名不合法。");
        auto p = v.find(':');
        need(p != 0 && p != v.size() - 1);
        if (p != string::npos)
            need(v.find(':', p + 1) == string::npos && v.substr(0, p).find('/') == string::npos);
        return v;
    }
    float f32() {
        auto f = std::bit_cast<float>(u32());
        need(std::isfinite(f) && fabsf(f) < 1e8f);
        return f;
    }
    double f64() {
        uint64_t x = u32();
        double f = std::bit_cast<double>((x << 32) | u32());
        need(std::isfinite(f) && std::abs(f) < 32000000);
        return f;
    }
    void velocity() { auto a=u8(); if(a) { get(5); if(a&4) vi(); } }
    float rot() { return float(int8_t(u8())) * (360.f / 256.f); }
    // Anonymous network NBT, bounded traversal for registries and discarded display text.
    void nbt(unsigned type, unsigned depth, int &budget) {
        need(depth <= 32 && --budget >= 0, "NBT 深度或元素数超出安全限制。");
        switch (type) {
        case 1:
            get(1);
            break;
        case 2:
            get(2);
            break;
        case 3:
        case 5:
            get(4);
            break;
        case 4:
        case 6:
            get(8);
            break;
        case 7:
        case 11:
        case 12: {
            auto count = u32();
            need(count <= 262144);
            get(count * (type == 7 ? 1 : type == 11 ? 4 : 8));
            break;
        }
        case 8:
            get(u16());
            break;
        case 9: {
            auto t = u8();
            auto n = u32();
            need(n <= 65536 && t <= 12);
            while (n--)
                nbt(t, depth + 1, budget);
            break;
        }
        case 10:
            while (auto t = u8()) {
                auto key = get(u16());
                string_view k(reinterpret_cast<const char *>(key.data()), key.size());
                need(k != "custom_data" && k != "minecraft:custom_data", "注册表内含自定义物品数据，已停止。");
                nbt(t, depth + 1, budget);
            }
            break;
        default:
            throw runtime_error("NBT 类型无效。");
        }
    }
    void tag() {
        auto start = i;
        int limit = 65536;
        nbt(u8(), 0, limit);
        need(i - start <= 1048576);
    }
};
struct Write {
    Bytes b;
    void put(View d) { b.insert(b.end(), d.begin(), d.end()); }
    void u8(uint32_t v) { b.push_back(uint8_t(v)); }
    void u32(uint32_t v) {
        u8(v >> 24);
        u8(v >> 16);
        u8(v >> 8);
        u8(v);
    }
    void vi(uint32_t v) {
        while (v >= 128) {
            u8(v | 128);
            v >>= 7;
        }
        u8(v);
    }
    void str(string_view s) {
        vi(uint32_t(s.size()));
        put({reinterpret_cast<const uint8_t *>(s.data()), s.size()});
    }
    void f64(double v) {
        auto w = std::bit_cast<uint64_t>(v);
        u32(uint32_t(w >> 32));
        u32(uint32_t(w));
    }
    void f32(float v) { u32(std::bit_cast<uint32_t>(v)); }
};
enum Action : uint8_t { Tick, Game, Config, Create, Move, Cached };
constexpr string_view actions[] = {"flashback:action/next_tick",
                                   "flashback:action/game_packet",
                                   "flashback:action/configuration_packet",
                                   "flashback:action/create_local_player",
                                   "flashback:action/move_entities",
                                   "flashback:action/level_chunk_cached"};
struct Stream : Write {
    const Wire* wire=&protocols[5];
    size_t snap;
    bool finished = false;
    uint32_t ticks = 0;
    Stream() {
        b.reserve(8 << 20);
        u32(0xd780e884);
        vi(std::size(actions));
        for (auto n : actions)
            str(n);
        snap = b.size();
        u32(0);
    }
    void done() {
        if (!finished) {
            size_t n = b.size() - snap - 4;
            need(n > 0 && n <= 64 * 1024 * 1024, "首帧超过安全限制或缺少登录数据。");
            for (int j = 0; j < 4; j++)
                b[snap + j] = uint8_t(n >> (24 - j * 8));
            finished = true;
        }
    }
    void add(Action action, View payload = {}, int packet = -1) {
        if(action==Game && packet>=0) { packet=wire->native(unsigned(packet)); need(packet!=255); }
        auto len = payload.size() + (packet < 0 ? 0 : packet < 128 ? 1 : 2);
        need(len <= 8388608 && b.size() + 5 + len <= maxStream,
             "Flashback 动作流将超过 512 MiB，请使用较短的分段录像。");
        u8(action);
        u32(uint32_t(len));
        if (packet >= 0)
            vi(packet);
        put(payload);
    }
    void step(uint32_t dest) {
        done();
        need(dest <= 1728001, "回放时长超过 24 小时。");
        while (ticks < dest) {
            add(Tick);
            ++ticks;
        }
    }
};
struct Pose {
    unsigned kind = 149;
    double x = 0, y = 0, z = 0;
    float yaw = 0, pitch = 0, head = 0;
    bool ground = false;
    void pos(Write &w) const {
        w.f64(x);
        w.f64(y);
        w.f64(z);
    }
    void absolute(Read &r, bool rel, bool hasGround) {
        double a = r.f64(), b = r.f64(), c = r.f64();
        r.f64();
        r.f64();
        r.f64();
        float h = r.f32(), v = r.f32();
        uint32_t mask = rel ? r.u32() : 0;
        x = a + (mask & 1 ? x : 0);
        y = b + (mask & 2 ? y : 0);
        z = c + (mask & 4 ? z : 0);
        yaw = h + (mask & 8 ? yaw : 0);
        pitch = v + (mask & 16 ? pitch : 0);
        head = yaw;
        if (hasGround)
            ground = r.flag();
        r.end();
        validate();
    }
    void validate() const {
        need(std::abs(x) < 31000000 && std::abs(z) < 31000000 && std::abs(y) < 2000000 && fabsf(yaw) < 1e8f &&
                 fabsf(pitch) < 1e8f,
             "实体坐标或方向越界。");
    }
    void relative(Read &r, uint32_t id) {
        auto delta = [&](double &axis) {
            int16_t d = int16_t(r.u16());
            if (d != 0)
                axis = (std::floor(axis * 4096.0 + 0.5) + d) / 4096.0;
        };
        if (id != 0x31) {
            delta(x);
            delta(y);
            delta(z);
        }
        if (id != 0x2e) {
            yaw = r.rot();
            pitch = r.rot();
        }
        ground = r.flag();
        r.end();
        validate();
    }
};
// Cache at most one Flashback shard. Java loads a whole shard in one go, so cap
// raw bytes too. Overflow columns remain ordinary game packets, never partial.
struct Columns : Write {
    struct Location {
        uint32_t pos, len, index;
    };
    std::unordered_multimap<size_t, Location> table;
    void record(Stream &stream, View fixed, Stats &s) {
        size_t key = std::hash<string_view>{}({reinterpret_cast<const char *>(fixed.data()), fixed.size()});
        auto [lo, hi] = table.equal_range(key);
        uint32_t index = uint32_t(table.size());
        for (auto it = lo; it != hi; ++it) {
            auto loc = it->second;
            if (loc.len == fixed.size() && !memcmp(b.data() + loc.pos, fixed.data(), loc.len)) {
                index = loc.index;
                ++s.reused;
                break;
            }
        }
        if (index == table.size()) {
            if (index >= 10000 || b.size() + 5 + fixed.size() > (96u << 20)) {
                stream.add(Game, fixed, 0x27);
                return;
            }
            const auto n = uint32_t(fixed.size());
            u32(n + 1);
            u8(stream.wire->native(0x27));
            table.emplace(key, Location{uint32_t(b.size()), n, index});
            put(fixed);
        }
        Write a;
        a.vi(index);
        stream.add(Cached, a.b);
    }
};
struct Engine {
    const Wire& wire;
    const Release& release;
    bool sealed;
    Write records;
    explicit Engine(const ReplayInput& src):wire(protocols[src.release.protocol-767]),release(src.release),sealed(src.sealed) {
        w.wire=&wire; s.inventoryEvents=src.events;
    }
    Columns columns;
    std::vector<unsigned> heights;
    unsigned sections = 0;
    Stats s{};
    Stream w;
    enum Stage { Login, Configuration, Play } stage = Login;
    Bytes playerUUID;
    string playerName, dim;
    uint32_t self = 0, firstTime = 0;
    Pose camera;
    bool positioned = false, inWorld = false, closedSnapshot = false;
    std::unordered_map<uint32_t, Pose> entities;
    std::unordered_set<string> registries;
    bool known = false, core = false, needsPack = false;
    void identity(Read r) {
        auto bytes = r.get(16);
        playerUUID.assign(bytes.begin(), bytes.end());
        playerName = r.str(64);
        if (playerName.empty() || playerName.size() > 16 ||
            playerName.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") !=
                string::npos)
            playerName = "ReplayCamera";
    }
    void createPlayer() {
        Write a;
        a.put(playerUUID);
        camera.pos(a);
        a.f32(camera.pitch);
        a.f32(camera.yaw);
        a.f32(camera.head);
        a.f64(0);
        a.f64(0);
        a.f64(0);
        a.put(playerUUID);
        a.str(playerName);
        a.vi(0);
        a.vi(3);
        w.add(Create, a.b);
    }
    void move(uint32_t entity, const Pose &p) {
        Write m;
        m.vi(1);
        m.str(dim);
        m.vi(1);
        m.vi(entity);
        p.pos(m);
        m.f32(p.yaw);
        m.f32(p.pitch);
        m.f32(p.head);
        m.u8(p.ground);
        w.add(Move, m.b);
    }
    // Only forward the vanilla core pack. No downloads, plugin payloads or resource-pack URLs.
    bool configuration(uint32_t id, Read r) {
        if (id == 3) {
            r.end();
            need(!needsPack || core, "此回放依赖缺失的原版注册表数据包。");
            need(registries.contains("minecraft:worldgen/biome") &&
                     registries.contains("minecraft:dimension_type"),
                 "缺少世界注册表，无法建立回放快照。");
            stage = Play;
            return true;
        }
        if (id == 14) {
            need(!known);
            known = true;
            auto n = r.vi(64);
            while (n--) {
                auto ns = r.str(), name = r.str(), ver = r.str();
                if (ns == "minecraft" && name == "core" && ver == release.name)
                    core = true;
            }
            r.end();
            if (core) {
                Write packs;
                packs.vi(1);
                packs.str("minecraft");
                packs.str("core");
                packs.str(release.name);
                w.add(Config, packs.b, 14);
            }
            return core;
        }
        if (id == 12) {
            auto n = r.vi(64);
            while (n--)
                r.resource();
        } else if (id == 7) {
            auto reg = r.resource();
            need(registries.size() < 128 && registries.insert(reg).second);
            auto n = r.vi(16384);
            if (reg == "minecraft:worldgen/biome")
                need(n == wire.biomes, "自定义生物群系表不受支持，无法安全还原区块。");
            if (reg == "minecraft:dimension_type")
                need(n == 4, "不支持非原版维度类型表。");
            std::unordered_set<string> keys;
            while (n--) {
                auto key = r.resource();
                need(keys.insert(key).second, "重复的注册表条目。");
                if (reg == "minecraft:dimension_type") {
                    if (key == "minecraft:overworld" || key == "minecraft:overworld_caves")
                        heights.push_back(24);
                    else if (key == "minecraft:the_end" || key == "minecraft:the_nether")
                        heights.push_back(16);
                    else
                        throw runtime_error("不支持自定义维度类型，无法确认世界高度。");
                }
                if (r.flag())
                    r.tag();
                else
                    needsPack = true;
            }
        } else if (id == 13) {
            auto n = r.vi(512);
            while (n--) {
                r.resource();
                auto c = r.vi(16384);
                while (c--) {
                    r.resource();
                    auto k = r.vi(65536);
                    while (k--)
                        r.vi(1 << 20);
                }
            }
        } else
            return false;
        r.end();
        w.add(Config, r.b, int(id));
        return true;
    }
    void enter(Read r, bool initial) {
        if (initial) {
            need(!inWorld, "检测到第二次登录，暂不支持拼接或跨协议回放。");
            self = r.u32();
            need(self != UINT32_MAX);
            r.flag();
            auto n = r.vi(256);
            while (n--)
                r.resource();
            r.vi();
            r.vi(256);
            r.vi(256);
            r.flag();
            r.flag();
            r.flag();
        }
        need(heights.size() == 4);
        sections = heights[r.vi(3)];
        dim = r.resource();
        r.get(8);
        need(r.u8() <= 3);
        auto prev = r.u8();
        need(prev <= 3 || prev == 255);
        r.flag();
        r.flag();
        if (r.flag()) {
            r.resource();
            r.get(8);
        }
        r.vi();
        if(wire.protocol>=768) r.vi();
        r.u8();
        r.end();
        entities.clear();
        w.add(Game, r.b, initial ? 0x2b : 0x4b);
        if (initial) {
            inWorld = true;
            createPlayer();
        }
    }
    bool profile(Read r) {
        // Preserve only IDs, names and game modes; skins, chat keys and server text are not copied.
        uint8_t mask = r.u8();
        if (!(mask & 1))
            return false;
        auto count = r.vi(4096);
        Write a;
        a.u8(1 | 4 | 8);
        a.vi(count);
        while (count--) {
            a.put(r.get(16));
            auto user = r.str(64);
            need(!user.empty() && user.size() <= 16 && user.find_first_of("\r\n") == string::npos,
                 "不支持的玩家名称。");
            a.str(user);
            a.vi(0);
            auto props = r.vi(128);
            while (props--) {
                r.str(256);
                r.str(65536);
                if (r.flag())
                    r.str(65536);
            }
            if ((mask & 2) && r.flag()) {
                r.get(24);
                r.get(r.vi(8192));
                r.get(r.vi(8192));
            }
            auto mode = (mask & 4) ? r.vi(3) : 0;
            bool listed = (mask & 8) ? r.flag() : true;
            if (mask & 16)
                r.vi();
            if ((mask & 32) && r.flag())
                r.tag();
            if (mask & (wire.protocol==768 ? 64 : 128)) r.vi();
            if (wire.protocol>=769 && (mask&64)) r.flag();
            a.vi(mode);
            a.u8(listed);
        }
        r.end();
        w.add(Game, a.b, 0x3f);
        return true;
    }
    bool spawn(Read r) {
        auto entity = r.vi();
        auto uuid = r.get(16);
        auto type = r.vi();
        if (type > wire.lastEntity)
            return false;
        Pose p;
        p.x = r.f64();
        p.y = r.f64();
        p.z = r.f64();
        if(wire.protocol>=773) r.velocity();
        p.pitch = r.rot();
        p.yaw = r.rot();
        p.head = r.rot();
        p.validate();
        auto data = r.vi();
        if(wire.protocol<773) r.get(6);
        r.end();
        if (type == wire.falling && data > wire.lastState) {
            ++s.blocks;
            return false;
        }
        if (entity == self) {
            if (type == wire.player) {
                camera = p;
                positioned = true;
                move(self, p);
            }
            return true;
        }
        if (type == wire.player && std::equal(uuid.begin(), uuid.end(), playerUUID.begin()))
            return false;
        need(entities.size() < 65536, "同时追踪的实体数量过多。");
        p.kind = type;
        entities[entity] = p;
        w.add(Game, r.b, 1);
        return true;
    }
    bool motion(uint32_t id, Read r) {
        auto e = r.vi();
        auto f = entities.find(e);
        if (f == entities.end() && e != self)
            return false;
        auto &p = e == self ? camera : f->second;
        if (id == 0x4c) {
            p.head = r.rot();
            r.end();
        } else if (id==0x76 && wire.protocol==767) {
            p.x=r.f64(); p.y=r.f64(); p.z=r.f64(); p.yaw=r.rot(); p.pitch=r.rot(); p.head=p.yaw;
            p.ground=r.flag(); r.end(); p.validate();
        } else if (id == 0x1f || id == 0x76)
            p.absolute(r, id == 0x76, true);
        else
            p.relative(r, id);
        move(e, p);
        return true;
    }
    bool play(uint32_t id, Read r) {
        if (id == 0x41) {
            if(wire.protocol==767) {
                auto x=r.f64(),y=r.f64(),z=r.f64(); auto h=r.f32(),v=r.f32(); auto flags=r.u8(); r.vi(); r.end();
                camera.x=x+((flags&1)?camera.x:0); camera.y=y+((flags&2)?camera.y:0); camera.z=z+((flags&4)?camera.z:0);
                camera.yaw=h+((flags&8)?camera.yaw:0); camera.pitch=v+((flags&16)?camera.pitch:0); camera.head=camera.yaw; camera.validate();
            } else { r.vi(); camera.absolute(r, true, false); }
            positioned = true;
            if (inWorld)
                move(self, camera);
            return true;
        }
        if (id == 0x2b) {
            enter(r, true);
            return true;
        }
        need(id != 0x6f, "不支持中途重新配置协议的跨服回放。");
        if (!inWorld)
            return false;
        switch (id) {
        case 0x4b:
            enter(r, false);
            return true;
        case 0x3f:
            return profile(r);
        case 0x3e: {
            auto count = r.vi(4096);
            r.get(count * 16);
            break;
        }
        case 1:
            return spawn(r);
        case 0x1f:
        case 0x2e:
        case 0x2f:
        case 0x31:
        case 0x4c:
        case 0x76:
            return motion(id, r);
        case 0x42:
            { auto h=r.f32(); camera.yaw=h+((wire.protocol>=773 && r.flag()) ? camera.yaw : 0); }
            { auto v=r.f32(); camera.pitch=v+((wire.protocol>=773 && r.flag()) ? camera.pitch : 0); }
            camera.head = camera.yaw;
            r.end();
            move(self, camera);
            return true;
        case 0x46: {
            auto n = r.vi(65536);
            while (n--)
                entities.erase(r.vi());
            break;
        }
        case 0x27: columns.record(w,r.b,s); return true;
        case 0x06: case 0x08: case 0x2a: case 0x4d:
        case 0x20: case 0x29: case 0x5f: case 0x7c: case 0x7d: case 0x47:
            w.add(Game,r.b,int(id)); return true;
        case 0x5c: {
            auto e=r.vi(); auto it=entities.find(e); if (e!=self && it==entities.end()) return false;
            if(wire.protocol==772) {
                Bytes tmp; Stats ignored; if (!cleanItems(id,r.b,tmp,ignored,e==self?wire.player:it->second.kind)) return false;
            }
            w.add(Game,r.b,int(id)); return true;
        }
        // Player inventory packets can index beyond the Flashback spectator hotbar. Use the separate track.
        case 0x62:
            r.vi(8);
            break;
        case 0x02:
            r.vi();
            r.u8();
            break;
        case 0x05:
            r.vi();
            r.get(9);
            break;
        case 0x07:
            r.get(10);
            if (r.vi() > wire.lastBlock)
                return false;
            break;
        case 0x0a:
            need(r.u8() <= 3);
            r.flag();
            break;
        case 0x1e:
            r.get(5);
            break;
        case 0x22: {
            uint8_t reason = r.u8();
            if (reason != 1 && reason != 2 && reason != 7 && reason != 8)
                return false;
            r.f32();
            break;
        }
        case 0x24:
            r.vi();
            r.f32();
            break;
        case 0x28: {
            auto event = r.u32();
            r.get(8);
            auto data = r.u32();
            r.flag();
            if (event == 2001 && data > wire.lastState)
                return false;
            break;
        }
        case 0x5a:
            if (wire.protocol>=773) return false;
            r.get(8);
            r.f32();
            break;
        case 0x5d:
            r.get(8);
            break;
        case 0x5e:
            r.vi();
            if(wire.protocol>=773) r.velocity(); else r.get(6);
            break;
        case 0x64: {
            auto vehicle = r.vi(), n = r.vi(256);
            while (n--)
                if (r.vi() == vehicle)
                    return false;
            break;
        }
        case 0x6a:
            r.get(16);
            if(wire.protocol>=768) r.flag();
            break;
        case 0x75:
            r.vi();
            r.vi();
            r.vi(65536);
            break;
        // Anything not explicitly decoded is omitted, including UI text, commands,
        // custom payloads, block-entity updates, trade/recipe data and pack links.
        default:
            return false;
        }
        r.end();
        w.add(Game, r.b, int(id));
        return true;
    }
    // Keep the original timestamp/order for analysis even when Flashback cannot play this packet.
    // For new recordings use the server codec pass; for legacy 772 only include verified item layouts.
    void remember(uint32_t ms, View raw) {
        need(records.b.size()+raw.size()+8 <= (768ull<<20),"保真轨超过 768 MiB，请分段录制。");
        records.u32(ms); records.u32(uint32_t(raw.size())); records.put(raw);
    }
    bool handle(View bytes, uint32_t time, uint32_t original) {
        Read packet{bytes}; auto nativeId=packet.vi(0xffff); Read r{packet.rest()};
        if (stage!=Play) {
            remember(original,bytes);
            if (stage==Login) {
                need(nativeId==2,"未找到登录成功包。"); identity(r); stage=Configuration; return true;
            }
            return configuration(nativeId,r);
        }
        auto id=wire.kind(nativeId);
        bool items=id==0x12 || id==0x14 || id==0x20 || id==0x29 || id==0x59 || id==0x5c || id==0x5f || id==0x65;
        bool world=id==0x06 || id==0x27 || id==0x08 || id==0x4d || id==0x2a;
        Bytes clean;
        if (world) {
            need(cleanWorld(id,r.b,clean,s,sections,wire),"无法安全读取世界数据。");
            r=Read{clean};
        } else if (items) {
            if (wire.protocol==772 || wire.protocol==771) {
                if (cleanItems(id,r.b,clean,s)) r=Read{clean};
                else if (!sealed) { ++s.unparsed; return false; }
            } else if (!sealed) { ++s.unparsed; return false; }
        }
        if (!sealed && (id==0x2d || id==0x7b || id==0x38 || id==0x74)) ++s.unparsed;
        else if (sealed || clean.empty()) remember(original,bytes);
        else { Write fixed; fixed.vi(nativeId); fixed.put(clean); remember(original,fixed.b); }
        if (inWorld && !closedSnapshot && ((s.chunks && time / 50 > firstTime / 50) || time > 2000)) {
            need(positioned,"首帧缺少摄影机坐标。"); w.done(); closedSnapshot=true;
        }
        if (closedSnapshot) w.step(time/50);
        if (id==0x27 && s.chunks==1) firstTime=time;
        return play(id,r);
    }
    void run(ReplayInput &src, const Progress &cb) {
        uint32_t ms = 0, last = 0;
        Bytes bytes;
        int pct = -1;
        while (src.next(ms, bytes)) {
            need(ms <= 86400000 && ms + 2000 >= last, "时间戳倒退超过 2 秒或超出一天。");
            last = std::max(ms, last);
            need(++s.packets <= 16000000, "包数超出安全限制。");
            try {
                if (handle(bytes, last,ms))
                    ++s.kept;
                else
                    ++s.skipped;
            } catch (const runtime_error &e) {
                throw runtime_error("第 " + std::to_string(s.packets) + " 包（" + std::to_string(ms) + " ms）：" +
                                    e.what());
            }
            int now = 2 + int(68 * src.pos / src.length);
            if (now != pct || s.packets % 8192 == 0) {
                pct = now;
                notify(cb, pct, L"还原轨迹与区块 · 已读取 " + std::to_wstring(s.packets) + L" 包");
            }
        }
        need(inWorld && positioned && s.chunks > 0, "回放缺少登录、位置或区块，无法生成可观看的首帧。");
        w.step(std::max(last / 50 + 1, (src.duration + 49) / 50));
        s.ticks = w.ticks;
    }
};
} // namespace
Stats convert(const std::filesystem::path &input, const std::filesystem::path &output, Progress progress) try {
    namespace fs = std::filesystem;
    notify(progress, 0, L"检查源文件与版本");
    auto hasExtension=[](const fs::path &p, const fs::path &ext) {
        auto x=p.extension().native();
        for (auto &c:x) if (c>='A' && c<='Z') c += 'a'-'A';
        return x==ext.native();
    };
    need(hasExtension(input,".mcpr") && fs::is_regular_file(input),
         "请选择一个现有的 .mcpr 录像文件。");
    need(hasExtension(output,".zip") &&
             output.filename().native().find(':') == fs::path::string_type::npos,
         "输出必须是 .zip 文件。");
    need(!fs::exists(output), "目标文件已存在，请更换文件名。工具不会覆盖已有文件。");
    auto to = fs::absolute(output);
    need(fs::is_directory(to.parent_path()), "输出文件夹不存在。请重新选择位置。");
    ReplayInput src(input);
    Engine engine(src);
    engine.s.inputBytes = fs::file_size(input);
    engine.run(src, progress);
    notify(progress, 71, L"生成首帧快照与时间轴");
    publish(to, engine.w.b, engine.columns.b, newId(), engine.s, progress,src,engine.records.b);
    return engine.s;
} catch (const std::bad_alloc &) {
    throw runtime_error("可用内存不足，请关闭其他程序或使用较短的回放。");
} catch (const std::filesystem::filesystem_error &) {
    throw runtime_error("无法访问文件。请检查路径、权限和磁盘空间。");
}
} // namespace rb

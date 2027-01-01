#include "archive.h"
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#pragma comment(lib, "ole32.lib")
#else
#include <fcntl.h>
#include <unistd.h>
#include "viewer.h"
#endif
#include <ctime>
#include <cstring>
#include <algorithm>
#include <array>
#include <charconv>
#include <string_view>
#include <cstdio>
#include <json.hpp>
#include <unzip.h>
#include <zip.h>
namespace rb {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using std::runtime_error;
#ifdef _WIN32
std::string utf8(const std::wstring &v) {
    int n = WideCharToMultiByte(CP_UTF8, 0, v.data(), int(v.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    if (n)
        WideCharToMultiByte(CP_UTF8, 0, v.data(), int(v.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring wide(const std::string &v) {
    int n = MultiByteToWideChar(CP_UTF8, 0, v.data(), int(v.size()), nullptr, 0);
    std::wstring w(n, 0);
    if (n)
        MultiByteToWideChar(CP_UTF8, 0, v.data(), int(v.size()), w.data(), n);
    return w;
}
std::string newId() {
    GUID guid{};
    wchar_t text[40]{};
    if (FAILED(CoCreateGuid(&guid)) || StringFromGUID2(guid, text, 40) != 39)
        throw runtime_error("无法创建回放标识。请重试。");
    return utf8(std::wstring(text + 1, 36));
}
#else
std::string newId() {
    std::array<unsigned char,16> buf{};
    if (::getentropy(buf.data(),buf.size()) != 0)
        throw runtime_error("无法创建回放标识。请重试。");
    buf[6]=(buf[6]&0x0f)|0x40;
    buf[8]=(buf[8]&0x3f)|0x80;
    constexpr char hex[]="0123456789abcdef";
    std::string id;
    for (size_t i=0; i<buf.size(); ++i) {
        if (i==4 || i==6 || i==8 || i==10) id.push_back('-');
        id.push_back(hex[buf[i]>>4]);
        id.push_back(hex[buf[i]&15]);
    }
    return id;
}
#endif
void notify(const Progress &fn, int pct, const std::wstring &msg) {
    if (fn && !fn(pct, msg))
        throw runtime_error("已取消转换，未发布输出文件。");
}
// MiniZip supplies the 64-bit seek/read callbacks. Keep Windows paths wide and new files exclusive.
static voidpf ZCALLBACK openFile(voidpf, const void *name, int mode) {
#ifdef _WIN32
    const auto *path = static_cast<const wchar_t *>(name);
    if ((mode & ZLIB_FILEFUNC_MODE_READWRITEFILTER) == ZLIB_FILEFUNC_MODE_READ)
        return _wfopen(path, L"rb");
    if (mode & ZLIB_FILEFUNC_MODE_CREATE)
        return _wfopen(path, L"w+bx");
#else
    const auto *path = static_cast<const char *>(name);
    if ((mode & ZLIB_FILEFUNC_MODE_READWRITEFILTER) == ZLIB_FILEFUNC_MODE_READ)
        return std::fopen(path,"rb");
    if (mode & ZLIB_FILEFUNC_MODE_CREATE) {
        int fd = ::open(path, O_CREAT | O_RDWR | O_EXCL | O_CLOEXEC, 0600);
        if (fd < 0) return nullptr;
        FILE *stream = ::fdopen(fd,"w+b");
        if (!stream) { ::close(fd); ::unlink(path); }
        return stream;
    }
#endif
    return nullptr;
}
static zlib_filefunc64_def callbacks() {
    zlib_filefunc64_def io{};
    fill_fopen64_filefunc(&io);
    io.zopen64_file = openFile;
    return io;
}
struct ReplayInput::Impl {
    unzFile file{};
    bool opened = false;
    bool done = false;
    ~Impl() {
        if (file) {
            if (opened)
                unzCloseCurrentFile(file);
            unzClose(file);
        }
    }
    unz_file_info64 info(const char *name) {
        unz_file_info64 h{};
        if (unzLocateFile(file, name, 1) != UNZ_OK ||
            unzGetCurrentFileInfo64(file, &h, nullptr, 0, nullptr, 0, nullptr, 0) != UNZ_OK)
            throw runtime_error(std::string("回放中缺少 ") + name + "，请用原始 MCPR 文件。");
        if ((h.flag & 1) || (h.compression_method != 0 && h.compression_method != Z_DEFLATED))
            throw runtime_error("不支持加密或非标准压缩的回放。");
        return h;
    }
    void start() {
        if (unzOpenCurrentFile(file) != UNZ_OK)
            throw runtime_error("不能读取压缩条目，请检查回放是否完整。");
        opened = true;
    }
    void read(void *dst, unsigned len) {
        auto p = static_cast<uint8_t *>(dst);
        while (len) {
            int got = unzReadCurrentFile(file, p, len);
            if (got <= 0)
                throw runtime_error("回放数据截断，请从服务器重新复制已封装的文件。");
            p += got;
            len -= got;
        }
    }
    void finish() {
        char c;
        int r = unzReadCurrentFile(file, &c, 1);
        opened = false;
        if (unzCloseCurrentFile(file) != UNZ_OK || r != 0)
            throw runtime_error("ZIP 校验失败，文件损坏或尚未保存完毕。");
    }
    std::string readEntry(const char *name, size_t max) {
        auto h = info(name);
        if (!h.uncompressed_size || h.uncompressed_size > max)
            throw runtime_error("回放的元数据长度异常。");
        std::string data(size_t(h.uncompressed_size), 0);
        start();
        read(data.data(), unsigned(data.size()));
        finish();
        return data;
    }
};
static void checkTree(const Json &node, int limit, int depth=0) {
    if (node.is_array()) { for (const auto& v:node) checkTree(v,limit,depth); return; }
    if (!node.is_object()) return;
    if (node.contains("id") && (node.contains("components") || node.contains("count") || node.contains("Slot")) && ++depth>limit)
        throw runtime_error("库存轨含超过录制声明层数的物品。");
    for (auto it=node.begin(); it!=node.end(); ++it) {
        auto &k=it.key();
        if (k=="custom_data" || k=="minecraft:custom_data" || k=="!minecraft:custom_data" || k=="!custom_data")
            throw runtime_error("库存轨含未清理的 custom_data。");
        checkTree(it.value(),limit,depth);
    }
}
static uint64_t validateTrack(std::string_view data, int layers) {
    int64_t last=-1, seq=0, top=0; std::string who;
    while (!data.empty()) {
        auto end = data.find(char(10));
        if (end==std::string_view::npos || !end || end>16*1024*1024) throw runtime_error("库存事件截断或过大。");
        auto e=Json::parse(data.substr(0,end), [](int d,Json::parse_event_t,Json&){
            if (d>96) throw runtime_error("库存结构嵌套过深。"); return true;
        });
        if (!seq) who=e.value("uuid","");
        int64_t ms=e.value("ms",-1LL);
        bool good=e.value("v",0)==1 && e.value("seq",-1LL)==seq && ms>=last && ms<=86400000 &&
            !who.empty() && e.value("uuid","")==who && !e.contains("incomplete");
        if (e.contains("kind")) {
            auto kind=e.value("kind","");
            good=good && seq && !e.value("actor","").empty() && !e.contains("slot");
            if (kind=="cmd") good=good && !e.value("command","").empty() && !e.contains("item");
            else if (kind=="etc") {
                auto cell=e.value("cell",-2LL); auto action=e.value("action","");
                good=good && e.value("page",0LL)>0 && cell>=-1 && cell<45 &&
                     (action=="initial" || action=="add" || action=="remove") &&
                     (cell==-1 ? (action=="initial" && !e.contains("item")) :
                      (e.at("item").is_object() && e.at("item").value("count",0)>0 && e.at("snbt").is_string()));
            } else good=false;
        } else if (e.contains("slot")) {
            auto slot=e.value("slot",-1LL);
            good=good && seq && slot>=0 && slot<69+top && e.contains("item") && (e.at("item").is_null() || e.at("item").is_object());
        } else {
            top=e.value("size",-1LL); auto held=e.value("selected",-1LL);
            good=good && top>=0 && top<=512 && held>=0 && held<9 && e.contains("menu");
        }
        if(!good) throw runtime_error("库存轨顺序、采样或槽位异常，拒绝标为完整。");
        checkTree(e,layers); last=ms; ++seq; data.remove_prefix(end+1);
    }
    return seq;
}
ReplayInput::ReplayInput(const fs::path &path) : file(std::make_unique<Impl>()) {
    auto io = callbacks();
    auto &z = *file;
    z.file = unzOpen2_64(path.c_str(), &io);
    if (!z.file)
        throw runtime_error("无法打开 MCPR 压缩包。请检查文件路径、读取权限及下载完整性。");
    unz_global_info64 g{};
    if (unzGetGlobalInfo64(z.file, &g) != UNZ_OK || g.number_entry > 32768)
        throw runtime_error("ZIP 目录损坏或条目过多。");
    int meta = 0, stream = 0, checks = 0, marks=0, tracks=0, seals=0;
    for (uint64_t i = 0; i < g.number_entry; i++) {
        char name[512]{};
        unz_file_info64 h{};
        if ((i ? unzGoToNextFile(z.file) : unzGoToFirstFile(z.file)) != UNZ_OK ||
            unzGetCurrentFileInfo64(z.file, &h, name, 511, nullptr, 0, nullptr, 0) != UNZ_OK ||
            h.size_filename > 510 || strlen(name) != h.size_filename)
            throw runtime_error("压缩目录长度异常。");
        std::string_view n(name);
        meta += n == "metaData.json";
        stream += n == "recording.tmcpr";
        checks += n == "recording.tmcpr.crc32";
        marks += n=="markers.json"; tracks += n=="inventory.jsonl"; seals += n=="inventory-format.json";
    }
    if (meta != 1 || stream != 1 || checks > 1 || marks>1)
        throw runtime_error("回放缺少或重复包含必要条目，无法识别为 ReplayMod MCPR。");
    auto text = z.readEntry("metaData.json", 1024 * 1024);
    try {
        auto doc = Json::parse(text, [](int d, Json::parse_event_t, Json &) {
            if (d > 32)
                throw runtime_error("元数据嵌套过深。");
            return true;
        });
        originalMeta=text;
        for (auto v : releases) if (doc.at("mcversion")==std::string(v.name) && doc.at("protocol")==v.protocol) release=v;
        if (doc.at("fileFormat")!="MCPR" || !release.protocol || doc.at("fileFormatVersion")!=14)
            throw runtime_error("需要 Minecraft 1.21–1.21.11 对应协议的 MCPR v14，不能用改版本号代替转换。");
        if (marks) markers=z.readEntry("markers.json",16u<<20);
        if (tracks || seals) {
            if (tracks!=1 || seals!=1) throw runtime_error("库存轨不完整，请从服务器复制完整原件。");
            seal=z.readEntry("inventory-format.json",4096);
            auto format=Json::parse(seal);
            // Both legacy and current seals count the outer stack, not only the contents.
            if (format.at("layers")!=3 && format.at("layers")!=4) throw runtime_error("不支持的库存层数。");
            layers=format.at("layers").get<int>();
            sealed=format.at("schema")==1 && (!format.contains("nestedLayers") || format.at("nestedLayers")==layers-1) && format.at("crc")==z.info("recording.tmcpr").crc;
            if (!sealed) throw runtime_error("库存轨与录像流校验不符。");
            inventory=z.readEntry("inventory.jsonl",128u<<20);
            events=validateTrack(inventory,layers);
        }
        if (!doc.at("duration").is_number_integer() || doc.at("duration") < 0 || doc.at("duration") > 86400000)
            throw runtime_error("时间轴超出范围，请使用不超过 24 小时的单段回放。");
        duration = doc.at("duration").get<uint32_t>();
    } catch (const Json::exception &) {
        throw runtime_error("无法解析回放元数据或库存轨，请使用完整的 1.21 系列 MCPR 文件。");
    }
    if (checks) {
        auto t = z.readEntry("recording.tmcpr.crc32", 32);
        while (!t.empty() && isspace((unsigned char)t.back()))
            t.pop_back();
        uint32_t check = 0;
        auto r = std::from_chars(t.data(), t.data() + t.size(), check);
        if (r.ec != std::errc() || r.ptr != t.data() + t.size() || check != z.info("recording.tmcpr").crc)
            throw runtime_error("回放自身 CRC 与 ZIP 不一致。请使用未损坏的原件。");
    }
    length = z.info("recording.tmcpr").uncompressed_size;
    if (length < 9 || length > 2ull * 1024 * 1024 * 1024)
        throw runtime_error("录制流为空或超过 2 GiB。请选用更短的录像。");
    z.start();
}
ReplayInput::~ReplayInput() = default;
bool ReplayInput::next(uint32_t &ms, Bytes &raw) {
    if (pos == length) {
        if (!file->done) {
            file->finish();
            file->done = true;
        }
        return false;
    }
    uint8_t h[8];
    if (length - pos < 9)
        throw runtime_error("回放末尾缺少数据包头。");
    file->read(h, 8);
    pos += 8;
    auto be32=[](const uint8_t *p) -> uint32_t {
        return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | p[3];
    };
    ms = be32(h);
    auto len = be32(h+4);
    if (!len || len > 8388608 || len > length - pos)
        throw runtime_error("遇到损坏或超过 8 MiB 的数据包，已停止转换。");
    raw.resize(len);
    file->read(raw.data(), len);
    pos += len;
    return true;
}
// Write next to the destination and verify compressed output byte for byte before publishing.
struct Staging {
    fs::path path;
    zipFile zip{};
    bool owned = false;
    ~Staging() {
        if (zip)
            zipClose(zip, nullptr);
        if (owned) {
            std::error_code ignored;
            fs::remove(path, ignored);
        }
    }
    void write(const char *name, View bytes, const Progress &progress) {
        zip_fileinfo stamp{};
        std::tm now{};
        auto t=std::time(nullptr);
#ifdef _WIN32
        if (localtime_s(&now,&t))
#else
        if (!localtime_r(&t,&now))
#endif
            throw runtime_error("无法读取系统时间。");
        stamp.tmz_date = {now.tm_sec,now.tm_min,now.tm_hour,
                          now.tm_mday,now.tm_mon,now.tm_year+1900};
        if (zipOpenNewFileInZip64(zip, name, &stamp, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED, 5, 0) != ZIP_OK)
            throw runtime_error("不能创建 ZIP 内文件。");
        for (size_t i = 0; i < bytes.size();) {
            unsigned n = unsigned(std::min<size_t>(bytes.size() - i, 1u << 20));
            if (zipWriteInFileInZip(zip, bytes.data() + i, n) != ZIP_OK)
                throw runtime_error("写入失败，请检查剩余磁盘空间。");
            i += n;
            if (progress)
                notify(progress, 72 + int(19 * i / bytes.size()), L"压缩 Flashback 动作流");
        }
        if (zipCloseFileInZip(zip) != ZIP_OK)
            throw runtime_error("压缩文件写入不完整。");
    }
};
struct Reopen {
    unzFile file{};
    ~Reopen() {
        if (file)
            unzClose(file);
    }
    void verify(const char *name, View bytes, const Progress &progress) {
        if (unzLocateFile(file, name, 1) != UNZ_OK || unzOpenCurrentFile(file) != UNZ_OK)
            throw runtime_error("无法复读输出的归档条目。");
        std::array<uint8_t, 65536> tmp;
        size_t p = 0;
        int n = 0;
        while ((n = unzReadCurrentFile(file, tmp.data(), unsigned(tmp.size()))) > 0) {
            if (size_t(n) > bytes.size() - p || memcmp(tmp.data(), bytes.data() + p, n))
                throw runtime_error("压缩前后内容不同，已取消输出。");
            p += n;
            if (progress && p % 1048576 == 0)
                notify(progress, 92 + int(6 * p / bytes.size()), L"重新解压，逐字节验证");
        }
        if (n < 0 || p != bytes.size() || unzCloseCurrentFile(file) != UNZ_OK)
            throw runtime_error("重读校验不通过，未发布文件。");
    }
};
static View bytesOf(const std::string& data) { return {reinterpret_cast<const uint8_t*>(data.data()),data.size()}; }
static std::string makeViewer(const ReplayInput& source) {
    if (source.inventory.empty()) return {};
#ifdef _WIN32
    auto h=FindResourceW(nullptr,MAKEINTRESOURCEW(102),RT_RCDATA);
    if (!h) throw runtime_error("缺少库存查看器。");
    auto ptr=static_cast<const char*>(LockResource(LoadResource(nullptr,h)));
    if (!ptr) throw runtime_error("无法载入库存查看器。");
    std::string html(ptr,SizeofResource(nullptr,h));
#else
    std::string html(reinterpret_cast<const char*>(viewerBytes),sizeof(viewerBytes));
#endif
    html+="<script type=application/json id=events>";
    for (char c:source.inventory) {
        if (c==60) { html.push_back(char(92)); html+="u003c"; } else html.push_back(c);
    }
    html+="</script><script>init("+std::to_string(source.duration)+")</script>";
    return html;
}
void publish(const fs::path &to, View stream, View cache, const std::string &uuid, Stats &s,
             const Progress &report, const ReplayInput& source, View records) {
    auto io = callbacks();
    Staging tmp{to.parent_path() / (".rb-" + uuid + ".tmp")};
    tmp.zip = zipOpen2_64(tmp.path.c_str(), APPEND_STATUS_CREATE, nullptr, &io);
    if (!tmp.zip)
        throw runtime_error("无法在输出目录新建文件。请检查权限、路径长度或换一个目录。");
    tmp.owned = true;
    const auto titleUtf8 = to.stem().u8string();
    std::string title(reinterpret_cast<const char*>(titleUtf8.data()),titleUtf8.size());
    if (title.size() > 200)
        title = "ReplayBridge " + uuid.substr(0, 8);
    std::replace(title.begin(), title.end(), char(0), char(32));
    Json meta = {{"uuid", uuid},         {"name", title},           {"version_string", std::string(source.release.name)},
                 {"data_version", source.release.data}, {"protocol_version", source.release.protocol}, {"total_ticks", s.ticks}};
    meta["chunks"]["c0.flashback"] = {{"duration", s.ticks}, {"forcePlaySnapshot", false}};
    const std::string j = meta.dump(2);
    View jv(reinterpret_cast<const uint8_t *>(j.data()), j.size());
    tmp.write("metadata.json", jv, {});
    auto viewer=makeViewer(source);
    std::string summary=Json{{"schema",1},{"packets",s.packets},{"not_played",s.skipped},{"unparsed",s.unparsed},
        {"inventory_events",source.events},{"layers",source.layers},{"nestedLayers",source.layers-1},{"protocol",source.release.protocol}}.dump(2);
    std::vector<std::pair<const char*,View>> extras={
        {"inventory.html",bytesOf(viewer)},{"inventory.jsonl",bytesOf(source.inventory)},
        {"iseeyou/summary.json",bytesOf(summary)},{"iseeyou/metaData.json",bytesOf(source.originalMeta)},
        {"iseeyou/markers.json",bytesOf(source.markers)}, {"iseeyou/packets.bin",records},
        {"iseeyou/inventory-format.json",bytesOf(source.seal)}};
    for(auto& [name,bytes]:extras) if(!bytes.empty()) tmp.write(name,bytes,{});
    auto segment = [&](int begin, int end) {
        return [&, begin, end](int p, const std::wstring &text) {
            notify(report, begin + (end - begin) * (p - 72) / 19, text);
            return true;
        };
    };
    tmp.write("c0.flashback", stream, segment(72, 79));
    if (!cache.empty())
        tmp.write("level_chunk_caches/0", cache, segment(79, 91));
    int code = zipClose(tmp.zip, nullptr);
    tmp.zip = nullptr;
    if (code != ZIP_OK)
        throw runtime_error("无法完成 ZIP 封装，请检查磁盘空间。");
    notify(report, 92, L"检查归档和 CRC");
    {
        Reopen z{unzOpen2_64(tmp.path.c_str(), &io)};
        if (!z.file)
            throw runtime_error("输出文件无法重新打开。");
        z.verify("metadata.json", jv, {});
        for(auto& [name,bytes]:extras) if(!bytes.empty()) z.verify(name,bytes,{});
        z.verify("c0.flashback", stream, segment(92, 94));
        if (!cache.empty())
            z.verify("level_chunk_caches/0", cache, segment(95, 97));
    }
    notify(report, 99, L"校验通过，正在安全保存");
    s.outputBytes = fs::file_size(tmp.path);
#ifdef _WIN32
    if (!MoveFileExW(tmp.path.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH))
        throw runtime_error("无法保存：目标已存在或无写入权限。请更换输出文件名。");
    tmp.owned = false;
#else
    // Link a complete, synced file without ever replacing an existing destination.
    int fd = ::open(tmp.path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) throw runtime_error("无法打开待发布的回放。");
    int synced = ::fsync(fd);
    if (::close(fd) != 0 || synced != 0) throw runtime_error("回放未能刷盘。");
    if (::link(tmp.path.c_str(), to.c_str()) != 0)
        throw runtime_error("无法保存：目标已存在或无写入权限。请更换输出文件名。");
    // Staging owns only the hidden temporary name, not the published link.
    int dir = ::open(to.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) throw runtime_error("无法打开目标目录进行刷盘校验。");
    synced = ::fsync(dir);
    if (::close(dir) != 0 || synced != 0) throw runtime_error("目录同步失败，保留原录像。");
#endif
}
} // namespace rb

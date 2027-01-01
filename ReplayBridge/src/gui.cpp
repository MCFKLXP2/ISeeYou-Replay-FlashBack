#include "bridge.h"
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include "gui_assets.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")

namespace rb {
namespace {
using namespace art;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
using Str = std::wstring;
constexpr wchar_t title[] = L"映迹 · ReplayBridge";
constexpr UINT finished = WM_APP + 35;
constexpr auto center = StringAlignmentCenter;

Str fromUTF8(const char* s) {
    int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (len < 2) return L"转换器没有提供详细原因。";
    Str text(len, 0);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, text.data(), len);
    text.pop_back(); return text;
}

Str sizeText(uint64_t bytes) {
    constexpr const wchar_t* unit[]{L"B",L"KB",L"MB",L"GB",L"TB"};
    double n = double(bytes); int i = 0;
    while (n >= 1024 && i < 4) { n /= 1024; ++i; }
    wchar_t number[64];
    swprintf_s(number, i == 0 ? L"%.0f %s" : L"%.1f %s", n, unit[i]); return number;
}

bool isExt(const fs::path& file, const wchar_t* ext) {
    return _wcsicmp(file.extension().c_str(), ext) == 0;
}

// Keep ordinary paths for the Shell and labels; use extended paths for long names on disk.
fs::path diskPath(const fs::path& file) {
    const auto& s=file.native();
    if (s.size() < 232 || !file.is_absolute() || s.starts_with(LR"(\\?\)") || s.starts_with(LR"(\\.\)")) return file;
    if (s.starts_with(LR"(\\)")) return LR"(\\?\UNC\)" + s.substr(2);
    return LR"(\\?\)" + s;
}

// Fail closed on inaccessible folders, symlinks and ambiguous filesystem errors.
bool available(const fs::path& file) {
    std::error_code ec;
    auto s = fs::symlink_status(diskPath(file), ec);
    return s.type() == fs::file_type::not_found;
}

fs::path suggest(const fs::path& file) {
    auto base = file.stem().wstring();
    if (base.size() > 228) {
        base.resize(228);
        if (IS_HIGH_SURROGATE(base.back())) base.pop_back();
    }
    base += L"-flashback";
    for (int i=1; i<=999; ++i) {
        auto p = file.parent_path() / (base + (i==1 ? L"" : L" (" + std::to_wstring(i) + L")") + L".zip");
        if (available(p)) return p;
        if (i == 1 && GetFileAttributesW(diskPath(p).c_str()) == INVALID_FILE_ATTRIBUTES) break;
    }
    return {};
}

// Encode to memory first. CREATE_NEW prevents any in-place replacement, even across processes.
bool savePreview(Bitmap& bmp, const fs::path& p) {
    if (!p.is_absolute() || !isExt(p,L".png") || p.filename().wstring().find(L':') != Str::npos) return false;
    constexpr CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    ComPtr<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || bmp.Save(stream.Get(), &png) != Ok) return false;
    STATSTG stat{}; HGLOBAL mem{};
    if (FAILED(stream->Stat(&stat,STATFLAG_NONAME)) || stat.cbSize.HighPart ||
        FAILED(GetHGlobalFromStream(stream.Get(), &mem))) return false;
    void* data = GlobalLock(mem); if (!data) return false;
    HANDLE out = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written{}; bool ok = false;
    if (out != INVALID_HANDLE_VALUE) {
        ok = WriteFile(out, data, stat.cbSize.LowPart, &written, nullptr) && written == stat.cbSize.LowPart;
        CloseHandle(out);
    }
    GlobalUnlock(mem); return ok;
}

enum class Control { None, Source, Dest, Action, Help };
RectF boundsOf(Control control) {
    switch (control) {
        case Control::Source: return {52,225,487,123};
        case Control::Dest: return {52,397,487,64};
        case Control::Action: return {705,529,163,52};
        case Control::Help: return {599,423,269,38};
        default: return {};
    }
}

// Only the worker touches final results until the UI calls join(). Live status is sampled by a timer.
struct Worker {
    std::thread thread;
    std::atomic_bool stop = false, done = false;
    std::mutex guard;
    Str stage, error;
    int percent = 0;
    Stats stats{};
    bool succeeded = false;

    void requestStop() { stop.store(true); }
    ~Worker() { requestStop(); if (thread.joinable()) thread.join(); }
    void start(HWND hwnd, fs::path input, fs::path output) {
        stop = false; done = false; percent = 0; succeeded = false;
        error.clear(); stage.clear(); stats = {};
        thread = std::thread([this, hwnd, input=std::move(input), output=std::move(output)] {
            try {
                stats = convert(input,output,[this](int p, const Str& caption) {
                    if (stop) return false;
                    std::lock_guard lock(guard);
                    percent = std::clamp(p,0,100); stage = caption;
                    return !stop.load();
                });
                succeeded = true;
            } catch (const std::exception& e) {
                try { error = fromUTF8(e.what()); } catch (...) {}
            } catch (...) {}
            done.store(true); PostMessageW(hwnd,finished,0,0);
        });
    }
};

enum class Page { Empty, Ready, Running, Success, Cancelled, Failure };
struct Window {
    HWND hwnd{};
    fs::path source, dest;
    Str sourceSize, message, error;
    Page page = Page::Empty;
    Worker worker;
    bool closing = false, keyboard = false, dialog = false, tracking = false;
    Control hover = Control::None, down = Control::None, focus = Control::Source;
    int percent = 0;
    REAL scale = 1;
    int left = 0, top = 0;
    bool running() const { return page == Page::Running; }
    bool stopping() const { return running() && worker.stop; }
    bool enabled(Control id) const {
        if (id == Control::Action) return !source.empty() && !stopping();
        if (id == Control::Source) return !running();
        if (id == Control::Dest) return !running() && !source.empty();
        return id == Control::Help && !closing;
    }
    bool hot(Control id) const { return enabled(id) && (hover == id || (keyboard && focus == id)); }
    void refresh() { if (hwnd) InvalidateRect(hwnd,nullptr,FALSE); }

    void draw(Canvas& c) const {
        using I = Canvas;
        c.box({0,0,width,height},0xf3f7fb);
        c.panorama();
        c.symbol(I::Logo,34,24,0x245ece,0x2bc7ab,.91f);
        c.text(title,{62,18,230,33},16,ink,true);
        c.text(L"回放格式转换",{31,52,218,51},32,ink,true);
        c.card({249,63,176,29},14,0xf9fdff,0xc6e1f4);
        c.disk(266,77,4,0x15b495);
        c.text(L"MC 1.21 – 1.21.11",{276,63,145,29},12.5f,0x245580,true);
        c.text(L"ReplayMod  ·  MCPR",{32,101,174,29},15,muted,true);
        c.symbol(I::Arrow,205,106,blue,blue,.82f);
        c.text(L"Flashback  ·  ZIP",{235,101,180,29},15,muted,true);

        auto panel=[&](RectF a) {
            auto shadow=a; shadow.Y+=3; c.card(shadow,17,0xeaf0f6); c.card(a,17,paper,line);
        };
        panel({30,166,531,318}); panel({579,166,311,318}); panel({30,504,860,102});
        auto step=[&](REAL y,const wchar_t* n,const wchar_t* label) {
            c.card({52,y,27,22},7,0xeaf2ff);
            c.text(n,{52,y,27,22},12,blue,true,center);
            c.text(label,{86,y-4,160,30},16,ink,true);
        };
        step(187,L"01",L"源回放");
        bool active = hot(Control::Source);
        auto src = boundsOf(Control::Source);
        c.card(src,12,active?0xe9f3ff:0xf5f9ff,active?blue:0x9cbeed,source.empty());
        if (source.empty()) {
            c.disk(184,286,30,0xddeeff); c.symbol(I::Upload,167,269,blue,blue,1.4f);
            c.text(L"拖入 .mcpr 文件",{231,245,295,36},20,ink,true);
            c.text(L"或",{231,289,28,32},14,muted);
            c.card({261,287,105,35},9,active?0x144eaf:blue);
            c.text(L"选择文件",{261,287,105,35},14,paper,true,center);
        } else {
            c.symbol(I::File,72,247,blue,0x8bbffb,1.62f);
            c.text(source.filename().wstring(),{122,241,316,31},16,ink,true,StringAlignmentNear,true);
            c.text(L"MCPR   /   " + sourceSize,{122,271,305,22},13,muted);
            c.text(running()?L"转换中":L"重新选择",{442,252,79,34},13,running()?muted:blue,true,center);
            c.text(source.wstring(),{72,301,447,31},13,muted,false,StringAlignmentNear,true);
        }
        step(362,L"02",L"输出文件");
        c.text(L"自动避开同名文件",{332,359,207,27},13,muted,false,StringAlignmentFar);
        c.card(boundsOf(Control::Dest),11,hot(Control::Dest)?0xf0f6ff:0xf9fbfd,hot(Control::Dest)?blue:line);
        c.symbol(I::Folder,68,416,source.empty()?light:blue,0xdbeaff,1.05f);
        if (dest.empty()) c.text(source.empty()?L"默认与源回放同目录，另存为 ZIP":L"请选择一个未被占用的 ZIP 文件名",{103,404,331,49},14,muted);
        else {
            c.text(dest.filename().wstring(),{103,402,328,28},14,ink,true,StringAlignmentNear,true);
            c.text(dest.parent_path().wstring(),{103,428,331,24},13,muted,false,StringAlignmentNear,true);
        }
        c.text(L"更改路径",{445,411,80,34},13,enabled(Control::Dest)?blue:light,true,center);

        c.text(L"安全处理",{598,181,125,34},17,ink,true);
        c.card({780,186,88,24},12,0xe2f7ef);
        c.symbol(I::Lock,789,190,mint,paper,.66f); c.text(L"始终开启",{808,186,60,24},12,mint,true);
        auto rule=[&](REAL y, I::Symbol icon, Ink bg, Ink fg, Ink a, const wchar_t* label, const wchar_t* note) {
            c.card({601,y,39,39},11,bg); c.symbol(icon,609,y+8,fg,a,.97f);
            c.text(label,{651,y-5,222,25},14,ink,true); c.text(note,{651,y+18,222,25},13,muted);
        };
        rule(234,I::Layers,0xe8efff,0x3f61d4,0x729cfa,L"外盒内保留三层",L"保留药效、附魔与名称");
        rule(294,I::Clean,0xe0f7f0,0x058875,0x42c4a4,L"移除物品自定义数据",L"不保留 custom_data 标签");
        rule(354,I::Cube,0xfff2de,0xb96924,0xffcc79,L"未知方块替换为空气",L"降低不兼容导致的崩溃风险");
        c.box({601,412,267,1},line);
        c.symbol(I::Info,600,432,hot(Control::Help)?blue:muted,paper,.83f);
        c.text(page==Page::Success?L"转换明细与播放说明":L"使用说明与注意事项",{627,422,208,39},14,hot(Control::Help)?blue:muted,true);
        c.path({{858,437},{863,442},{858,447}},hot(Control::Help)?blue:muted,1.6f);
        drawStatus(c);
        if (keyboard && enabled(focus)) {
            auto a=boundsOf(focus); a.Inflate(4,4);
            Pen focusPen(color(blue),1.5f); focusPen.SetDashStyle(DashStyleDot); c.g.DrawRectangle(&focusPen,a);
        }
    }

    void drawStatus(Canvas& c) const {
        using I = Canvas;
        bool ok = page == Page::Success, bad = page == Page::Failure, busy = running();
        Ink accent = ok?mint:bad?0xc34d37:blue;
        Str summary, detail, button = L"开始转换";
        switch (page) {
        case Page::Empty: summary=L"等待选择回放"; detail=L"1.21 系列 · 自动识别协议，不修改源文件。"; break;
        case Page::Ready: summary = dest.empty() ? L"需要选择输出位置" : L"已准备好转换";
            if (dest.empty()) button=L"选择位置";
            detail=L"将生成新的 ZIP 文件。回放中未记录的私人背包内容无法补录。"; break;
        case Page::Running:
            button=stopping()?L"正在取消":L"取消转换";
            summary=stopping()?L"等待当前步骤结束…":(message.empty()?L"正在读取回放…":message); break;
        case Page::Success:
            summary=L"转换完成   ·   " + sizeText(worker.stats.outputBytes)+L"  ·  已净化 "+std::to_wstring(worker.stats.custom)+L" 项数据，清空 "+std::to_wstring(worker.stats.blocks)+L" 格"; button=L"定位文件";
            detail=worker.stats.inventoryEvents ? L"库存已保留 · 从 ZIP 提取 inventory.html，用浏览器查看。" : L"无私人库存轨 · 请将 ZIP 放入同版 Flashback 的回放目录。"; break;
        case Page::Cancelled: summary=L"已取消转换"; detail=L"源回放未改变。确认输出位置后，可重新开始。"; break;
        case Page::Failure: summary=L"转换未完成"; button=L"重新转换"; detail=error; break;
        }
        c.disk(76,555,24,ok?0xe1f7f0:bad?0xffece8:0xeaf2ff);
        c.symbol(ok?I::Check:bad?I::Warning:busy?I::Play:I::Lock,64,543,accent,paper);
        c.text(summary,{115,525,479,30},16,bad?accent:ink,true);
        if (busy) {
            c.text(std::to_wstring(percent)+L"%",{598,525,77,30},16,accent,true,StringAlignmentFar);
            c.card({118,565,555,8},4,0xe4edf7);
            if (percent) c.card({118,565,std::max(8.f,5.55f*percent),8},4,blue);
        } else c.text(detail,{115,555,573,30},14,muted);
        bool on=enabled(Control::Action), over=hot(Control::Action);
        auto box=boundsOf(Control::Action);
        Ink back=on?(busy?(over?0xffe3dc:0xfff1ee):(ok?(over?0x046450:mint):(over?0x174eb5:blue))):0xe1e9f3;
        Ink fg=on?(busy?0xb23a27:paper):0x6b7e94;
        if (down == Control::Action && over) box.Y+=1;
        c.card(box,12,back);
        c.symbol(ok?I::Folder:busy?I::Stop:I::Play,731,box.Y+16,fg,ok?mint:fg,.84f);
        c.text(button,{752,box.Y,91,box.Height},16,fg,true,center);
    }

    void setSource(const fs::path& file) {
        if (!isExt(file,L".mcpr")) throw std::runtime_error("请选择一个 ReplayMod 的 .mcpr 文件，不能选择 ZIP 或其他格式。");
        auto src = fs::absolute(file).lexically_normal(); std::error_code ec;
        if (!fs::is_regular_file(diskPath(src), ec)) throw std::runtime_error("找不到源回放，或没有读取权限。请重新选择文件。");
        auto bytes = fs::file_size(diskPath(src),ec);
        if (ec) throw std::runtime_error("无法读取回放大小，请检查源文件权限。");
        auto output = suggest(src);
        sourceSize = sizeText(bytes); source = std::move(src); dest = std::move(output);
        ready();
    }
    void ready() {
        page=Page::Ready; error.clear(); focus=dest.empty()?Control::Dest:Control::Action; refresh();
    }
    void alert(const Str& s, UINT flags=MB_ICONWARNING) {
        bool prev=std::exchange(dialog,true);
        MessageBoxW(hwnd,s.c_str(),title,flags|MB_OK); dialog=prev;
    }
    void pick(bool save) {
        ComPtr<IFileDialog> dlg;
        HRESULT hr = CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog,
            nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg));
        if (FAILED(hr)) { alert(L"无法打开文件选择器。请检查 Windows 桌面组件。"); return; }
        COMDLG_FILTERSPEC filter = save ? COMDLG_FILTERSPEC{L"Flashback 回放 (*.zip)", L"*.zip"}
                                       : COMDLG_FILTERSPEC{L"ReplayMod 回放 (*.mcpr)", L"*.mcpr"};
        dlg->SetFileTypes(1,&filter);
        dlg->SetDefaultExtension(save?L"zip":L"mcpr");
        dlg->SetTitle(save ? L"选择输出位置（请使用新文件名，不会覆盖已有文件）" : L"选择 Minecraft 1.21 系列回放");
        dlg->SetOkButtonLabel(save ? L"选择位置" : L"打开回放");
        auto options = FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT;
        dlg->SetOptions(options | (save ? FOS_NOTESTFILECREATE : FOS_FILEMUSTEXIST));
        if (save) {
            auto previous = dest.empty()?source:dest;
            ComPtr<IShellItem> folder;
            if (SUCCEEDED(SHCreateItemFromParsingName(previous.parent_path().c_str(),nullptr,IID_PPV_ARGS(&folder))))
                dlg->SetFolder(folder.Get());
            auto proposed = (dest.empty() || !available(dest)) ? suggest(source).filename() : dest.filename();
            dlg->SetFileName(proposed.empty()?L"flashback.zip":proposed.c_str());
        }
        dialog=true; hr = dlg->Show(hwnd); dialog=false;
        if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
        ComPtr<IShellItem> item; PWSTR name = nullptr;
        if (FAILED(hr) || FAILED(dlg->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&name))) {
            alert(L"未能获取本地文件路径，请重新选择。"); return;
        }
        std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> owned(name,&CoTaskMemFree);
        fs::path path(name);
        if (!save) { setSource(path); return; }
        if (!isExt(path,L".zip") || path.filename().wstring().find(L':') != Str::npos) {
            alert(L"输出文件名必须以 .zip 结尾。"); return;
        }
        if (!available(path)) { alert(L"该文件已存在或路径不可用。请改用一个新的 ZIP 文件名。"); return; }
        dest = std::move(path); ready();
    }
    void help() {
        Str report;
        if(page==Page::Success){
            const auto& s=worker.stats;
            report=L"本次转换 · "+std::to_wstring(s.ticks/1200)+L" 分 "+std::to_wstring(s.ticks/20%60)+L" 秒\n"
                L"读取 "+std::to_wstring(s.packets)+L" 包，未进入播放轨 "+std::to_wstring(s.skipped)+L" 包（含不支持的内容）\n"
                L"检查 "+std::to_wstring(s.items)+L" 件次物品，移除 "+std::to_wstring(s.custom)+L" 项 custom_data\n"
                L"其他裁剪 "+std::to_wstring(s.pruned)+L" 次，清空 "+std::to_wstring(s.blocks)+L" 处未知方块引用\n"
                L"保留 "+std::to_wstring(s.aux)+L" 条方块实体记录，复用 "+std::to_wstring(s.reused)+L" 次区块\n"
                L"库存变更 "+std::to_wstring(s.inventoryEvents)+L" 条，保真轨未解析 "+std::to_wstring(s.unparsed)+L" 包\n\n";
        }
        alert(report+L"如何播放转换后的回放？\n\n"
              L"1. 选择或拖入一个 .mcpr 文件。支持 1.21–1.21.11（协议 767–774），请用录制时的同版 Flashback。\n\n"
              L"2. 确认输出路径，点击“开始转换”。程序不会修改源回放，也不会覆盖已有文件。\n\n"
              L"3. 点击“定位文件”，将 ZIP 原样放入安装了对应版本 Flashback 的游戏目录：\n"
              L".minecraft/flashback/replays/\n使用独立实例时，请放到该实例的游戏目录。无需解压。\n\n"
              L"最外层不计，保留盒内三层；旧档遵循原录制深度。新录制的库存请从 ZIP 提取 inventory.html 离线查看；旧录像不能补录。\n"
              L"请在 Flashback 中手动选择跟拍玩家。长回放向后跳转可能需要等待。无法保证所有模组组合都能播放，请保留原件。\n\n"
              L"快捷键：Ctrl+O 选源文件，Ctrl+S 更改输出，Tab 切换，回车确认，Esc 请求取消，F1 查看本说明。", MB_ICONINFORMATION);
    }
    void locate() {
        auto item=ILCreateFromPathW(dest.c_str());
        auto hr = item ? SHOpenFolderAndSelectItems(item,0,nullptr,0) : E_FAIL;
        if (item) ILFree(item);
        if (FAILED(hr)) alert(L"无法打开资源管理器。请在以下位置查找回放：\n\n"+dest.wstring());
    }
    void begin() {
        if (dest.empty() || !available(dest)) {
            if (!dest.empty()) alert(L"输出位置已被占用或无法访问。请另选位置，原文件不会被覆盖。");
            pick(true); return;
        }
        if (!SetTimer(hwnd,1,80,nullptr)) throw std::runtime_error("无法启动进度计时器，请重试。");
        try { worker.start(hwnd,diskPath(source),diskPath(dest)); } catch (...) { KillTimer(hwnd,1); throw; }
        page=Page::Running; percent=0; message.clear(); error.clear(); focus=Control::Action;
        DragAcceptFiles(hwnd,FALSE); refresh();
    }
    void finish() {
        if (!running() || !worker.done) return;
        KillTimer(hwnd,1); worker.thread.join();
        if (closing) { DestroyWindow(hwnd); return; }
        DragAcceptFiles(hwnd,TRUE);
        if (worker.succeeded) page = Page::Success;
        else if (worker.stop) page = Page::Cancelled;
        else {
            page=Page::Failure;
            error=worker.error.empty()?L"发生未知错误，请确认回放版本与文件完整性。":worker.error;
        }
        refresh();
        if (page==Page::Failure) alert(L"转换未完成\n\n"+error+L"\n\n请确认文件完整、协议对应录制版本，输出目录有写入权限且磁盘空间充足。",MB_ICONERROR);
    }
    void progress() {
        if (!running()) return;
        if (worker.done) { finish(); return; }
        std::lock_guard lock(worker.guard);
        if (percent!=worker.percent || message!=worker.stage) {
            percent=worker.percent; message=worker.stage; refresh();
        }
    }
    void command(Control id) {
        if (!enabled(id) || dialog) return;
        focus=id;
        switch (id) {
        case Control::Source: pick(false); break;
        case Control::Dest: pick(true); break;
        case Control::Action:
            if (running()) { worker.requestStop(); refresh(); }
            else if (page == Page::Success) locate();
            else begin();
            break;
        case Control::Help: help(); break;
        default: break;
        }
    }
    void drop(HDROP files) {
        struct Release { HDROP handle; ~Release() { DragFinish(handle); } } guard{files};
        if (running() || dialog) return;
        if (DragQueryFileW(files,0xffffffff,nullptr,0) != 1) { alert(L"请一次只拖入一个 .mcpr 文件。"); return; }
        UINT len=DragQueryFileW(files,0,nullptr,0);
        Str path(size_t(len)+1,0);
        path.resize(DragQueryFileW(files,0,path.data(),len+1));
        setSource(path);
    }
    Control hit(POINT cursor) const {
        for (auto id:{Control::Source,Control::Dest,Control::Action,Control::Help})
            if (enabled(id) && boundsOf(id).Contains((cursor.x-left)/scale,(cursor.y-top)/scale)) return id;
        return Control::None;
    }
    void key(WPARAM code) {
        if (dialog || closing) return;
        if (code==VK_ESCAPE) { if (running()) command(Control::Action); return; }
        if (code==VK_F1) { command(Control::Help); return; }
        if (GetKeyState(VK_CONTROL) & 0x8000) {
            if (code=='O') command(Control::Source);
            if (code=='S') command(Control::Dest);
            return;
        }
        if (code==VK_TAB) {
            int step=(GetKeyState(VK_SHIFT)&0x8000)?3:1;
            for (int i=0;i<4;i++) {
                focus=Control(1+(int(focus)-1+step)%4); if (enabled(focus)) break;
            }
            keyboard=true; refresh();
        } else if (code==VK_RETURN || code==VK_SPACE) command(focus);
    }

    void render(Bitmap& buffer) const {
        Graphics g(&buffer); g.Clear(color(0xf3f7fb));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.TranslateTransform(REAL(left),REAL(top)); g.ScaleTransform(scale,scale);
        Canvas c{g}; draw(c);
    }
    void paint() {
        PAINTSTRUCT ps{}; auto dc=BeginPaint(hwnd,&ps);
        struct End { HWND w; PAINTSTRUCT* p; ~End() { EndPaint(w,p); } } guard{hwnd,&ps};
        RECT r{}; GetClientRect(hwnd,&r);
        if (r.right && r.bottom) {
            Bitmap buffer(r.right,r.bottom,PixelFormat32bppPARGB);
            render(buffer); Graphics out(dc); out.DrawImage(&buffer,0,0,int(r.right),int(r.bottom));
        }
    }
    LRESULT event(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_PAINT: paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE:
            if (wp!=SIZE_MINIMIZED) {
                scale=std::max(.01f,std::min(LOWORD(lp)/width,HIWORD(lp)/height));
                left=int((LOWORD(lp)-width*scale)/2); top=int((HIWORD(lp)-height*scale)/2); refresh();
            }
            return 0;
        case WM_DPICHANGED: {
            RECT frame=*reinterpret_cast<RECT*>(lp);
            MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromRect(&frame,MONITOR_DEFAULTTONEAREST),&mi);
            sizeWindow(frame.left,frame.top,HIWORD(wp),mi.rcWork,false); return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp)==HTCLIENT) {
                POINT p{}; GetCursorPos(&p); ScreenToClient(hwnd,&p);
                SetCursor(LoadCursorW(nullptr,hit(p)!=Control::None?IDC_HAND:IDC_ARROW)); return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            if (!tracking) { TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,hwnd,0}; tracking=TrackMouseEvent(&t)!=FALSE; }
            auto id=hit({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
            if (hover!=id) { hover=id; refresh(); } return 0;
        }
        case WM_MOUSELEAVE: hover=Control::None; tracking=false; refresh(); return 0;
        case WM_LBUTTONDOWN:
            keyboard=false; down=hit({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
            if (down!=Control::None) { SetCapture(hwnd); focus=down; } refresh(); return 0;
        case WM_LBUTTONUP: {
            auto id=std::exchange(down,Control::None); if (GetCapture()==hwnd) ReleaseCapture(); refresh();
            if (id!=Control::None && id==hit({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)})) command(id);
            return 0;
        }
        case WM_CAPTURECHANGED: down=Control::None; refresh(); return 0;
        case WM_KEYDOWN: if (!(lp & (1L<<30)) || wp==VK_TAB) key(wp); return 0;
        case WM_DROPFILES: drop(reinterpret_cast<HDROP>(wp)); return 0;
        case WM_TIMER: if (wp==1) progress(); return 0;
        case finished: finish(); return 0;
        case WM_CLOSE:
            if (dialog) return 0;
            if (running()) { closing=true; worker.requestStop(); refresh(); }
            else DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY: worker.requestStop(); PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
    static LRESULT CALLBACK dispatch(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto self = reinterpret_cast<Window*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if (msg==WM_NCCREATE) {
            self=static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->hwnd=h; SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(h,msg,wp,lp);
        try { return self->event(msg,wp,lp); }
        catch (const std::exception& e) { self->alert(fromUTF8(e.what())); }
        catch (...) { self->alert(L"无法完成操作，请检查输入和输出文件。"); }
        return 0;
    }
    static constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    void sizeWindow(int x, int y, UINT dpi, RECT area, bool centered) {
        RECT margins{}; AdjustWindowRectExForDpi(&margins,style,FALSE,0,dpi);
        int dw=margins.right-margins.left, dh=margins.bottom-margins.top;
        int aw=area.right-area.left, ah=area.bottom-area.top;
        REAL factor=std::min({dpi/96.f,(aw-dw-12)/width,(ah-dh-12)/height});
        int w=int(std::lround(width*factor))+dw, h=int(std::lround(height*factor))+dh;
        x=centered?area.left+(aw-w)/2:std::clamp(x,int(area.left),int(area.right)-w);
        y=centered?area.top+(ah-h)/2:std::clamp(y,int(area.top),int(area.bottom)-h);
        SetWindowPos(hwnd,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
    }

    int run(const Str& initial, const Str& preview) {
        if (!preview.empty()) {
            if (!initial.empty()) setSource(initial);
            Bitmap buffer(int(width),int(height),PixelFormat32bppPARGB); render(buffer);
            return savePreview(buffer,fs::path(preview))?0:2;
        }
        HINSTANCE instance=GetModuleHandleW(nullptr);
        WNDCLASSEXW type{sizeof(type)};
        type.lpfnWndProc=dispatch; type.hInstance=instance; type.lpszClassName=L"ReplayBridge.Main";
        type.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101)); type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if (!RegisterClassExW(&type) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return 1;
        if (!CreateWindowExW(0,type.lpszClassName,title,style,CW_USEDEFAULT,CW_USEDEFAULT,640,480,
            nullptr,nullptr,instance,this)) return 1;
        MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi);
        sizeWindow(0,0,GetDpiForWindow(hwnd),mi.rcWork,true);
        DragAcceptFiles(hwnd,TRUE); ShowWindow(hwnd,SW_SHOWNORMAL); UpdateWindow(hwnd);
        if (!initial.empty()) {
            try { setSource(initial); } catch (const std::exception& e) { alert(fromUTF8(e.what())); }
        }
        MSG msg{}; int status;
        while ((status=GetMessageW(&msg,nullptr,0,0))>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        return status<0?1:int(msg.wParam);
    }
};
} // namespace

int gui(const std::wstring& initialFile) {
    Str preview;
    if (auto len=GetEnvironmentVariableW(L"RB_PREVIEW",nullptr,0)) {
        preview.resize(len);
        auto got=GetEnvironmentVariableW(L"RB_PREVIEW",preview.data(),len);
        if (!got || got>=len) return 2;
        preview.resize(got);
    }
    auto oldDpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    Gdiplus::GdiplusStartupInput params; ULONG_PTR token{};
    int rc=1;
    if (Gdiplus::GdiplusStartup(&token,&params,nullptr)==Gdiplus::Ok) {
        try { Window window; rc=window.run(initialFile,preview); }
        catch (...) { rc=1; }
        Gdiplus::GdiplusShutdown(token);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    if (oldDpi) SetThreadDpiAwarenessContext(oldDpi);
    if (rc && preview.empty()) MessageBoxW(nullptr,L"界面初始化失败，请检查 Windows 图形与桌面组件。",title,MB_ICONERROR);
    return rc;
}
} // namespace rb

#include "archive.h"
#include <windows.h>
#include <shellapi.h>
#include <cstdio>
#include <memory>
#include <sstream>
#pragma comment(lib, "shell32.lib")
namespace {
void say(const std::string &s) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!h || h == INVALID_HANDLE_VALUE)
        return;
    DWORD count;
    if (GetConsoleMode(h, &count)) {
        auto ws = rb::wide(s);
        WriteConsoleW(h, ws.data(), DWORD(ws.size()), &count, nullptr);
    } else
        WriteFile(h, s.data(), DWORD(s.size()), &count, nullptr);
}
} // namespace
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int n = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!args)
        return 2;
    auto freeArgs = std::unique_ptr<void, decltype(&LocalFree)>(args, LocalFree);
    bool cli = n >= 2 && !wcscmp(args[1], L"--convert");
    try {
        if (!cli)
            return rb::gui(n == 2 ? args[1] : L"");
        if (n != 4) {
            say("ReplayBridge.exe --convert input.mcpr output.zip\n");
            return 2;
        }
        auto s = rb::convert(args[2], args[3], {});
        std::ostringstream out;
        out << "OK packets=" << s.packets << " kept=" << s.kept << " skipped=" << s.skipped << " ticks=" << s.ticks
            << " chunks=" << s.chunks << " reused=" << s.reused << " blocks=" << s.blocks
            << " block_entities=" << s.aux << " items=" << s.items << " custom=" << s.custom
            << " events=" << s.inventoryEvents << " unparsed=" << s.unparsed << " pruned=" << s.pruned << " bytes=" << s.outputBytes << "\n";
        say(out.str());
        return 0;
    } catch (const std::exception &e) {
        if (cli)
            say(std::string("ERROR: ") + e.what() + "\n");
        else
            MessageBoxW(nullptr, rb::wide(e.what()).c_str(), L"ReplayBridge", MB_ICONERROR);
        return 1;
    } catch (...) {
        if (cli)
            say("ERROR: unexpected exception\n");
        return 1;
    }
}

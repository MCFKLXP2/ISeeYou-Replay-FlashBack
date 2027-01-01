#include "bridge.h"
#include <cstdio>
#include <string_view>

int main(int argc,char **argv) {
    if (argc==2 && std::string_view(argv[1])=="--version") {
#if defined(__aarch64__)
        std::puts("ReplayBridge 1.2.0 linux-aarch64");
#else
        std::puts("ReplayBridge 1.2.0 linux-x86_64");
#endif
        return 0;
    }
    if (argc!=4 || std::string_view(argv[1])!="--convert") {
        std::fputs("Usage: ReplayBridge --convert input.mcpr output.zip\n",stderr);
        return 2;
    }
    try {
        auto s=rb::convert(argv[2],argv[3],{});
        std::printf("OK packets=%llu ticks=%llu events=%llu bytes=%llu\n",
                    (unsigned long long)s.packets,(unsigned long long)s.ticks,
                    (unsigned long long)s.inventoryEvents,(unsigned long long)s.outputBytes);
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr,"ERROR: %s\n",e.what());
    } catch (...) {
        std::fputs("ERROR: unexpected exception\n",stderr);
    }
    return 1;
}

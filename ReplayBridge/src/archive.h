#pragma once
#include "bridge.h"
#include <memory>
namespace rb {
struct ReplayInput {
    explicit ReplayInput(const std::filesystem::path &path);
    ~ReplayInput();
    ReplayInput(const ReplayInput &) = delete;
    bool next(uint32_t &ms, Bytes &packet);
    uint64_t length{}, pos{};
    uint32_t duration{};
    Release release{};
    bool sealed{};
    int layers{4}; // includes the top-level stack; older sealed tracks use 3
    std::string inventory, originalMeta, markers, seal;
    uint64_t events{};

  private:
    struct Impl;
    std::unique_ptr<Impl> file;
};
void publish(const std::filesystem::path &to, View stream, View cache, const std::string &uuid, Stats &s,
             const Progress &report, const ReplayInput& source, View records);
std::string newId();
std::string utf8(const std::wstring &);
std::wstring wide(const std::string &);
void notify(const Progress &, int, const std::wstring &);
} // namespace rb

#include "common/rt64_wr64_program_store.h"
#include <cstdio>
#include <cstdlib>
#include <thread>

using Store = RT64::Wr64ProgramStore;
using Kind = Store::Kind;
struct Material { uint32_t a, b, c; };
static int checks = 0;
static void expect(bool ok, const char *what) { ++checks; if (!ok) { std::printf("FAIL %s\n", what); std::exit(1); } }

int main() {
    const auto path = std::filesystem::temp_directory_path() / "wr64_program_store_test.bin";
    std::filesystem::remove(path);
    const Material one{1, 2, 3}, two{4, 5, 6};
    const Store::Programs first = {Store::Bytes{1, 2, 3}, Store::Bytes(5000, 7)}, second = {Store::Bytes{}, Store::Bytes{9}};
    Store::Programs got;
    {
        Store s;
        s.add(Kind::Raster, 0, one, 10, first);
        expect(!s.find(Kind::Raster, 0, one, 10, got), "remembers nothing without a file");
        s.open(path);
        expect(s.known<Material>(Kind::Raster).empty(), "starts empty");
        s.add(Kind::Raster, 0, one, 10, first);
        s.add(Kind::World, 12, two, 20, second);
        expect(s.find(Kind::Raster, 0, one, 10, got) && got == first, "finds within a session");
    }
    {
        Store s; s.open(path);
        expect(s.find(Kind::Raster, 0, one, 10, got) && got == first, "finds in the next session");
        expect(s.find(Kind::World, 12, two, 20, got) && got == second, "keeps an empty program");
        expect(!s.find(Kind::Raster, 0, one, 11, got), "no program of another source");
        expect(!s.find(Kind::Raster, 0, two, 20, got) && !s.find(Kind::World, 13, two, 20, got), "kind and variant count");
        const auto known = s.known<Material>(Kind::World);
        expect(known.size() == 1 && known[0].first == 12 && known[0].second.b == 5, "names its materials");
        s.add(Kind::Raster, 0, one, 11, second);
    }
    {
        Store s; s.open(path);
        expect(s.find(Kind::Raster, 0, one, 11, got) && got == second && !s.find(Kind::Raster, 0, one, 10, got), "the later one counts");
        for (uint64_t i = 0; i < 100; ++i) s.add(Kind::Raster, 0, one, 100 + i, first);
    }
    const auto large = std::filesystem::file_size(path);
    { Store s; s.open(path); expect(s.find(Kind::Raster, 0, one, 199, got), "last of many"); }
    expect(std::filesystem::file_size(path) < large / 10, "drops what was replaced");

    // Cut off at any place, as by a crash: what came before stays, and it can go on.
    { Store s; s.open(path); s.add(Kind::Water, 1, two, 5, first); }
    const auto whole = std::filesystem::file_size(path);
    for (const auto cut : {whole - 1, whole - 4000, whole - 5040}) {
        std::filesystem::resize_file(path, cut);
        { Store s; s.open(path); expect(s.find(Kind::Raster, 0, one, 199, got) && !s.find(Kind::Water, 1, two, 5, got), "survives a cut"); s.add(Kind::Water, 1, two, 5, first); }
        { Store s; s.open(path); expect(s.find(Kind::Water, 1, two, 5, got) && got == first, "goes on after a cut"); }
    }
    { std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary); f.seekp(-100, std::ios::end); f.put(0x55); }
    { Store s; s.open(path); expect(!s.find(Kind::Water, 1, two, 5, got) && s.find(Kind::Raster, 0, one, 199, got), "no damaged program"); }
    { std::ofstream f(path, std::ios::binary); f << "something else entirely"; }
    { Store s; s.open(path); expect(s.known<Material>(Kind::Raster).empty(), "foreign file"); s.add(Kind::Raster, 0, one, 1, first); }
    {
        Store s; s.open(path);
        std::thread threads[4];
        for (uint32_t t = 0; t < 4; ++t) threads[t] = std::thread([&, t] {
            for (uint32_t i = 0; i < 50; ++i) { Store::Programs p; s.add(Kind::World, i, Material{t, i, 0}, i, second); s.find(Kind::World, i, Material{t, i, 0}, i, p); }
        });
        for (auto &t : threads) t.join();
    }
    { Store s; s.open(path); expect(s.known<Material>(Kind::World).size() == 200, "several threads"); }
    std::filesystem::remove(path);
    std::printf("OK %d checks\n", checks);
}

#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <tuple>
#include <utility>
#include <vector>

namespace RT64 {
    // Remembers the materials met so far and the programs compiled for them.
    // Compiling takes a quarter of a second each, and dozens at once while a race
    // begins cost frames. With this file they are ready before the first race.
    //
    // A program is only used while its source is the same; the material stays
    // known when that changes, so that it can be compiled anew ahead of time.
    class Wr64ProgramStore {
    public:
        enum class Kind : uint32_t { Raster = 1, World = 2, WorldDepth = 3, Water = 4 };
        using Bytes = std::vector<uint8_t>;
        using Programs = std::array<Bytes, 2>; // Vertex, pixel; either may be empty.
        static constexpr size_t MaxRecords = 4096, MaxProgram = 1u << 20;

        // Without a file nothing is remembered. Damaged ends are cut off.
        void open(const std::filesystem::path &path) {
            std::lock_guard lock(mutex_);
            records_.clear(); out_.close(); out_.clear();
            size_t read = 0; bool sound = false;
            {
                std::ifstream in(path, std::ios::binary);
                uint32_t head[2] = {};
                if (in.read(reinterpret_cast<char *>(head), sizeof(head)) && head[0] == Magic && head[1] == Version) {
                    Record r; Key key;
                    for (;;) {
                        const int state = load(in, key, r);
                        if (state <= 0) { sound = state == 0; break; }
                        ++read; records_[key] = std::move(r);
                        if (records_.size() > MaxRecords) { records_.clear(); break; }
                    }
                }
            }
            // Written anew when damaged or full of what has been replaced.
            const bool keep = sound && read <= records_.size() + records_.size() / 2 + 16;
            std::error_code error;
            if (keep) out_.open(path, std::ios::binary | std::ios::app);
            else {
                auto fresh = path; fresh += ".new";
                {
                    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
                    const uint32_t head[2] = { Magic, Version };
                    out.write(reinterpret_cast<const char *>(head), sizeof(head));
                    for (const auto &[key, r] : records_) save(out, key, r);
                    if (!out.flush()) return;
                }
                std::filesystem::rename(fresh, path, error);
                if (!error) out_.open(path, std::ios::binary | std::ios::app);
            }
        }

        template <typename T> bool find(Kind kind, uint32_t variant, const T &material, uint64_t source, Programs &programs) {
            std::lock_guard lock(mutex_);
            const auto it = records_.find(keyOf(kind, variant, material));
            if (it == records_.end() || it->second.source != source) return false;
            programs = it->second.programs;
            return true;
        }
        template <typename T> void add(Kind kind, uint32_t variant, const T &material, uint64_t source, Programs programs) {
            for (const Bytes &p : programs) if (p.size() > MaxProgram) return;
            std::lock_guard lock(mutex_);
            if (!out_.is_open()) return;
            const Key key = keyOf(kind, variant, material);
            if (records_.size() >= MaxRecords && !records_.count(key)) return;
            Record &r = records_[key];
            r.source = source; r.programs = std::move(programs);
            save(out_, key, r); out_.flush();
        }
        // Materials of a kind with their variants.
        template <typename T> std::vector<std::pair<uint32_t, T>> known(Kind kind) {
            std::lock_guard lock(mutex_);
            std::vector<std::pair<uint32_t, T>> all;
            for (const auto &[key, r] : records_) {
                const auto &[k, variant, bytes] = key;
                if (k != uint32_t(kind) || bytes.size() != sizeof(T)) continue;
                T material; std::memcpy(static_cast<void *>(&material), bytes.data(), sizeof(T));
                all.emplace_back(variant, material);
            }
            return all;
        }

    private:
        static constexpr uint32_t Magic = 0x50345257, Version = 1, MaxMaterial = 256;
        using Key = std::tuple<uint32_t, uint32_t, Bytes>;
        struct Record { uint64_t source = 0; Programs programs; };
        std::mutex mutex_;
        std::map<Key, Record> records_;
        std::ofstream out_;

        template <typename T> static Key keyOf(Kind kind, uint32_t variant, const T &material) {
            const auto *p = reinterpret_cast<const uint8_t *>(&material);
            return { uint32_t(kind), variant, Bytes(p, p + sizeof(T)) };
        }
        static uint64_t sum(uint64_t h, const Bytes &bytes) {
            for (uint8_t b : bytes) h = (h ^ b) * 0x100000001B3ull;
            return (h ^ bytes.size()) * 0x100000001B3ull;
        }
        struct Head { uint32_t kind, variant, material, vertex, pixel, reserved; uint64_t source, check; };
        static uint64_t check(const Head &h, const Bytes &material, const Record &r) {
            uint64_t s = 0xCBF29CE484222325ull ^ h.source ^ (uint64_t(h.kind) << 32 | h.variant);
            return sum(sum(sum(s, material), r.programs[0]), r.programs[1]);
        }
        static void save(std::ofstream &out, const Key &key, const Record &r) {
            const auto &[kind, variant, material] = key;
            Head h{ kind, variant, uint32_t(material.size()), uint32_t(r.programs[0].size()), uint32_t(r.programs[1].size()), 0, r.source, 0 };
            h.check = check(h, material, r);
            out.write(reinterpret_cast<const char *>(&h), sizeof(h));
            for (const Bytes *b : { &material, &r.programs[0], &r.programs[1] }) out.write(reinterpret_cast<const char *>(b->data()), std::streamsize(b->size()));
        }
        // 1: read one, 0: clean end, -1: damaged.
        static int load(std::ifstream &in, Key &key, Record &r) {
            Head h;
            in.read(reinterpret_cast<char *>(&h), sizeof(h));
            if (in.gcount() == 0) return 0;
            if (!in || h.material > MaxMaterial || h.vertex > MaxProgram || h.pixel > MaxProgram) return -1;
            Bytes material(h.material); r.programs[0].resize(h.vertex); r.programs[1].resize(h.pixel); r.source = h.source;
            for (Bytes *b : { &material, &r.programs[0], &r.programs[1] }) if (!in.read(reinterpret_cast<char *>(b->data()), std::streamsize(b->size()))) return -1;
            if (check(h, material, r) != h.check) return -1;
            key = { h.kind, h.variant, std::move(material) };
            return 1;
        }
    };
    inline Wr64ProgramStore wr64ProgramStore;
}

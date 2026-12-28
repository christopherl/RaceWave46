// Runs the visual wave continuation against a reference copy of the native
// spring lattice whose "native" hexagon is only 12 cells wide.
#include "common/rt64_wr64_ocean_field.h"
#include <chrono>
#include <cstdio>
#include <vector>
using namespace RT64;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; std::printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

struct Game {
    std::vector<uint8_t> ram = std::vector<uint8_t>(8 << 20);
    int column = 0, row = 0, rings = 12;
    void word(uint32_t a, int32_t v) { std::memcpy(&ram[a & 0x7FFFFF], &v, 4); }
    int16_t &half(size_t cell, int second) {
        return *reinterpret_cast<int16_t *>(&ram[(0x162420 + cell * 4 + second * 2) ^ 2]);
    }
    Game() { word(0x800D4724, 7); word(0x800D472C, 3); word(0x800D4730, 7); }
    void step() {
        static const int n[3][2] = {{1, 0}, {0, 1}, {1, 1}};
        for (int r = -rings; r <= rings; ++r) for (int q = -rings; q <= rings; ++q) for (auto &d : n) {
            if (wr64OceanRing(q, r) > rings || wr64OceanRing(q + d[0], r + d[1]) > rings) continue;
            const size_t a = Wr64OceanField::cell(column + q, row + r), b = Wr64OceanField::cell(column + q + d[0], row + r + d[1]);
            const int sum = (half(a, 0) + half(b, 0)) >> 7, diff = (half(b, 0) - half(a, 0)) >> 3;
            half(a, 1) += diff - sum; half(b, 1) -= diff + sum;
        }
        for (int r = -rings; r <= rings; ++r) for (int q = -rings; q <= rings; ++q) if (wr64OceanRing(q, r) <= rings) {
            const size_t c = Wr64OceanField::cell(column + q, row + r);
            half(c, 0) += half(c, 1); half(c, 1) -= half(c, 1) >> 7;
        }
    }
    uint32_t key() const { return uint32_t(Wr64OceanField::cell(column, row) * 4); }
};

int main() {
    const std::array<uint32_t, 6> scene{1, 1, 1, 1, 0, 0};
    // The wrapped grid and center steps must agree everywhere, also across seams.
    for (int c = -5; c < 260; c += 7) for (int r = -390; r < 800; r += 13) {
        const size_t cell = Wr64OceanField::cell(c, r);
        for (int q = -3; q <= 3; ++q) for (int s = -3; s <= 3; ++s) {
            const size_t other = Wr64OceanField::cell(c + q, r + s);
            const auto m = Wr64OceanField::step(int(cell % 128), int(cell / 128), int(other % 128), int(other / 128));
            if (m[0] != q || m[1] != s) { CHECK(!"step"); return 1; }
        }
    }
    Game game; Wr64OceanSimulation simulation;
    game.column = 190; game.row = 590; // Passes the generators and a grid seam.
    float far = 0, seam = 0, tick = 0, shift = 0; std::shared_ptr<const Wr64OceanField> previous, field;
    double spent = 0;
    for (int frame = 0; frame < 900; ++frame) {
        if (frame % 6 == 0) { ++game.column; } if (frame % 11 == 0) ++game.row;
        // One generator line far away and one next to the camera.
        for (int i = -14; i <= 14; ++i) for (int at : {-28, 3}) {
            const size_t c = Wr64OceanField::cell(265 + at, 630 + i);
            game.half(c, 0) = int16_t(18 * 256 * std::sin(frame * 0.12)); game.half(c, 1) = 0;
        }
        game.step();
        const auto before = game.ram;
        const auto t = std::chrono::steady_clock::now();
        field = simulation.advance(game.ram.data(), game.key(), 12, 40, scene);
        spent += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
        CHECK(field && game.ram == before);
        if (!field) return 1;
        for (int r = -40; r <= 40; ++r) for (int q = -40; q <= 40; ++q) {
            const int ring = wr64OceanRing(q, r); if (ring > 40) continue;
            const float h = field->at(q, r); CHECK(std::isfinite(h) && std::fabs(h) < 60);
            if (ring <= 7) CHECK(std::fabs(h - game.half(Wr64OceanField::cell(game.column + q, game.row + r), 0) / 256.0f) < 0.01f);
            if (ring == 40) CHECK(h == 0.0f);
            if (ring >= 14 && ring <= 24) far = std::max(far, std::fabs(h));
            if (ring >= 7 && ring <= 14) seam = std::max(seam, std::fabs(h - field->at(q + 1, r)));
        }
        if (previous) {
            CHECK(previous->serial == field->serial);
            const auto m = Wr64OceanField::step(previous->column, previous->row, field->column, field->row);
            for (int r = -14; r <= 14; ++r) for (int q = -14; q <= 14; ++q) if (wr64OceanRing(q, r) <= 14)
                tick = std::max(tick, std::fabs(field->at(q, r) - previous->at(q + m[0], r + m[1])));
        }
        previous = field;
    }
    std::printf("far=%.2f neighbour=%.2f per_tick=%.2f cost=%.3f ms\n", far, seam, tick, spent / 900);
    CHECK(far > 0.5f); CHECK(seam < 25.0f); CHECK(tick < 25.0f);
    // A paused game returns the same frame; scene changes and jumps restart.
    CHECK(simulation.advance(game.ram.data(), game.key(), 12, 40, scene) == field);
    const auto other = simulation.advance(game.ram.data(), game.key(), 12, 40, {2, 1, 1, 1, 0, 0});
    CHECK(other && other->serial != field->serial);
    game.column += 30; const auto jumped = simulation.advance(game.ram.data(), game.key(), 12, 40, {2, 1, 1, 1, 0, 0});
    CHECK(jumped && jumped->serial != other->serial);
    // Without the source the sea comes to rest.
    for (int i = 0; i < 3000; ++i) { game.step(); field = simulation.advance(game.ram.data(), game.key(), 12, 40, scene); }
    float rest = 0; for (float h : field->height) rest = std::max(rest, std::fabs(h));
    std::printf("rest=%.3f\n", rest); CHECK(rest < 2.0f);
    // Unusable constants or keys keep the native sheet.
    CHECK(!simulation.advance(game.ram.data(), 0xFFFFFFFC, 12, 40, scene));
    CHECK(!simulation.advance(game.ram.data(), game.key(), 12, 0, scene));
    game.word(0x800D472C, 0); CHECK(!simulation.advance(game.ram.data(), game.key(), 12, 40, scene));
    return failures != 0;
}

#include "common/rt64_wr64_ocean_surf.h"
#include "common/rt64_wr64_sea_floor.h"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>

using namespace RT64;

static void require(bool value, const char *message) {
    if (!value) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
}
// A round island at the origin, 1 in 10 slopes, unknown beyond 70 below.
static float island(float x, float z) {
    const float h = (900.0f - std::hypot(x, z)) * 0.1f;
    return h < -70.0f ? Wr64SeaFloor::None : std::min(h, 60.0f);
}

static void floorMesh() {
    // One triangle in a one cell grid, in the game's memory layout.
    std::vector<uint8_t> ram(0x800000);
    const auto word = [&](uint32_t a, auto v) { std::memcpy(ram.data() + (a & 0x7FFFFF), &v, 4); };
    const auto half = [&](uint32_t a, uint16_t v) { std::memcpy(ram.data() + ((a & 0x7FFFFF) ^ 2), &v, 2); };
    require(!Wr64SeaFloor(ram.data()).valid() && !Wr64SeaFloor(nullptr).valid(), "an empty header is refused");
    word(0x801C3B44, -100); word(0x801C3B4C, 1000); word(0x801C3B50, -100); word(0x801C3B58, 1000);
    word(0x801C3B60, 1); word(0x801C3B68, 1); word(0x801C3B70, 10); word(0x801C3B78, 10);
    word(0x801C3B7C, 0x80300000U); word(0x801C3B80, 0x80301000U); word(0x801C3B84, 0x80302000U);
    half(0x80300000, 4); half(0x80301000 + 10, 1); half(0x80301000 + 12, 0);
    // Corner at the origin at height 5, flat, legs of 100 along x and z.
    const float face[16] = { 0, 5, 0,  0, 1, 0,  -1, 0, 0,  0, 0, -1,  0.70710678f, 0, 0.70710678f, -70.710678f };
    for (int i = 0; i < 16; ++i) word(0x80302000U + i * 4, face[i]);
    const Wr64SeaFloor floor(ram.data());
    require(floor.valid() && floor.height(20, 20) == 5.0f, "point on the triangle");
    require(floor.height(80, 80) == Wr64SeaFloor::None && floor.height(-20, 20) == Wr64SeaFloor::None, "beside the triangle");
    require(floor.height(5000, 0) == Wr64SeaFloor::None && floor.height(NAN, 0) == Wr64SeaFloor::None, "outside the course");
}

static void ride();
static void laps(uint32_t course);

int main(int count, char **arguments) {
    if (count > 2) { laps(uint32_t(std::atoi(arguments[2]))); std::cout << "PASS\n"; return 0; }
    if (count > 1) { ride(); std::cout << "PASS\n"; return 0; }
    floorMesh();
    Wr64Ocean ocean;
    ocean.coast(island, 0.0f, 0.0f, 0.0f);
    require(ocean.surfCells() > 500, "a coast has surf");
    {
        // A moving tide gives the same coast as measuring it all again.
        Wr64Ocean moved;
        moved.coast(island, 0.0f, 0.0f, 0.0f);
        for (float level = 1.0f; level <= 12.0f; level += 1.0f) moved.tide(level);
        Wr64Ocean fresh;
        fresh.coast(island, 12.0f, 0.0f, 0.0f);
        require(moved.surfCells() == fresh.surfCells(), "the tide moves the shore");
        require(moved.surfCells() != ocean.surfCells(), "the shore follows the tide");
    }
    const auto start = std::chrono::steady_clock::now();
    double nearFoam = 0, farFoam = 0, nearCount = 0, farCount = 0;
    float highest = 0, calm = 0, jump = 0, breaker = 0;
    int groups = 0, steps = 1200;
    bool before = false;
    std::vector<float> last;
    for (int i = 0; i < steps; ++i) {
        const auto &h = ocean.update(0.05f, 3000.0f, 3000.0f);
        const auto &foam = ocean.foam();
        if (ocean.groupActive() && !before) ++groups;
        before = ocean.groupActive();
        for (int cell = 0; cell < Wr64Ocean::Cells; ++cell) {
            require(std::isfinite(h[cell]) && foam[cell] >= 0.0f && foam[cell] <= 1.0f, "sound values");
            highest = std::max(highest, std::fabs(h[cell]));
            if (!last.empty()) jump = std::max(jump, std::fabs(h[cell] - last[cell]));
        }
        last = h;
        if (i > 200) for (int r = -30; r <= 30; ++r) for (int c = -30; c <= 30; ++c) {
            const auto p = Wr64OceanSwell::position(c, r);
            const float d = std::hypot(p[0], p[1]) - 900.0f;
            const size_t cell = Wr64OceanSwell::cell(c, r);
            if (d > 40 && d < 250) { nearFoam += foam[cell]; ++nearCount; }
            if (d > 250 && d < 500) breaker = std::max(breaker, h[cell]);
            if (d < -300) calm = std::max(calm, std::fabs(h[cell]));
        }
        if (i > 200) for (int r = 60; r < 90; ++r) for (int c = 60; c < 90; ++c) { farFoam += foam[Wr64OceanSwell::cell(c, r)]; ++farCount; }
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / steps;
    nearFoam /= nearCount; farFoam /= farCount;
    std::cout << "surf foam " << nearFoam << " open foam " << farFoam << " highest " << highest << " breaker " << breaker
        << " jump " << jump << " groups " << groups << " ms " << ms << '\n';
    require(nearFoam > farFoam * 3.0 && nearFoam > 0.12, "breakers leave foam at the shore");
    require(farFoam > 0.002 && farFoam < 0.12, "a few whitecaps at sea");
    require(breaker > 18.0f, "breakers rise before the beach");
    require(calm < 1.0f, "no sea on dry land");
    require(highest > 45.0f && highest < 115.0f, "high groups stay inside the game's range");
    require(jump < 16.0f, "smooth from step to step");
    require(groups >= 2 && groups <= 5, "groups are occasional");

    // Foam travels downwind.
    const auto foam = ocean.publishable();
    require(foam->cells.size() == size_t(Wr64Ocean::Cells) && foam->drift > 0 && std::isfinite(foam->at(-4000.0f, 9000.0f)), "foam for the renderer");
    ocean.restart();
    require(ocean.surfCells() == 0, "a new course starts without a coast");
    Wr64OceanFoam one;
    require(one.at(0, 0) == 0.0f, "no foam without cells");
    one.cells.assign(Wr64Ocean::Cells, 0); one.cells[Wr64OceanSwell::cell(3, 4)] = 200;
    const auto p = Wr64OceanSwell::position(3, 4);
    require(std::fabs(one.at(p[0], p[1]) - 200.0f) < 1.0f && one.at(p[0] + 70.0f, p[1]) == 0.0f, "foam lies where its cell is");
    // The storm is rougher and whiter, yet still within the game's range.
    Wr64Ocean storm(Wr64Ocean::stormy());
    storm.coast(island, 0.0f, 0.0f, 0.0f);
    require(storm.surfCells() == 0, "no beach breakers against walls");
    float stormHighest = 0, stormJump = 0;
    double white = 0;
    last.clear();
    for (int i = 0; i < 1000; ++i) {
        const auto &h = storm.update(0.05f, 3000.0f, 3000.0f);
        for (int cell = 0; cell < Wr64Ocean::Cells; ++cell) {
            require(std::isfinite(h[cell]), "sound storm");
            stormHighest = std::max(stormHighest, std::fabs(h[cell]));
            if (!last.empty()) stormJump = std::max(stormJump, std::fabs(h[cell] - last[cell]));
            if (i >= 200) white += storm.foam()[cell];
        }
        last = h;
    }
    white /= 800.0 * Wr64Ocean::Cells;
    std::cout << "storm highest " << stormHighest << " jump " << stormJump << " foam " << white << '\n';
    require(stormHighest > highest * 0.9f && stormHighest < 125.0f && stormJump < 20.0f, "storm range");
    require(white > 0.05 && white < 0.35 && storm.publishable()->storm == 1.0f, "storm foam");
    // Every other course has a sea of its own, all of them milder than the storm.
    float lake = 0;
    for (uint32_t course = 1; course < 9; ++course) {
        if (course == 3) continue;
        Wr64Ocean sea(Wr64Ocean::of(course));
        sea.coast(island, 0.0f, 0.0f, 0.0f);
        float most = 0, step = 0;
        double caps = 0;
        last.clear();
        for (int i = 0; i < 500; ++i) {
            const auto &h = sea.update(0.05f, 3000.0f + float(i) * 40.0f, 3000.0f); // High waves come to those who ride.
            for (int cell = 0; cell < Wr64Ocean::Cells; ++cell) {
                require(std::isfinite(h[cell]), "sound course");
                most = std::max(most, std::fabs(h[cell]));
                if (!last.empty()) step = std::max(step, std::fabs(h[cell] - last[cell]));
                if (i >= 200) caps += sea.foam()[cell];
            }
            last = h;
        }
        caps /= 300.0 * Wr64Ocean::Cells;
        std::cout << "course " << course << " highest " << most << " jump " << step << " foam " << caps << '\n';
        require(most < 118.0f && step < 14.0f, "within the range of the grid");
        require(sea.publishable()->storm == 0.0f && caps < 0.12, "no storm look");
        if (course == 4) { lake = most; require(caps == 0.0, "nothing breaks on the lake"); }
        else require(most > 20.0f, "a sea worth riding");
    }
    require(lake > 2.0f && lake < 12.0f, "the lake stays calm");
    require(wr64OceanStorm() == 0.0f, "no storm unless published");
    wr64PublishOceanFoam(storm.publishable());
    require(wr64OceanStorm() == 1.0f, "a published storm darkens the course");
    wr64PublishOceanFoam({});
    require(wr64OceanStorm() == 0.0f, "and ends with it");
    std::cout << "PASS\n";
}

// Every lap has its high waves, bends, beaches and all.
static void laps(uint32_t course) {
    for (int early : { 0, 13, 37 }) {
        Wr64Ocean sea(Wr64Ocean::of(course));
        sea.coast(island, 0.0f, 0.0f, 0.0f);
        // Around the island, now closer and now further out.
        std::vector<std::array<float, 2>> marks;
        for (int i = 0; i < 24; ++i) {
            const float turn = float(i) / 24.0f * 6.2831853f, reach = 4300.0f + 1500.0f * std::sin(3.0f * turn);
            marks.push_back({ reach * std::cos(turn), reach * std::sin(turn) });
        }
        sea.route(marks);
        for (int i = 0; i < early; ++i) sea.update(0.05f, marks[0][0], marks[0][1]);
        const float pace = 1000.0f;
        size_t next = 1;
        float x = marks[0][0], z = marks[0][1];
        int before = 0;
        for (int lap = 0, fewest = 99, most = 0; lap < 2;) {
            const float dx = marks[next][0] - x, dz = marks[next][1] - z, left = std::hypot(dx, dz);
            x += dx / left * pace * 0.05f; z += dz / left * pace * 0.05f;
            sea.update(0.05f, x, z);
            if (left > pace * 0.05f) continue;
            next = (next + 1) % marks.size();
            if (next != 1) continue;
            const int met = sea.rollersMet() - before;
            before += met; fewest = std::min(fewest, met); most = std::max(most, met);
            if (++lap == 2) std::cout << "laps " << course << " high waves " << fewest << " to " << most << " late " << sea.rollersLate() << " of " << sea.rollersMet() << '\n';
            require(met >= 4, "at least four high waves a lap");
            require(met <= 14, "and calm water between them");
        }
        require(sea.rollersLate() * 6 <= sea.rollersMet(), "time to go around nearly all of them");
    }
}

static void ride() {
    // At racing speed: single high waves on the way or beside it, seen in time,
    // with a way around them, and water that is easy to steer on in between.
    for (uint32_t course : { 0u, 1u, 2u, 5u, 6u, 7u, 8u }) {
        const auto weather = Wr64Ocean::of(course);
        Wr64Ocean sea(weather);
        const float pace = 1150.0f, dx = 0.6f, dz = -0.8f;
        const auto at = [&](const std::vector<float> &h, float x, float z) {
            const int row = int(std::lround(z / 55.42562584f));
            return h[Wr64OceanSwell::cell(int(std::lround(x / 64.0f + float(row) * 0.5f)), row)];
        };
        int met = 0, seen = 0, clear = 0, high = 0, quiet = 0;
        double slope = 0.0;
        bool on = false;
        float white = 9.0f;
        for (int i = 0; i < 2400; ++i) {
            const float x = i * 0.05f * pace * dx, z = i * 0.05f * pace * dz;
            const auto &h = sea.update(0.05f, x, z);
            const float here = at(h, x, z);
            const bool now = here > weather.groupHeight * 0.6f;
            if (now) ++high;
            else if (std::fabs(here) < 12.0f) { const float d = at(h, x + 128.0f * dx, z + 128.0f * dz) - here; slope += std::fabs(d) / 128.0f; ++quiet; }
            if (now && !on) {
                ++met;
                for (float side = -900.0f; side <= 900.0f; side += 100.0f)
                    if (std::fabs(at(h, x - side * dz, z + side * dx)) < weather.groupHeight * 0.35f) { ++clear; break; }
            }
            on = now;
            // Where the drawn waves begin, on the way or a little beside it.
            bool ahead = false;
            for (float side = -300.0f; side <= 300.0f; side += 50.0f)
            {
                const float ax = x + 1.4f * pace * dx - side * dz, az = z + 1.4f * pace * dz + side * dx, there = at(h, ax, az);
                if (there <= weather.groupHeight * 0.6f) continue;
                if (there > weather.groupHeight * 0.95f) white = std::min(white, at(sea.foam(), ax, az));
                ahead = true;
            }
            seen += ahead;
        }
        std::cout << "ride " << course << " met " << met << " steps high " << high << " seen " << seen << " white " << white << " slope between " << slope / quiet << '\n';
        require(met >= 8 && met <= 40, "high waves again and again");
        require(high < 2400 / 5, "mostly calm water");
        require(seen > 40, "high waves show ahead of time");
        require(white > 0.4f && white <= 1.0f, "their tops are white by then");
        require(clear == met, "there is a way around each");
        require(slope / quiet < 0.045, "easy water in between");
    }
}

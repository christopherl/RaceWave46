#include "common/rt64_wr64_water_detail.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

namespace {
void require(bool good, const char *reason) { if (!good) { std::fprintf(stderr, "FAIL: %s\n", reason); std::exit(1); } }
std::string text(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    std::string value((std::istreambuf_iterator<char>(file)), {});
    require(!value.empty(), "shader source");
    return value;
}
bool near(float a, float b) { return std::abs(a - b) < 1e-3f; }
}
int main(int argc, char **argv) {
    using namespace RT64;
    require(argc == 2, "shader directory");
    Wr64WaterDetailClock clock;
    require(clock.advance(1, true, 100.0).seconds == 0, "first frame has no history");
    auto step = clock.advance(2, false, 100.05);
    require(near(step.seconds, .05f) && near(step.delta, .05f), "moving waves drive the clock");
    step = clock.advance(2, true, 100.1);
    require(near(step.seconds, .1f), "a running race drives the clock on flat water");
    for (int i = 1; i < 50; ++i) step = clock.advance(2, false, 100.1 + i);
    require(near(step.seconds, .1f) && step.delta == 0, "a paused race freezes the ripples");
    step = clock.advance(3, true, 149.15);
    require(near(step.seconds, .15f), "resuming does not jump");
    require(near(clock.advance(4, true, 500.0).delta, .1f), "a loading gap is bounded");
    require(clock.advance(5, true, 1.0).delta == 0, "time never runs backwards");
    double now = 1.0;
    for (int i = 0; i < 3000; ++i) { step = clock.advance(i, true, now += .05); require(step.seconds >= 0 && step.seconds < 64, "wrapped clock"); }
    require(near(wr64WaterDetailSeconds(10, .05f, 1), 10) && near(wr64WaterDetailSeconds(10, .05f, 0), 9.95f), "interpolated presentation");
    require(near(wr64WaterDetailSeconds(.01f, .05f, 0), 63.96f), "interpolation across the wrap");
    std::vector<uint8_t> ram(0x800000);
    const auto still = Wr64WaterDetailClock::waves(ram.data(), ram.size());
    ram[0x162420 + 60 * 100] = 1;
    require(still != Wr64WaterDetailClock::waves(ram.data(), ram.size()), "wave heights are observed");
    require(Wr64WaterDetailClock::waves(nullptr, 0) == 0 && Wr64WaterDetailClock::waves(ram.data(), 0x162420) == 0, "short memory is rejected");

    const std::string root = argv[1] + std::string("/");
    const std::string detail = text(root + "Wr64WaterDetail.hlsli");
    require(detail.find("WR64_WATER_DETAIL_PERIOD 64.0f") != std::string::npos, "shared period");
    // Whole cycles per period, or the ripples would jump when the clock wraps.
    const std::regex ripple(R"(float4\(\s*(-?[\d.]+)f,\s*(-?[\d.]+)f,\s*([\d.]+)f,\s*(\d+)\.0f\))");
    int ripples = 0;
    for (std::sregex_iterator it(detail.begin(), detail.end(), ripple), end; it != end; ++it) ++ripples;
    require(ripples == 10, "every ripple has whole cycles");
    // Each water shader looks up and shades the detail exactly once.
    for (const char *name : {"Wr64WaterDetailPS", "Wr64RasterShadowWaterPS", "Wr64RasterSkyWaterPS", "Wr64RasterReflectionWaterPS",
        "Wr64WaterReflectionPS", "Wr64WaterSkyReflectionPS", "Wr64CachedSkyRTObjectsPS", "Wr64RayTracedSkyOnlyPS"}) {
        const std::string shader = text(root + name + ".hlsl");
        for (const char *use : {"wr64WaterDetailTexcoord(detail, uv)", "wr64WaterDetailShade(detail, pixelColor, pixelAlpha)"}) {
            const auto first = shader.find(use);
            require(first != std::string::npos && shader.find(use, first + 1) == std::string::npos, name);
        }
    }
    std::puts("water detail checks passed");
}

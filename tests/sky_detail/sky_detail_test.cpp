#include "rt64_wr64_sky_detail.h"
#include "../cloud_coverage/native_capture_fixture.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace RT64;
static void require(bool value, const char *message) {
    if (!value) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
}

// The layer as the game draws it: the scale follows the camera's height, the
// clouds drift, coordinates wrap by whole tiles and the fan moves in steps.
struct Scene {
    double cameraX = 0, cameraY = 60, cameraZ = 0, driftU = 0, driftV = 0;
    double fanX = 0, fanZ = 0;
    int tilesU = 0, tilesV = 0;
    double u(double x) const { return (x - cameraX) * 13.9 / (426 - cameraY) + driftU; }
    double v(double z) const { return (z - cameraZ) * 12.0 / (426 - cameraY) + driftV; }
    void corners(double (&points)[7][4]) const {
        for (int i = 0; i < 7; ++i) {
            const double angle = i * 1.0471975512, radius = i ? 3000 : 0;
            const double x = std::round(fanX + radius * std::cos(angle)), z = std::round(fanZ + radius * std::sin(angle));
            points[i][0] = x; points[i][1] = z;
            points[i][2] = std::round((u(x) + tilesU * 64) * 32) / 32;
            points[i][3] = std::round((v(z) + tilesV * 32) * 32) / 32;
        }
    }
};

struct Params { float wr64SkyU = 0, wr64SkyV = 0; };
struct Mode { uint32_t L = 0, H = 0; };
struct Call {
    struct { uint32_t triangleCount = 6; Mode colorCombiner{0xFC11C223U, 0xFF87FFFFU}, otherMode{0x00504240U, 0x00882C3FU}; } callDesc;
    struct { uint32_t faceIndicesStart = 0; } meshDesc;
    Wr64SkyMotion wr64SkyMotion;
};
struct Draw {
    std::vector<float> posFloats, velFloats, tcFloats, tcVelFloats;
    std::vector<uint32_t> faceIndices;
};
struct Projection { uint32_t transformsIndex = 0, gameCallCount = 1; std::vector<Call> gameCalls{1}; };
struct Pair { uint32_t projectionCount = 1; std::vector<Projection> projections{1}; };
struct Workload { Draw drawData; uint32_t fbPairCount = 1; std::vector<Pair> fbPairs{1}; };

static Workload draw(const Scene &scene) {
    Workload w;
    double points[7][4];
    scene.corners(points);
    for (auto &p : points) {
        for (double value : { p[0], 400.0, p[1] }) w.drawData.posFloats.push_back(float(value));
        for (int i = 0; i < 3; ++i) w.drawData.velFloats.push_back(1234.0f);
        for (int i = 0; i < 2; ++i) { w.drawData.tcFloats.push_back(float(p[2 + i])); w.drawData.tcVelFloats.push_back(99.0f); }
    }
    for (uint32_t i = 1; i <= 6; ++i) for (uint32_t index : { 0u, i, i % 6 + 1 }) w.drawData.faceIndices.push_back(index);
    return w;
}

int main() {
    // Recorded layers are planes, and the reader recovers them.
    for (const auto &capture : CloudCaptureFixtures::Captures) {
        double points[7][4];
        for (int i = 0; i < 7; ++i) {
            points[i][0] = capture.positions[i][0]; points[i][1] = capture.positions[i][2];
            points[i][2] = capture.texcoords[i][0]; points[i][3] = capture.texcoords[i][1];
        }
        Wr64SkyChart chart;
        require(Wr64SkyChart::fit(points, 7, chart), "recorded clouds form a plane");
        points[3][2] += 64;
        require(!Wr64SkyChart::fit(points, 7, chart), "an overflow within the fan is refused");
    }

    // Ride, hop on waves, wrap and move the fan. Seen from the camera, the
    // computed clouds must never do more than drift.
    Scene scene;
    Wr64SkyDetail sky;
    double lastU[3] = {}, lastV[3] = {};
    bool started = false;
    for (int frame = 0; frame < 4000; ++frame) {
        scene.cameraX += 46; scene.cameraZ += 30 * std::sin(frame * 0.01);
        scene.cameraY = 60 + 25 * std::sin(frame * 0.2);
        scene.driftU += 0.6; scene.driftV += 0.2;
        if (frame % 37 == 0) { scene.fanX = scene.cameraX + 2500 * std::cos(frame); scene.fanZ = scene.cameraZ + 2500 * std::sin(frame); }
        if (frame % 53 == 0) { scene.tilesU = frame % 5 - 2; scene.tilesV = frame % 7 - 3; }
        Workload w = draw(scene);
        auto &call = w.fbPairs[0].projections[0].gameCalls[0];
        Params params;
        sky.begin(0);
        sky.mark(call, w.drawData, params, 0, [&](size_t, double &x, double &z) { x = scene.cameraX; z = scene.cameraZ; return true; });
        require(params.wr64SkyU != 0, "clouds are marked");
        require(call.wr64SkyMotion.valid == started && !call.wr64SkyMotion.cut, "ordinary riding is followed without a cut");
        const double offsets[3][2] = { {0, 0}, {2000, 1000}, {-1500, 2500} };
        require(wr64FinalizeSkyMotion(w, [](uint32_t) { return true; }) == started, "motion is written once there is a previous frame");
        Wr64SkyChart chart = call.wr64SkyMotion.now, motion;
        double velocity[7][4];
        for (int i = 0; i < 7; ++i) {
            velocity[i][0] = w.drawData.posFloats[i * 3]; velocity[i][1] = w.drawData.posFloats[i * 3 + 2];
            velocity[i][2] = w.drawData.tcVelFloats[i * 2]; velocity[i][3] = w.drawData.tcVelFloats[i * 2 + 1];
        }
        require(Wr64SkyChart::fit(velocity, 7, motion), "motion is a plane too");
        for (int i = 0; i < 3; ++i) {
            const double x = scene.cameraX + offsets[i][0], z = scene.cameraZ + offsets[i][1];
            const auto uv = chart.at(x, z);
            const double u = uv[0] + params.wr64SkyU - 0.5, v = uv[1] + params.wr64SkyV;
            if (started) {
                require(std::abs(u - lastU[i]) < 8 && std::abs(v - lastV[i]) < 8, "clouds never jump on the screen");
                // The first output between two frames shows the previous frame.
                const auto back = motion.at(x - 46, z - 30 * std::sin(frame * 0.01));
                const auto here = chart.at(x - 46, z - 30 * std::sin(frame * 0.01));
                require(std::abs(here[0] - back[0] + params.wr64SkyU - 0.5 - lastU[i]) < 0.3 &&
                    std::abs(here[1] - back[1] + params.wr64SkyV - lastV[i]) < 0.3, "outputs between two frames join up");
                require(w.drawData.velFloats[4] == 0, "the layer itself stays put");
            }
            lastU[i] = u; lastV[i] = v;
        }
        started = true;
    }

    // Two draws in one frame both compare with the previous frame.
    {
        Wr64SkyDetail twice;
        Scene s;
        for (int frame = 0; frame < 2; ++frame) {
            s.driftU += 1;
            twice.begin(0);
            for (int i = 0; i < 2; ++i) {
                Workload w = draw(s);
                auto &call = w.fbPairs[0].projections[0].gameCalls[0];
                Params params;
                twice.mark(call, w.drawData, params, 0, [](size_t, double &x, double &z) { x = z = 0; return true; });
                if (frame) require(std::abs(call.wr64SkyMotion.at(0, 0)[0] - 1) < 0.1, "a second draw keeps its motion");
            }
        }
        // Another camera is a cut, and an unmatched one shows no motion.
        s.driftU += 29;
        Workload w = draw(s);
        auto &call = w.fbPairs[0].projections[0].gameCalls[0];
        Params params;
        twice.begin(0);
        twice.mark(call, w.drawData, params, 0, [](size_t, double &x, double &z) { x = z = 0; return true; });
        require(call.wr64SkyMotion.cut && call.wr64SkyMotion.at(500, 500)[0] == 0, "a cut has no motion");
        call.wr64SkyMotion.cut = false;
        require(wr64FinalizeSkyMotion(w, [](uint32_t) { return false; }) && w.drawData.tcVelFloats[0] == 0, "unmatched cameras hold the clouds");
        w.drawData.tcFloats[0] = std::numeric_limits<float>::quiet_NaN();
        call.wr64SkyMotion.valid = false;
        twice.mark(call, w.drawData, params, 0, [](size_t, double &x, double &z) { x = z = 0; return true; });
        require(!call.wr64SkyMotion.valid && std::isfinite(params.wr64SkyU), "bad input leaves the drift alone");
    }

    require(wr64SkyDetailEnabled(0), "on by default");
    setWr64SkyDetail(0, false);
    require(!wr64SkyDetailEnabled(0) && wr64SkyDetailEnabled(1), "every course has its own sky");
    Workload w = draw(scene);
    Params params;
    sky.begin(0);
    sky.mark(w.fbPairs[0].projections[0].gameCalls[0], w.drawData, params, 0, [&](size_t, double &x, double &z) { x = scene.cameraX; z = scene.cameraZ; return true; });
    require(params.wr64SkyU == 0 && w.fbPairs[0].projections[0].gameCalls[0].wr64SkyMotion.valid, "the original clouds move evenly too");
    std::cout << "PASS\n";
}

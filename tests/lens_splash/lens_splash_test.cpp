#include "rt64_wr64_lens.h"
#include "rt64_wr64_rain.h"

#include <cstdlib>
#include <iostream>
#include <vector>

static void require(bool value, const char *message) {
    if (!value) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
}

// Airborne steps ending at the given speed, then the speeds after contact.
static float land(int air, float fall, const std::vector<float> &after) {
    RT64::Wr64LandingWatch watch;
    float y = 0.0f, result = 0.0f;
    watch.step(y, 8);
    for (int i = 0; i < air; ++i) watch.step(y += fall + float(air - i) * 1.6f, 0);
    watch.step(y += fall, 6);
    for (float speed : after) result = std::max(result, watch.step(y += speed, 8));
    return result;
}

int main() {
    // Recorded landings in the Marine Fortress storm.
    const float slap = land(14, -16.3f, { -10.6f, -1.9f, 9.1f }), hard = land(17, -16.3f, { -3.1f, 7.8f, 13.4f });
    require(slap > 0.35f && hard > slap && hard <= 1.0f, "a slap throws water, a harder one more");
    require(land(11, -12.5f, { -9.3f, -6.7f, -3.2f }) == 0.0f, "diving in stays dry");
    require(land(11, -11.1f, { -9.6f, -5.6f, 0.9f }) == 0.0f, "so does this one");
    require(land(3, -12.0f, { 4.0f, 9.0f }) == 0.0f, "a hop is no jump");
    require(land(12, -6.0f, { 5.0f, 9.0f }) == 0.0f, "a gentle landing stays dry");

    RT64::Wr64LandingWatch watch;
    for (int i = 0; i < 20; ++i) watch.step(1000.0f, 0);
    require(watch.step(-500.0f, 8) == 0.0f && watch.step(0.0f, 8) == 0.0f && watch.step(0.0f, 8) == 0.0f, "being placed is no landing");

    require(RT64::wr64LensState(5000).strength == 0.0f, "dry at first");
    RT64::wr64SplashLens(0.8f, 5000);
    const auto wet = RT64::wr64LensState(5500);
    require(std::abs(wet.age - 0.5f) < 1e-4f && std::abs(wet.strength - 0.8f) < 0.01f, "wet afterwards");
    RT64::wr64SplashLens(0.8f, 6000);
    require(RT64::wr64LensState(6000).seed != wet.seed, "no two splashes alike");
    require(RT64::wr64LensState(9300).strength == 0.0f, "it dries");
    RT64::wr64SplashLens(1.0f, 9500);
    RT64::setWr64Lens(false);
    require(RT64::wr64LensState(9600).strength == 0.0f, "can be turned off");

    RT64::Wr64RainFade rain;
    require(rain.update(20000) == 0.0f, "dry without a course");
    for (uint64_t t = 20000; t <= 21000; t += 50) { RT64::wr64ShowRain(0.8f, t); rain.update(t); }
    require(std::abs(rain.update(21000) - 0.8f) < 0.01f, "rains while the course is shown");
    for (uint64_t t = 21000; t <= 22500; t += 16) rain.update(t);
    require(rain.update(22500) == 0.0f, "menus are dry");

    RT64::Wr64RainWind wind;
    float left = 0.0f, right = 0.0f, calm = 1.0f, wild = 0.0f;
    for (int i = 0; i < 60 * 60; ++i) {
        const float angle = wind.angle, run = wind.run;
        wind.advance(1.0f / 60.0f);
        left = std::min(left, wind.angle); right = std::max(right, wind.angle);
        calm = std::min(calm, wind.gust); wild = std::max(wild, wind.gust);
        require(wind.run > run && (i == 0 || std::fabs(wind.angle - angle) < 0.05f), "the wind never jumps");
    }
    require(left < -0.5f && right > 0.5f && calm < 0.15f && wild > 0.85f, "it veers and gusts");
    std::cout << "PASS\n";
}

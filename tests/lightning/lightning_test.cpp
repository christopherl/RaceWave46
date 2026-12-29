#include "wr64_thunder.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

static void require(bool value, const char *message) {
    if (!value) { std::fprintf(stderr, "FAIL %s\n", message); std::exit(1); }
}

// Seconds of thunder after a strike. A path writes it as raw 48 kHz stereo.
static std::vector<std::int16_t> play(float distance, uint32_t seed, const char *path) {
    static uint64_t start = 100000;
    start += 20000;
    wr64::audio::Thunder thunder;
    RT64::wr64PublishStrike({ start, seed, distance });
    std::vector<std::int16_t> all;
    for (int block = 0; block < 48000 * 16 / 1024; ++block) {
        std::int16_t samples[2048] = {};
        thunder.mix(samples, 2048, 48000, start + uint64_t(block) * 1024 / 48);
        all.insert(all.end(), samples, samples + 2048);
    }
    if (path) if (std::FILE *file = std::fopen(path, "wb")) { std::fwrite(all.data(), 2, all.size(), file); std::fclose(file); }
    return all;
}

int main(int argc, char **argv) {
    using namespace RT64;
    // Two minutes of storm.
    Wr64Thunderstorm storm;
    int strikes = 0;
    uint64_t previous = 0;
    for (uint64_t now = 10000; now < 130000; now += 50) if (storm.update(now, 1.0f)) {
        ++strikes;
        require(previous == 0 || now >= previous + 1000, "strikes keep apart");
        previous = now;
    }
    require(strikes >= 6 && strikes <= 25, "strikes now and then");
    require(!storm.update(500000, 1.0f) && !storm.update(500050, 1.0f), "a new race does not start with one");

    for (uint32_t seed = 0; seed < 200; ++seed) {
        const Wr64Strike strike{ 1000, seed, 0.0f };
        int rises = 0; float last = 0.0f; bool rising = false;
        for (uint64_t t = 1000; t < 3100; t += 5) {
            const float level = strike.light(t, Wr64FlashStyle::Full);
            require(level >= 0.0f && level <= 1.0f, "light stays in range");
            if (level > last + 0.1f && !rising) { ++rises; rising = true; } else if (level < last) rising = false;
            last = level;
            require(strike.light(t, Wr64FlashStyle::Off) == 0.0f, "flashes can be off");
        }
        require(rises >= 1 && rises <= 3 && last == 0.0f, "no more than three flashes");
        float soft = 0.0f; bool fell = false;
        for (uint64_t t = 1000; t < 3000; t += 5) {
            const float level = strike.light(t, Wr64FlashStyle::Soft);
            require(std::fabs(level - soft) < 0.02f && !(fell && level > soft + 1e-5f), "soft light swells once");
            fell |= level < soft; soft = level;
        }
    }

    const auto close = play(0.05f, 3, argc > 1 ? argv[1] : nullptr), far = play(0.9f, 4, argc > 2 ? argv[2] : nullptr);
    const auto loudness = [](const std::vector<std::int16_t> &all, float from, float to) {
        double sum = 0; size_t n = 0;
        for (size_t i = size_t(from * 96000); i < size_t(to * 96000) && i < all.size(); ++i, ++n) sum += double(all[i]) * all[i];
        return std::sqrt(sum / double(n));
    };
    std::printf("close %.0f %.0f %.0f, far %.0f %.0f %.0f\n", loudness(close, 0.5f, 1), loudness(close, 1, 3), loudness(close, 3, 5), loudness(far, 5.6f, 7), loudness(far, 7, 9), loudness(far, 9, 12));
    require(loudness(close, 0.0f, 0.2f) == 0.0 && loudness(far, 0.0f, 5.0f) == 0.0, "thunder comes after the light");
    require(loudness(close, 0.6f, 1.6f) > 1.3 * loudness(far, 6.0f, 9.0f) && loudness(far, 6.0f, 9.0f) > 300, "far thunder is weaker but audible");
    require(loudness(close, 14, 16) == 0.0 && loudness(far, 15.5f, 16) == 0.0, "it ends");
    std::puts("PASS");
}

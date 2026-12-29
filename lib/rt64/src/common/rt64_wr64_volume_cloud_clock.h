#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    inline Wr64PerCourse<bool> wr64VolumeCloudSetting{ false };

    // Clouds of a course in fair weather. The storm has its own look.
    struct Wr64VolumeCloudLook {
        float open;  // Higher leaves more of the sky free.
        float tall;  // How far they tower, one at most.
        float thick; // How quickly they become opaque.
        float glow;  // How much they shine around the sun.
        std::array<float, 3> lit, shade; // In the light and away from it.
    };

    inline const Wr64VolumeCloudLook &wr64VolumeCloudLook(uint32_t course) {
        static constexpr std::array<Wr64VolumeCloudLook, Wr64CourseCount> looks = {{
            { 0.83f, 1.00f, 7.0f, 0.35f, { 1.00f, 1.00f, 0.98f }, { 0.60f, 0.71f, 0.84f } }, // Dolphin Park: trade wind cumulus
            { 0.86f, 0.80f, 7.0f, 0.35f, { 1.00f, 1.00f, 0.98f }, { 0.62f, 0.73f, 0.86f } }, // Sunny Beach: small and white
            { 0.72f, 0.80f, 5.0f, 1.00f, { 1.00f, 0.69f, 0.46f }, { 0.60f, 0.37f, 0.36f } }, // Sunset Bay: apricot over dusty rose
            { 0.60f, 0.90f, 6.0f, 0.15f, { 0.90f, 0.93f, 0.96f }, { 0.44f, 0.50f, 0.57f } }, // Marine Fortress: heavy gray
            { 0.72f, 0.50f, 3.0f, 0.25f, { 0.95f, 0.96f, 0.96f }, { 0.70f, 0.75f, 0.78f } }, // Drake Lake: pale morning veil
            { 0.69f, 0.90f, 6.0f, 0.30f, { 1.00f, 0.98f, 0.93f }, { 0.52f, 0.60f, 0.71f } }, // Port Blue: sea breeze
            { 0.69f, 0.75f, 5.0f, 0.60f, { 0.46f, 0.38f, 0.66f }, { 0.12f, 0.09f, 0.23f } }, // Twilight City: moonlit violet
            { 0.77f, 1.00f, 8.0f, 0.35f, { 1.00f, 1.00f, 0.97f }, { 0.58f, 0.70f, 0.84f } }, // Southern Island: tall and bright
            { 0.74f, 0.65f, 5.0f, 0.30f, { 1.00f, 1.00f, 1.00f }, { 0.64f, 0.75f, 0.90f } }, // Glacier Coast: cold and thin
        }};
        return looks[course < Wr64CourseCount ? course : 0];
    }

    // The clouds are kept as pictures of the whole sky. One is drawn strip by
    // strip while the two before it are shown, blended from the older to the
    // newer. The drift between a picture and now is made up for in the lookup,
    // so clouds move with every frame although a picture takes many.
    class Wr64VolumeCloudClock {
    public:
        static constexpr uint32_t Strips = 32;
        // Kilometers after which the wind's offset repeats: 256 cells of the
        // broadest noise. See Wr64VolumeCloudsPS.hlsl.
        static constexpr double Period = 256.0 / 0.22;
        static constexpr double WindX = 0.034, WindZ = 0.021, Growth = 0.030;

        // Which picture is drawn, and which are shown.
        uint32_t writing = 0, older = 1, newer = 2;
        uint32_t firstStrip = 0, strips = 0;
        float blend = 0.0f;
        bool shown = false;

        // Once per presented frame, before anything of it is recorded.
        // sky: which clouds. Others start over.
        void advance(uint64_t now, uint32_t sky) {
            const uint64_t step = last_ != 0 && now > last_ ? now - last_ : 0;
            const bool returned = last_ == 0 || step > 2000 || now < last_ || sky != sky_;
            sky_ = sky;
            last_ = now;
            seconds_ += double(std::min<uint64_t>(step, 100)) / 1000.0;
            if (returned) { filled_ = 0; next_ = 0; }
            if (next_ >= Strips) {
                next_ = 0;
                const uint32_t free = older;
                // The very first picture stands in for the one before it.
                older = filled_ == 0 ? writing : newer;
                newer = writing;
                at_[older] = filled_ == 0 ? at_[writing] : at_[older];
                writing = filled_ == 0 ? (writing + 1) % 3 : free;
                if (writing == newer || writing == older) writing = 3 - newer - older;
                filled_ = std::min(filled_ + 1, 2u);
            }
            if (next_ == 0) at_[writing] = seconds_;
            shown = filled_ > 0;
            // Until there is anything to show, hurry.
            strips = std::min(shown ? 1u : 8u, Strips - next_);
            firstStrip = next_;
            blend = filled_ > 1 ? float(next_) / float(Strips) : 1.0f;
            next_ += strips;
        }

        float writeX() const { return wrapped(at_[writing] * WindX); }
        float writeZ() const { return wrapped(at_[writing] * WindZ); }
        float writeGrowth() const { return float(std::fmod(at_[writing] * Growth, 256.0)); }
        // Seconds from a picture to now.
        float age(uint32_t picture) const { return float(seconds_ - at_[picture]); }

    private:
        static float wrapped(double value) { return float(std::fmod(value, Period)); }
        uint64_t last_ = 0;
        double seconds_ = 0.0, at_[3]{};
        uint32_t next_ = 0, filled_ = 0, sky_ = UINT32_MAX;
    };
}

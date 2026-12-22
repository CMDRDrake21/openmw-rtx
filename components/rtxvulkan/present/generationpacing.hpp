#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>

namespace Rtx
{
    /// When the frame the game drew follows the one generated ahead of it: the arithmetic of `PresentPacer`, which
    /// reads the clock. A generated frame is shown as soon as the device has made it, and the real one **half a frame's
    /// step later**, so the frames shown stand evenly between two the game drew.
    ///
    /// The step is that between the moments the device finished one real frame and the next, held level over a few.
    /// Never more than the last step taken itself, so a frame that came early is not held for a pace the game has left.
    class GenerationPacing
    {
    public:
        using Clock = std::chrono::steady_clock;

        /// A step longer than this is a stop, a load or a stall, and says nothing of the pace after it.
        static constexpr Clock::duration sLongestStep = std::chrono::milliseconds(100);

        /// The device finished a frame at `now`. Answers how long after `now` the real frame is shown where a generated
        /// one goes first: nought at the first frame and after a stall.
        Clock::duration finished(const Clock::time_point now)
        {
            const std::optional<Clock::time_point> before = std::exchange(mLast, now);
            const Clock::duration step = before.has_value() ? now - *before : Clock::duration::zero();
            if (step <= Clock::duration::zero() || step > sLongestStep)
            {
                mStep.reset();
                return Clock::duration::zero();
            }

            mStep = mStep.has_value() ? (*mStep * 3 + step) / 4 : step;
            return std::min(*mStep, step) / 2;
        }

    private:
        std::optional<Clock::time_point> mLast;
        std::optional<Clock::duration> mStep;
    };

    /// How many frames the game drew and how many the screen was handed, counted apart from the frame times, which are
    /// the game's own frames' alone.
    class ShownCount
    {
    public:
        using Clock = std::chrono::steady_clock;

        /// How long a count runs before it is said.
        static constexpr Clock::duration sSaidEvery = std::chrono::seconds(30);

        struct Rates
        {
            double mReal = 0.0;
            double mShown = 0.0;
        };

        /// A real frame was shown at `now`, `generated` of them made ahead of it. Answers the frames a second of each
        /// kind once a count ran its length with any generated in it, and starts the next.
        std::optional<Rates> add(const Clock::time_point now, const std::uint32_t generated)
        {
            if (!mFrom.has_value())
            {
                mFrom = now;
                return std::nullopt;
            }
            ++mReal;
            mGenerated += generated;

            const Clock::duration ran = now - *mFrom;
            if (ran < sSaidEvery)
                return std::nullopt;

            const double seconds = std::chrono::duration<double>(ran).count();
            const Rates rates{ .mReal = mReal / seconds, .mShown = (mReal + mGenerated) / seconds };
            const bool any = mGenerated > 0;
            mFrom = now;
            mReal = 0;
            mGenerated = 0;
            return any ? std::optional(rates) : std::nullopt;
        }

    private:
        std::optional<Clock::time_point> mFrom;
        std::uint32_t mReal = 0;
        std::uint32_t mGenerated = 0;
    };
}

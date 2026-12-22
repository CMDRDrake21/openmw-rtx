#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>

namespace Rtx
{
    /// When the frame the game drew follows the ones generated ahead of it: the arithmetic of `PresentPacer`, which
    /// reads the clock. The first generated frame is shown as soon as the device has made it, and each after it, the
    /// real one last, **an even share of a frame's step later**, so the frames shown stand evenly between two the game
    /// drew.
    ///
    /// The step is that between the moments the device finished one real frame and the next, held level over a few.
    /// Never more than the last step taken itself, so a frame that came early is not held for a pace the game has left.
    class GenerationPacing
    {
    public:
        using Clock = std::chrono::steady_clock;

        /// A step longer than this is a stop, a load or a stall, and says nothing of the pace after it.
        static constexpr Clock::duration sLongestStep = std::chrono::milliseconds(100);

        /// The device finished a frame at `now` with `generated` made ahead of it. Answers how far apart the frames of
        /// it are shown: nought at the first frame and after a stall.
        Clock::duration finished(const Clock::time_point now, const std::uint32_t generated = 1)
        {
            const std::optional<Clock::time_point> before = std::exchange(mLast, now);
            const Clock::duration step = before.has_value() ? now - *before : Clock::duration::zero();
            if (step <= Clock::duration::zero() || step > sLongestStep)
            {
                mStep.reset();
                return Clock::duration::zero();
            }

            mStep = mStep.has_value() ? (*mStep * 3 + step) / 4 : step;
            return std::min(*mStep, step) / (generated + 1);
        }

    private:
        std::optional<Clock::time_point> mLast;
        std::optional<Clock::duration> mStep;
    };

    /// How many frames to generate ahead of each the game draws: **as many as the screen has refreshes for and no
    /// more**, since one past its refreshes takes the card's time and is never seen. A game of 72 frames a second on a
    /// screen of 240 has room for three shown a frame, two of them generated.
    ///
    /// A count is changed only once another was wished for `sHeld` frames in a row. It does not swing between two of
    /// its own making: a frame more generated slows the game, which leaves the more room for it.
    class GenerationCount
    {
    public:
        using Clock = std::chrono::steady_clock;

        /// What a card makes at the most is the library's to say; past this many the renderer holds no images.
        static constexpr std::uint32_t sMost = 3;

        static constexpr std::uint32_t sHeld = 45;

        /// A frame is handed to the screen at `now`, whose refreshes a second are `refresh`, nought where nobody knows.
        /// Answers how many are generated ahead of it, one to `most`.
        std::uint32_t choose(const Clock::time_point now, const double refresh, const std::uint32_t most)
        {
            const std::optional<Clock::time_point> before = std::exchange(mLast, now);
            const std::uint32_t last = std::clamp(mCount, 1u, std::max(most, 1u));
            mCount = last;
            if (!before.has_value() || refresh <= 0.0)
                return last;

            const double step = std::chrono::duration<double>(now - *before).count();
            if (step <= 0.0 || now - *before > GenerationPacing::sLongestStep)
                return last;
            mStep = mStep > 0.0 ? mStep + (step - mStep) / 16.0 : step;

            // A game a hair past a whole share of the refresh, as one the driver holds to it is, counts as at it.
            const auto shown = static_cast<std::uint32_t>(std::clamp(mStep * refresh + 0.05, 0.0, 100.0));
            const std::uint32_t wished = std::clamp(shown > 0 ? shown - 1 : 0, 1u, std::max(most, 1u));
            mWished = wished == mCount ? 0 : mWished + 1;
            if (mWished >= sHeld)
            {
                mCount = wished;
                mWished = 0;
            }
            return mCount;
        }

    private:
        std::optional<Clock::time_point> mLast;
        double mStep = 0.0;
        std::uint32_t mCount = 1;
        std::uint32_t mWished = 0;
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

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>

#include <components/rtx/renderer/framespend.hpp>

namespace MWRender
{
    /// What the frames of a played session spend on the host, a mean said every half minute. **`wait` and `sleep` are
    /// the processor standing for the card**: near nought together, a place is held back by the processor, and nothing
    /// else a player's log holds says so. `wait` is a share of `finish`, `sleep` of `update`, `preprocess` of `walk`,
    /// and `bake` and `upload` of `place`.
    class SpendSample
    {
    public:
        using Clock = std::chrono::steady_clock;

        static constexpr std::chrono::seconds sSaidEvery{ 30 };

        /// A frame that took longer is a hitch or a load, and none of the pace.
        static constexpr double sLongestMs = 45.0;

        /// Takes a frame closed at `now`. Answers the line once a sample is whole, and starts the next.
        std::optional<std::string> add(const Clock::time_point now, const Rtx::FrameSpend& closed)
        {
            if (closed.at(Rtx::Timing::Frame) > sLongestMs)
                return std::nullopt;
            if (mFrames == 0)
                mSince = now;
            ++mFrames;
            for (std::size_t at = 0; at < Rtx::sTimingCount; ++at)
                mSum.mMs[at] += closed.mMs[at];
            if (now - mSince < sSaidEvery)
                return std::nullopt;

            std::string line = std::format("Picture, a mean of {} frames:", mFrames);
            for (const auto& [timing, name] : Rtx::sTimings.mNames)
                if (const double ms = mSum.at(timing) / mFrames; ms >= sSmallMs)
                    line += std::format(" {} {:.1f}", name, ms);
            mSum = {};
            mFrames = 0;
            return line;
        }

    private:
        static constexpr double sSmallMs = 0.05;

        Rtx::FrameSpend mSum;
        std::uint32_t mFrames = 0;
        Clock::time_point mSince{};
    };
}

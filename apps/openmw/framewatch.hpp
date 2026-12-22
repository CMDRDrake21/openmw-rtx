#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace LuaUtil
{
    struct CollectorReport;
}

namespace OMW
{
    /// What the main thread's frame is made of, in the order it is spent, then what runs beside it.
    enum class FramePart : std::size_t
    {
        Pace, ///< Standing for the card or for the frame-rate limit.
        CollectorWait, ///< Standing for Lua's garbage collector.
        Input,
        Sound,
        LuaSync,
        LuaApply, ///< Doing what the scripts asked of the game, their widgets the most of it. A share of `LuaSync`.
        State,
        Script,
        Mechanics,
        Physics,
        World,
        Gui,
        Upkeep, ///< Between the interface and the picture: what is freed, what the scene's callbacks move.
        Focus,
        Render,
        LuaWait, ///< Standing for the scripts' update once the picture is made.

        LuaBeside, ///< The scripts' update on its own thread.
        Number,
    };

    /// **What a long frame spent its time on, in one line of the log.** A summary of frame times says that a session
    /// had 455 hitches and not one word of why; this names the part that was long, the collector's longest step and the
    /// slowest script. Costs two reads of the clock a part.
    class FrameWatch
    {
    public:
        using Clock = std::chrono::steady_clock;

        /// Adds to the part, from whichever thread runs it.
        void add(FramePart part, Clock::duration took);

        /// Ends the frame the main thread was in and begins the next. Called where Lua's thread stands still, as the
        /// collector's report is its own. Returns the line a long frame is worth, or nothing.
        /// @param slowestAction what a script asked for that took the longest to do, in `slowestActionMs`.
        std::string endFrame(Clock::time_point now, const LuaUtil::CollectorReport& collector, double slowestScriptMs,
            std::string_view slowestScript, double slowestActionMs = 0.0, std::string_view slowestAction = {});

        /// How long what the ordinary frames are made of is added up before a line tells of it: which of the processor
        /// and the card a place is held back by, which no line about a long frame says.
        static constexpr std::chrono::seconds sSample{ 30 };

        /// A frame this long is worth a line, where it is also more than twice what frames have been taking.
        static constexpr std::chrono::milliseconds sLong{ 45 };

        /// No more than one line in this time; the frames in between are counted on the next.
        static constexpr std::chrono::milliseconds sApart{ 500 };

    private:
        /// Adds an ordinary frame to the sample, and returns the line a full one is worth, or nothing.
        std::string sample(Clock::time_point now, double frameMs,
            const std::array<double, static_cast<std::size_t>(FramePart::Number)>& parts);

        std::array<std::atomic<Clock::duration::rep>, static_cast<std::size_t>(FramePart::Number)> mParts{};
        Clock::time_point mBegan{};
        Clock::time_point mTold{};
        double mUsualMs = 0.0;
        std::uint32_t mUntold = 0;

        /// The ordinary frames since the last line about them: each part's whole time, theirs and their number.
        std::array<double, static_cast<std::size_t>(FramePart::Number)> mSampledParts{};
        double mSampledMs = 0.0;
        std::uint32_t mSampledFrames = 0;
        Clock::time_point mSampledSince{};
    };

    /// Times the part it stands in.
    class WatchedPart
    {
    public:
        WatchedPart(FrameWatch& watch, FramePart part)
            : mWatch(watch)
            , mPart(part)
            , mStart(FrameWatch::Clock::now())
        {
        }

        WatchedPart(const WatchedPart&) = delete;
        WatchedPart& operator=(const WatchedPart&) = delete;

        ~WatchedPart() { mWatch.add(mPart, FrameWatch::Clock::now() - mStart); }

    private:
        FrameWatch& mWatch;
        const FramePart mPart;
        const FrameWatch::Clock::time_point mStart;
    };
}

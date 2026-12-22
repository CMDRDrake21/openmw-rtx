#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>

struct lua_State;

namespace LuaUtil
{
    /// What the collector did over a stretch of frames (`Collector::takeReport`).
    struct CollectorReport
    {
        std::uint32_t mSteps = 0;
        std::uint32_t mCyclesEnded = 0;
        std::chrono::steady_clock::duration mSpent{};
        std::chrono::steady_clock::duration mLongestStep{};

        /// The phase the longest step belonged to.
        std::string_view mLongestPhase = "none";

        /// Lua's heap after the last step.
        std::size_t mHeapKb = 0;

        /// How many userdata the last atomic phase walked, or nought where LuaJIT does not say.
        std::uint32_t mAtomicUserdata = 0;
    };

    /// **Lua's garbage collected a slice at a time by the clock**, as Unreal's incremental collector spreads its
    /// reachability pass over frames. LuaJIT on its own collects inside whichever allocation crosses its threshold, in
    /// steps it counts in kilobytes, so a script pays for it in the middle of a frame that waits for the script. Here
    /// the owner of the idle time says when a slice runs and what ends it, a cycle begins well before the heap doubles,
    /// and the threshold is set out of the way after every slice, as the net under a frame that allocates more than
    /// the heap holds.
    ///
    /// For the one thread that holds the Lua state while it is called; `stop` alone may be asked from another.
    class Collector
    {
    public:
        using Clock = std::chrono::steady_clock;

        explicit Collector(lua_State* state);

        /// Collects until `stop` holds and `atLeast` has gone by, until `atMost` has gone by, or until there is
        /// nothing to collect. The atomic phase, the one step that cannot be cut, is left for the start of a slice
        /// where the whole of the idle time is ahead of it.
        void slice(Clock::duration atLeast, Clock::duration atMost, const std::atomic<bool>& stop);

        /// How long a slice must run however late it is: nought while the heap is near what the last cycle left, and
        /// more the further the scripts are ahead of the collector.
        Clock::duration owed() const;

        /// What was done since the last call.
        CollectorReport takeReport();

    private:
        bool step();
        std::size_t heapKb() const;

        lua_State* mState;
        std::size_t mLiveKb;
        bool mCollecting = false;
        std::uint32_t mAtomicPutOff = 0;
        CollectorReport mReport;
    };
}

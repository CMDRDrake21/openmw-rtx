#include "collector.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include <lua.hpp>
#include <luajit.h>

namespace LuaUtil
{
    namespace
    {
        /// A cycle begins once the heap holds this much garbage, or a quarter of what the last cycle left where that
        /// is more: a cycle marks everything alive, so a small heap is not marked over and over.
        constexpr std::size_t sGarbageKb = 32 * 1024;

        /// How many slices the atomic phase waits for one that starts with it.
        constexpr std::uint32_t sAtomicPutOffMost = 30;

        constexpr std::int32_t sAtomicPhase = 2;

        std::int32_t phaseOf(lua_State* state)
        {
#ifdef LUAJIT_HAS_GCINFO
            return static_cast<std::int32_t>(luaJIT_gcinfo(state, 0));
#else
            (void)state;
            return -1;
#endif
        }

        std::string_view phaseName(std::int32_t phase)
        {
            constexpr std::array<std::string_view, 6> names{ "start", "mark", "atomic", "sweep strings", "sweep",
                "finalize" };
            if (phase < 0 || std::cmp_greater_equal(phase, names.size()))
                return "unknown";
            return names[static_cast<std::size_t>(phase)];
        }

        std::size_t garbageKept(std::size_t liveKb)
        {
            return std::max(liveKb / 4, sGarbageKb);
        }
    }

    Collector::Collector(lua_State* state)
        : mState(state)
        , mLiveKb(heapKb())
    {
        mReport.mHeapKb = mLiveKb;
    }

    std::size_t Collector::heapKb() const
    {
        return static_cast<std::size_t>(lua_gc(mState, LUA_GCCOUNT, 0));
    }

    bool Collector::step()
    {
        const std::int32_t phase = phaseOf(mState);
        const Clock::time_point start = Clock::now();
        const bool ended = lua_gc(mState, LUA_GCSTEP, 0) == 1;
        const Clock::duration took = Clock::now() - start;

        ++mReport.mSteps;
        mReport.mSpent += took;
        if (took > mReport.mLongestStep)
        {
            mReport.mLongestStep = took;
            mReport.mLongestPhase = phaseName(phase);
        }
        return ended;
    }

    void Collector::slice(Clock::duration atLeast, Clock::duration atMost, const std::atomic<bool>& stop)
    {
        // A full collection from elsewhere, as a game's end asks for, leaves a smaller heap than the last cycle's.
        mLiveKb = std::min(mLiveKb, heapKb());
        if (!mCollecting && heapKb() < mLiveKb + garbageKept(mLiveKb))
        {
            lua_gc(mState, LUA_GCRESTART, -1);
            mReport.mHeapKb = heapKb();
            return;
        }
        mCollecting = true;

        const Clock::time_point start = Clock::now();
        bool first = true;
        while (true)
        {
            const Clock::duration spent = Clock::now() - start;
            if (spent >= atMost || (stop.load(std::memory_order_acquire) && spent >= atLeast))
                break;
            if (phaseOf(mState) == sAtomicPhase && !first && mAtomicPutOff < sAtomicPutOffMost)
            {
                ++mAtomicPutOff;
                break;
            }
            if (phaseOf(mState) == sAtomicPhase)
                mAtomicPutOff = 0;
            first = false;
            if (step())
            {
                mCollecting = false;
                mLiveKb = heapKb();
                ++mReport.mCyclesEnded;
                break;
            }
        }

        // Here and above, twice the heap as it stands, by LuaJIT's default pause: nothing collects inside a script
        // until then.
        lua_gc(mState, LUA_GCRESTART, -1);
        mReport.mHeapKb = heapKb();
    }

    Collector::Clock::duration Collector::owed() const
    {
        using namespace std::chrono_literals;
        if (!mCollecting)
            return {};
        const std::size_t garbage = heapKb() - std::min(heapKb(), mLiveKb);
        const std::size_t kept = garbageKept(mLiveKb);
        if (garbage > kept * 8)
            return 4ms;
        if (garbage > kept * 4)
            return 2ms;
        if (garbage > kept * 2)
            return 1ms;
        return {};
    }

    CollectorReport Collector::takeReport()
    {
#ifdef LUAJIT_HAS_GCINFO
        mReport.mAtomicUserdata = luaJIT_gcinfo(mState, 1);
#endif
        const std::size_t heap = mReport.mHeapKb;
        CollectorReport taken = std::exchange(mReport, {});
        mReport.mHeapKb = heap;
        return taken;
    }
}

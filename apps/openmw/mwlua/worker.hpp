#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>

#include <components/misc/framestats.hpp>

namespace OMW
{
    class FrameWatch;
}

namespace MWLua
{
    class LuaManager;

    class Worker
    {
    public:
        explicit Worker(LuaManager& manager, OMW::FrameWatch& watch);

        ~Worker();

        void allowUpdate(Misc::FrameClock::time_point statsEpoch, std::uint32_t frameNumber, Misc::FrameStats& stats);

        void finishUpdate(Misc::FrameClock::time_point statsEpoch, std::uint32_t frameNumber, Misc::FrameStats& stats);

        // Lets the Lua thread collect garbage until finishGc(), as it does by itself from the moment an update ends,
        // beside the picture being made. Without a Lua thread, collects for a moment here instead.
        void gc();

        // Stops garbage collection, waiting for the step in flight and for what the collector owes where the scripts
        // are far ahead of it. Must be called before the main thread touches the Lua state again.
        void finishGc();

        void join();

    private:
        struct UpdateRequest
        {
            Misc::FrameClock::time_point mStatsEpoch;
            std::uint32_t mFrameNumber;
            Misc::FrameStats* mStats;
        };

        void update(Misc::FrameClock::time_point statsEpoch, std::uint32_t frameNumber, Misc::FrameStats& stats);

        void run() noexcept;

        LuaManager& mManager;
        OMW::FrameWatch& mWatch;
        std::mutex mMutex;
        std::condition_variable mCV;
        std::optional<UpdateRequest> mUpdateRequest;
        bool mGcRequest = false;
        bool mGcInProgress = false;
        // Read by the collector between its steps, without the mutex.
        std::atomic<bool> mGcStop{ false };
        bool mJoinRequest = false;
        std::optional<std::thread> mThread;
    };
}

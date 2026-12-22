#include "worker.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>

#include <apps/openmw/framewatch.hpp>
#include <apps/openmw/profile.hpp>
#include <components/debug/debuglog.hpp>
#include <components/lua/collector.hpp>
#include <components/settings/values.hpp>

#include "luamanagerimp.hpp"

namespace MWLua
{
    namespace
    {
        using namespace std::chrono_literals;

        // The longest the collector runs in one go beside a frame, so a cycle spreads over frames where a frame-rate
        // limit leaves the thread idle for long.
        constexpr LuaUtil::Collector::Clock::duration sSliceMost = 6ms;

        // What a frame gives the collector where the scripts run on the main thread.
        constexpr LuaUtil::Collector::Clock::duration sSliceAlone = 1ms;
    }

    Worker::Worker(LuaManager& manager, OMW::FrameWatch& watch)
        : mManager(manager)
        , mWatch(watch)
    {
        if (Settings::lua().mLuaNumThreads > 0)
            mThread = std::thread([this] { run(); });
    }

    Worker::~Worker()
    {
        if (mThread && mThread->joinable())
        {
            Log(Debug::Error)
                << "Unexpected destruction of LuaWorker; likely there is an unhandled exception in the main thread.";
            join();
        }
    }

    void Worker::allowUpdate(
        Misc::FrameClock::time_point statsEpoch, std::uint32_t frameNumber, Misc::FrameStats& stats)
    {
        if (!mThread)
            return;
        {
            std::scoped_lock lk(mMutex);
            mUpdateRequest = UpdateRequest{ .mStatsEpoch = statsEpoch, .mFrameNumber = frameNumber, .mStats = &stats };
        }
        mCV.notify_one();
    }

    void Worker::finishUpdate(
        Misc::FrameClock::time_point statsEpoch, std::uint32_t frameNumber, Misc::FrameStats& stats)
    {
        if (mThread)
        {
            std::unique_lock<std::mutex> lk(mMutex);
            mCV.wait(lk, [&] { return !mUpdateRequest.has_value(); });
        }
        else
            update(statsEpoch, frameNumber, stats);
    }

    void Worker::gc()
    {
        if (!mThread)
        {
            LuaUtil::Collector& collector = mManager.getCollector();
            collector.slice(0ms, std::max(sSliceAlone, collector.owed()), mGcStop);
            return;
        }
        {
            std::scoped_lock lk(mMutex);
            mGcRequest = true;
        }
        mCV.notify_one();
    }

    void Worker::finishGc()
    {
        if (!mThread)
            return;
        mGcStop.store(true, std::memory_order_release);
        std::unique_lock<std::mutex> lk(mMutex);
        mGcRequest = false;
        mCV.wait(lk, [&] { return !mGcInProgress; });
        mGcStop.store(false, std::memory_order_release);
    }

    void Worker::join()
    {
        if (mThread)
        {
            {
                std::scoped_lock lk(mMutex);
                mJoinRequest = true;
            }
            mCV.notify_one();
            mThread->join();
        }
    }

    void Worker::update(Misc::FrameClock::time_point statsEpoch, std::uint32_t frameNumber, Misc::FrameStats& stats)
    {
        OMW::ScopedProfile<OMW::UserStatsType::Lua> profile(statsEpoch, frameNumber, stats);
        const OMW::WatchedPart part(mWatch, OMW::FramePart::LuaBeside);

        mManager.update();
    }

    void Worker::run() noexcept
    {
        while (true)
        {
            std::unique_lock<std::mutex> lk(mMutex);
            mCV.wait(lk, [&] { return mUpdateRequest.has_value() || mGcRequest || mJoinRequest; });
            if (mJoinRequest)
                break;

            if (!mUpdateRequest.has_value())
            {
                // One slice with the lock dropped, so finishGc() can ask it to stop while it runs. The mutex guards
                // only the flags.
                mGcRequest = false;
                mGcInProgress = true;
                lk.unlock();
                try
                {
                    LuaUtil::Collector& collector = mManager.getCollector();
                    collector.slice(collector.owed(), sSliceMost, mGcStop);
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Error) << "Failed to collect Lua's garbage: " << e.what();
                }
                lk.lock();
                mGcInProgress = false;
                lk.unlock();
                mCV.notify_one();
                continue;
            }

            try
            {
                update(mUpdateRequest->mStatsEpoch, mUpdateRequest->mFrameNumber, *mUpdateRequest->mStats);
            }
            catch (const std::exception& e)
            {
                Log(Debug::Error) << "Failed to update LuaManager: " << e.what();
            }

            mUpdateRequest.reset();
            // The main thread is still making the picture and leaves Lua alone until finishGc().
            mGcRequest = true;
            lk.unlock();
            mCV.notify_one();
        }
    }
}

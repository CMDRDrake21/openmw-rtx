#include "presentpacer.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <utility>

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_timer.h>

#include <components/crashcatcher/crashnote.hpp>
#include <components/debug/debuglog.hpp>
#include <components/rtxvulkan/device/device.hpp>
#include <components/rtxvulkan/device/result.hpp>
#include <components/rtxvulkan/device/timeline.hpp>
#include <components/rtxvulkan/device/validation.hpp>

#include "latency.hpp"

namespace Rtx
{
    PresentPacer::PresentPacer(const Device& device, Swapchain& swapchain, const Latency* const latency)
        : mDevice(device)
        , mSwapchain(swapchain)
        , mLatency(latency)
        , mThread([this, owner = std::this_thread::get_id()] {
            const AdoptedThread adopted(mDevice.getValidationLog(), owner);
            run();
        })
    {
        if (latency != nullptr && device.presentsApart())
            latency->notifyApart(device.getPresentQueue());
    }

    PresentPacer::~PresentPacer()
    {
        {
            const std::scoped_lock held(mMutex);
            mEnding = true;
        }
        mMoved.notify_all();
        mThread.join();
    }

    void PresentPacer::show(const Batch& batch)
    {
        {
            std::unique_lock held(mMutex);
            mMoved.wait(held, [&] { return mOnTheirWay.size() < sBacklog; });
            mOnTheirWay.push_back(batch);
        }
        mMoved.notify_all();
    }

    std::optional<Presented> PresentPacer::collect()
    {
        const std::scoped_lock held(mMutex);
        if (mFailure != nullptr)
            std::rethrow_exception(std::exchange(mFailure, nullptr));
        return std::exchange(mWorst, std::nullopt);
    }

    void PresentPacer::drain()
    {
        std::unique_lock held(mMutex);
        mMoved.wait(held, [&] { return mOnTheirWay.empty(); });
    }

    void PresentPacer::run()
    {
        const Crash::NoteScope noted("showing frames at their pace");

        // A frame late by a time slice is a frame shown unevenly, and the thread sleeps nearly all of its time.
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);

        std::unique_lock held(mMutex);
        while (true)
        {
            mMoved.wait(held, [&] { return mEnding || !mOnTheirWay.empty(); });
            if (mOnTheirWay.empty())
                return;

            const Batch batch = mOnTheirWay.front();
            held.unlock();
            Presented came = Presented::Shown;
            std::exception_ptr failure;
            try
            {
                came = present(batch);
            }
            catch (...)
            {
                failure = std::current_exception();
            }
            held.lock();

            mWorst = std::max(mWorst.value_or(came), came);
            if (failure != nullptr)
                mFailure = failure;
            mOnTheirWay.pop_front();
            mMoved.notify_all();
        }
    }

    void PresentPacer::awaitMoment(const GenerationPacing::Clock::time_point moment)
    {
        const GenerationPacing::Clock::duration left = moment - GenerationPacing::Clock::now();
        if (left > GenerationPacing::Clock::duration::zero())
            SDL_DelayPrecise(static_cast<Uint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(left).count()));
    }

    Presented PresentPacer::present(const Batch& batch)
    {
        Presented came = Presented::Shown;
        const auto showGenerated = [&](const Shown& generated) {
            came = std::max(came, mSwapchain.present(generated.mFinished, generated.mIndex, generated.mPresented, 0));
        };
        // Queued ahead of the device's finishing it, which its semaphore waits for: no moment is lost between.
        if (batch.mGeneratedCount > 0)
            showGenerated(batch.mGenerated.front());

        // **The host's own read of the clock's semaphore, past `Timeline`**, which is the device's thread's.
        const VkSemaphore timeline = mDevice.getTimeline().getHandle();
        const VkSemaphoreWaitInfo filled{
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
            .pNext = nullptr,
            .flags = 0,
            .semaphoreCount = 1,
            .pSemaphores = &timeline,
            .pValues = &batch.mFilled,
        };
        checkVk(mDevice, vkWaitSemaphores(mDevice.getHandle(), &filled, sPatience), "vkWaitSemaphores");

        const GenerationPacing::Clock::time_point finished = GenerationPacing::Clock::now();
        const GenerationPacing::Clock::duration apart = mPacing.finished(finished, batch.mGeneratedCount);
        // Each by the moment the device finished and not by the present before it, so a late one moves no other.
        for (std::uint32_t at = 1; at < batch.mGeneratedCount; ++at)
        {
            awaitMoment(finished + apart * at);
            showGenerated(batch.mGenerated[at]);
        }
        if (batch.mGeneratedCount > 0)
            awaitMoment(finished + apart * batch.mGeneratedCount);

        if (mLatency != nullptr && batch.mId != 0)
            mSwapchain.mark(*mLatency, VK_LATENCY_MARKER_OUT_OF_BAND_PRESENT_START_NV, batch.mId);
        came = std::max(
            came, mSwapchain.present(batch.mReal.mFinished, batch.mReal.mIndex, batch.mReal.mPresented, batch.mId));
        if (mLatency != nullptr && batch.mId != 0)
            mSwapchain.mark(*mLatency, VK_LATENCY_MARKER_OUT_OF_BAND_PRESENT_END_NV, batch.mId);

        if (const std::optional<ShownCount::Rates> rates
            = mCount.add(GenerationPacing::Clock::now(), batch.mGeneratedCount))
            Log(Debug::Info) << std::format(
                "Frame generation: {:.1f} real frames a second, {:.1f} shown", rates->mReal, rates->mShown);
        return came;
    }
}

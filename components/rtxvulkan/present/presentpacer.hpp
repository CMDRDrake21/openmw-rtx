#pragma once

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <mutex>
#include <optional>
#include <thread>

#include <volk.h>

#include "generationpacing.hpp"
#include "swapchain.hpp"

namespace Rtx
{
    class Device;
    class Latency;
    class PresentFence;

    /// The thread that shows a run's frames where some of them are generated: the first generated frame the moment the
    /// device has made it, and the rest, the real one last, evenly over the frame's step (`GenerationPacing`). **A
    /// thread of its own**, so the game draws the next frame while the last waits for its moment, and every present of
    /// the run goes through it, so none overtakes another.
    class PresentPacer
    {
    public:
        /// One swapchain image on its way to the screen.
        struct Shown
        {
            VkSemaphore mFinished = VK_NULL_HANDLE;
            std::uint32_t mIndex = 0;

            /// Null where the device offers no such fence.
            PresentFence* mPresented = nullptr;
        };

        struct Batch
        {
            /// Shown ahead of the real frame, in their order: the first `mGeneratedCount` of them.
            std::array<Shown, GenerationCount::sMost> mGenerated{};
            std::uint32_t mGeneratedCount = 0;
            Shown mReal;

            /// What the submit that fills every image signals on the device's timeline.
            std::uint64_t mFilled = 0;

            /// What the real frame's present carries (`Swapchain::passId`).
            std::uint64_t mId = 0;
        };

        /// @param latency told where the presents stand, or null. All three outlive this.
        PresentPacer(const Device& device, Swapchain& swapchain, const Latency* latency);

        /// Shows what it was handed, at once and unpaced, and ends.
        ~PresentPacer();

        PresentPacer(const PresentPacer&) = delete;
        PresentPacer& operator=(const PresentPacer&) = delete;

        /// Hands a batch over. Stands only where `sBacklog` are on their way already, which holds the game to the pace
        /// of the screen where the screen is the slower.
        void show(const Batch& batch);

        /// The worst a present came to since this was last asked, or nothing where none was made. Throws what the
        /// thread met, on the caller's.
        std::optional<Presented> collect();

        /// Stands until nothing is on its way: ahead of anything that takes the swapchain or its images apart.
        void drain();

    private:
        void run();
        Presented present(const Batch& batch);

        /// Stands until `moment`, or not at all where it has passed.
        static void awaitMoment(GenerationPacing::Clock::time_point moment);

        /// The batches on their way at the most: one waiting for its moment and one behind it.
        static constexpr std::size_t sBacklog = 2;

        const Device& mDevice;
        Swapchain& mSwapchain;
        const Latency* const mLatency;

        std::mutex mMutex;
        std::condition_variable mMoved;

        /// The thread's own.
        GenerationPacing mPacing;
        ShownCount mCount;

        /// The front is the one being shown, and leaves once it was.
        std::deque<Batch> mOnTheirWay;
        std::optional<Presented> mWorst;
        std::exception_ptr mFailure;
        bool mEnding = false;

        /// Last, so it starts on a whole object.
        std::thread mThread;
    };
}

#include "presenter.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <SDL3/SDL_video.h>
#include <osg/Vec2i>
#include <volk.h>

#include <components/crashcatcher/crashnote.hpp>
#include <components/debug/debuglog.hpp>
#include <components/misc/presentation.hpp>
#include <components/rtxvulkan/device/commands.hpp>
#include <components/rtxvulkan/device/device.hpp>
#include <components/rtxvulkan/device/memory/barriers.hpp>
#include <components/rtxvulkan/device/memory/image.hpp>
#include <components/rtxvulkan/device/memory/imageuse.hpp>
#include <components/rtxvulkan/device/result.hpp>

#include "presenttarget.hpp"

namespace Rtx
{
    namespace
    {
        /// The window's size in pixels, which is not the size it was asked for on a scaled display.
        VkExtent2D drawableSize(SDL_Window* window)
        {
            std::int32_t width = 0;
            std::int32_t height = 0;
            SDL_GetWindowSizeInPixels(window, &width, &height);
            return VkExtent2D{ static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height) };
        }
    }

    Presenter::Presenter(const Device& device, std::unique_ptr<Surface> surface, SDL_Window* window,
        const VerticalSync verticalSync, const ReflexMode reflex, const PresentsFrom caller,
        const std::uint32_t generated)
        : mDevice(device)
        , mWindow(window)
        , mAsked(drawableSize(window))
        , mSurface(std::move(surface))
        , mSwapchain(device, *mSurface, mAsked, verticalSync, caller, generated + 1)
        , mLatency(
              reflex != ReflexMode::Off && device.hasLowLatency() ? std::make_unique<Latency>(device, reflex) : nullptr)
    {
        if (reflex != ReflexMode::Off && mLatency == nullptr)
            Log(Debug::Warning) << "NVIDIA Reflex is off: the driver does not offer VK_NV_low_latency2";
        try
        {
            makeImageSync();
            adoptLatency();
            if (caller == PresentsFrom::Pacer)
                mPacer = std::make_unique<PresentPacer>(device, mSwapchain, mLatency.get());
        }
        catch (...)
        {
            // A constructor that throws gets no destructor. The swapchain and the surface go as
            // members do; what is left is the wait before the sync objects go.
            destroy();
            throw;
        }
    }

    Presenter::~Presenter()
    {
        destroy();
    }

    void Presenter::destroy()
    {
        // Through `tearDown`, because this runs from a destructor and from the `catch` that tidies
        // up after a constructor that failed, and throwing out of either is `std::terminate`.
        tearDown("the frames on their way to the screen were not shown", [&] { mPacer.reset(); });
        tearDown("the device would not finish before the presenter was taken apart", [&] { mDevice.waitIdle(); });

        // Before the swapchain and the surface, which go after this as members, in that order.
        releaseImageSync();
    }

    void Presenter::releaseImageSync()
    {
        // Waited before the semaphores they guard go. A present holds its wait semaphore until
        // the presentation engine is done, and only these say when that is: the device-idle the
        // caller owes proves the queue is empty and nothing more.
        for (SwapImage& image : mImages)
            if (image.mPresented.has_value())
                image.mPresented->settle(mDevice, "the presentation engine letting go of an image");

        // Given back to the pool, which is what lets the rebuild take a fresh set: one kept here
        // per resize or vsync change would be a few dozen sets over a window's life.
        mCommands = LentCommands();

        mAcquiring.clear();
        mImages.clear();
    }

    void Presenter::makeImageSync()
    {
        const std::uint32_t images = mSwapchain.getImageCount();

        // Made again rather than reused, because a slot can arrive here signalled with nothing
        // left to wait it: a suboptimal acquire hands back both an image and a signal, and it is the
        // present after it that reports the swapchain stale. Destroying the semaphore is what clears
        // that signal, and `releaseImageSync`, run before this, is where it happens.
        mAcquiring.resize(images);
        for (Acquisition& acquisition : mAcquiring)
            acquisition.mSemaphore = makeSemaphore(mDevice);
        mAcquisition = 0;

        // A blit stamp of nought, which the timeline has passed: no image has been blitted onto
        // yet.
        mCommands = mDevice.getPool().lend(images);
        mImages.resize(images);
        for (std::uint32_t index = 0; index < images; ++index)
        {
            SwapImage& image = mImages[index];
            image.mRendered = makeSemaphore(mDevice);
            image.mBlitOn = 0;
            if (mDevice.hasPresentFences())
                image.mPresented.emplace(mDevice);
        }
    }

    bool Presenter::wantsResize(const VkExtent2D extent)
    {
        // Whatever the extent: a lost surface is made again by the rebuild alone.
        if (mFit == Fit::Lost)
            return true;
        if (mFit == Fit::Matches && extent.width == mAsked.width && extent.height == mAsked.height)
            return false;

        switch (mSwapchain.getSurfaceState())
        {
            case SurfaceState::Shown:
                return true;
            case SurfaceState::Hidden:
                // A window that is not on screen is left alone. Its surface reports no extent, a
                // swapchain of none is invalid usage, and rebuilding once a frame against a surface
                // that will not take one is a rebuild a minimised game would pay for as long as it
                // stayed minimised. The staleness stands, so the window coming back rebuilds then.
                mFit = Fit::Stale;
                return false;
            case SurfaceState::Lost:
                surfaceLost();
                return true;
        }
        return true;
    }

    void Presenter::rebuild(const VkExtent2D extent)
    {
        const Crash::NoteScope noted("rebuilding the swapchain at {}x{}{}", extent.width, extent.height,
            mFit == Fit::Lost ? " on a surface made again" : "");
        if (extent.width != mAsked.width || extent.height != mAsked.height)
            mSuboptimal = Suboptimal::None;
        mAsked = extent;
        if (mFit == Fit::Lost)
            remakeSurface(extent);
        else
            remake(extent);
        // A surface lost again on the way stays lost; a stale one matches the swapchain made.
        if (mFit == Fit::Stale)
            mFit = Fit::Matches;
    }

    void Presenter::suboptimal()
    {
        // **One rebuild an extent, and then the image as it is.** A driver that answers suboptimal
        // after a fresh rebuild at the same extent — Mesa's X11 copy path — would rebuild on every
        // frame, draining the queue each time, for a picture it shows all the same.
        if (mSuboptimal == Suboptimal::None)
        {
            mSuboptimal = Suboptimal::Rebuilt;
            mFit = Fit::Stale;
            return;
        }
        if (mSuboptimal == Suboptimal::Rebuilt)
        {
            mSuboptimal = Suboptimal::Said;
            Log(Debug::Info) << "Swapchain: the surface answers suboptimal after a rebuild at " << mAsked.width << "x"
                             << mAsked.height << ", and is shown as it is";
        }
    }

    void Presenter::surfaceLost()
    {
        if (mRemade)
            deviceFailed("the window's surface was lost again before a frame was shown on the one made after it");
        mFit = Fit::Lost;
    }

    void Presenter::remakeSurface(const VkExtent2D extent)
    {
        // The swapchain goes before its surface, which must outlive it, and no old swapchain is
        // handed to the new one, which cannot cross surfaces.
        quieten();
        mDevice.waitIdle();
        releaseImageSync();
        mSwapchain.release();
        mSurface->remake();
        const std::optional<bool> presents
            = mSurface->supports(mDevice.getPhysicalDevice().getHandle(), mDevice.getQueueFamily());
        if (!presents.value_or(true))
            deviceFailed("the device's queue does not present to the window's surface made again");
        Log(Debug::Warning) << "The window's surface was lost and was made again";

        mFit = Fit::Matches;
        mRemade = true;
        if (!mSwapchain.renew(extent))
            surfaceLost();
        makeImageSync();
        adoptLatency();
    }

    void Presenter::remake(const VkExtent2D extent)
    {
        // The sync released between the idle and the recreate, because the present fences it waits
        // are the only word that the presentation engine is done with the old swapchain's images,
        // and destroying a swapchain with a present still reading one is invalid usage.
        quieten();
        mDevice.waitIdle();
        releaseImageSync();
        if (!mSwapchain.recreate(extent))
            surfaceLost();
        makeImageSync();
        adoptLatency();
    }

    void Presenter::adoptLatency()
    {
        if (mLatency != nullptr && mSwapchain.isMade())
            mSwapchain.adopt(*mLatency);
    }

    void Presenter::quieten()
    {
        if (mPacer == nullptr)
            return;
        mPacer->drain();
        // What they came to is said of the swapchain that goes.
        static_cast<void>(mPacer->collect());
    }

    void Presenter::collectPaced()
    {
        if (mPacer == nullptr)
            return;
        if (const std::optional<Presented> came = mPacer->collect())
            judge(*came);
    }

    void Presenter::awaitLatency()
    {
        if (mFit == Fit::Lost || !mSwapchain.isMade())
            return;
        if (mLatency == nullptr)
        {
            mSwapchain.awaitLatency();
            return;
        }

        if (mLatency->isPacing())
            mSwapchain.sleep(*mLatency);
        else
            mSwapchain.awaitLatency();
        mMarks.open(mSwapchain.getNextId(),
            [&](const VkLatencyMarkerNV marker, const std::uint64_t id) { mSwapchain.mark(*mLatency, marker, id); });
    }

    void Presenter::markDrawing()
    {
        if (mLatency != nullptr && mSwapchain.isMade())
            mMarks.draw([&](const VkLatencyMarkerNV marker, const std::uint64_t id) {
                mSwapchain.mark(*mLatency, marker, id);
            });
    }

    std::optional<Presenter::Taken> Presenter::take(const std::uint32_t images)
    {
        assert(images >= 1 && images <= sImagesMost && "a present of no image, or of more than one holds");
        collectPaced();

        const std::optional<TakenImage> first = takeImage();
        if (!first.has_value())
            return std::nullopt;

        Taken taken{ .mRecording = mDevice.getPool().begin(mCommands[first->mIndex]) };
        taken.mImages[taken.mCount++] = *first;
        while (taken.mCount < images)
        {
            const std::optional<TakenImage> next = takeImage();
            if (!next.has_value())
                break;
            taken.mImages[taken.mCount++] = *next;
        }
        return taken;
    }

    std::optional<Presenter::TakenImage> Presenter::takeImage()
    {
        if (mFit == Fit::Lost)
            return std::nullopt;

        // The window was hidden when the swapchain was last made, and the staleness carries the
        // rebuild to the frame it comes back on.
        if (!mSwapchain.isMade())
        {
            mFit = Fit::Stale;
            return std::nullopt;
        }

        const std::uint32_t slot = mAcquisition;
        Acquisition& acquisition = mAcquiring[slot];

        // A slot is free when its blit has run, and not when the call that queued it returned.
        // The blit waits the semaphore the acquire signalled, so until it runs both operations are
        // still pending on that semaphore and it may not be handed to another acquire.
        mDevice.waitFor(acquisition.mBlit, "the blit that last took this acquire semaphore");

        std::uint32_t index = 0;
        switch (mSwapchain.acquire(acquisition.mSemaphore.get(), index))
        {
            case Acquired::Image:
                break;
            case Acquired::Stale:
                mFit = Fit::Stale;
                return std::nullopt;
            case Acquired::NotYet:
                return std::nullopt;
            case Acquired::Lost:
                surfaceLost();
                return std::nullopt;
        }
        mAcquisition = (mAcquisition + 1) % static_cast<std::uint32_t>(mAcquiring.size());

        // This image may still be in the presentation engine's hands. Mailbox releases a frame
        // the moment a newer one replaces it, so an image can come back round before the present
        // that queued it has consumed its semaphore — the case a count of frames in flight does not
        // cover, because it counts frames rather than images.
        SwapImage& image = mImages[index];
        mDevice.waitFor(image.mBlitOn, "the blit that last wrote this image");

        // And the present itself, which is a different moment: the blit's value says the queue has
        // run the copy, and this says the compositor has let go of what it copied into. Without it
        // the semaphore below is signalled again while a present still waits on it.
        if (image.mPresented.has_value())
            image.mPresented->settle(mDevice, "the presentation engine letting go of this image");

        return TakenImage{ .mIndex = index, .mAcquisition = slot };
    }

    void Presenter::blitOnto(const VkCommandBuffer commands, const std::uint32_t index, const Image& source) const
    {
        const VkExtent2D extent = mSwapchain.getExtent();
        const osg::Vec2i frameSize(
            static_cast<std::int32_t>(source.getWidth()), static_cast<std::int32_t>(source.getHeight()));
        const Misc::Presentation presentation = Misc::present(
            frameSize, osg::Vec2i(static_cast<std::int32_t>(extent.width), static_cast<std::int32_t>(extent.height)));
        const osg::Vec2i& origin = presentation.mShownOrigin;
        const osg::Vec2i& shown = presentation.mShownSize;

        // **Black beside a frame whose aspect is not the window's.** No clear where the frame covers
        // the whole image, because the blit writes every pixel of it.
        const bool letterboxed = shown != presentation.mDrawable;
        const VkImage presented = mSwapchain.getImage(index);
        const ImageUse firstWrite = letterboxed ? Use::sClearWrite : Use::sBlitWrite;
        // The source scope names the stage the acquire semaphore is waited at: a first scope of
        // `NONE` chains to no wait and the transition could run before the image is ours. Every
        // transfer stage, because the first write is the clear or the blit.
        Barriers taken(commands);
        taken.add(imageBarrier(presented, 0, 1,
            ImageUse{ VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0 }, firstWrite));
        taken.flush();

        if (letterboxed)
        {
            const VkClearColorValue black{};
            const VkImageSubresourceRange whole{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            vkCmdClearColorImage(commands, presented, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &whole);

            Barriers cleared(commands);
            cleared.add(imageBarrier(presented, 0, 1, Use::sClearWrite, Use::sBlitWrite));
            cleared.flush();
        }

        const VkImageBlit region{
            .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .srcOffsets = { {}, { frameSize.x(), frameSize.y(), 1 } },
            .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .dstOffsets = { { origin.x(), origin.y(), 0 }, { origin.x() + shown.x(), origin.y() + shown.y(), 1 } },
        };
        // Nearest where the frame is shown pixel for pixel, which copies it exactly; linear where it
        // is scaled, which a nearest scale turns into uneven rows and columns.
        const VkFilter filter = shown == frameSize ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        vkCmdBlitImage(commands, source.getHandle(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, presented,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, filter);

        Barriers handed(commands);
        handed.add(imageBarrier(presented, 0, 1, Use::sBlitWrite, Use::sPresent));
        handed.flush();
    }

    double Presenter::getRefreshRate()
    {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        if (mRefreshAsked.has_value() && now - *mRefreshAsked < std::chrono::seconds(1))
            return mRefreshRate;

        mRefreshAsked = now;
        const SDL_DisplayMode* const mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(mWindow));
        mRefreshRate = mode != nullptr ? static_cast<double>(mode->refresh_rate) : 0.0;
        return mRefreshRate;
    }

    void Presenter::hand(Taken held, const Image& frame, const ImageUse& frameAt, const std::span<const Image> ahead)
    {
        // The images go to the screen in the order they were taken, so the real frame's is the last.
        const std::span<const TakenImage> images = std::span(held.mImages).first(held.mCount);
        const std::span<const TakenImage> before = images.first(images.size() - 1);
        const TakenImage& real = images.back();
        Recording& recording = held.mRecording;
        const VkCommandBuffer commands = recording.get();

        // The frame's own transition, where it is not already where the blit reads it.
        if (frameAt != Use::sBlitRead)
        {
            Barriers taken(commands);
            frame.addTransition(taken, frameAt, Use::sBlitRead);
            taken.flush();
        }

        for (std::size_t at = 0; at < before.size(); ++at)
            blitOnto(commands, before[at].mIndex, at < ahead.size() ? ahead[at] : frame);
        blitOnto(commands, real.mIndex, frame);

        // Back where the next frame's passes expect to find it.
        Barriers handed(commands);
        frame.addTransition(handed, Use::sBlitRead, PresentTarget::sResting);
        handed.flush();

        // The pool's submit, so it signals the timeline and carries what was deferred ahead of the
        // blit — and waits each acquire and signals each present beside that.
        const auto semaphoreOf = [](const VkSemaphore semaphore, const VkPipelineStageFlags2 stage) {
            return VkSemaphoreSubmitInfo{
                .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
                .pNext = nullptr,
                .semaphore = semaphore,
                .value = 0,
                .stageMask = stage,
                .deviceIndex = 0,
            };
        };
        std::array<VkSemaphoreSubmitInfo, sImagesMost> waits{};
        std::array<VkSemaphoreSubmitInfo, sImagesMost> signals{};
        std::size_t carried = 0;
        for (const TakenImage& image : images)
        {
            waits[carried]
                = semaphoreOf(mAcquiring[image.mAcquisition].mSemaphore.get(), VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT);
            signals[carried] = semaphoreOf(mImages[image.mIndex].mRendered.get(), VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
            ++carried;
        }
        const std::uint64_t blitted
            = std::move(recording).submit(std::span(waits).first(carried), std::span(signals).first(carried));

        const auto handOver = [&](const TakenImage& image) {
            mAcquiring[image.mAcquisition].mBlit = blitted;
            SwapImage& written = mImages[image.mIndex];
            written.mBlitOn = blitted;
            return PresentPacer::Shown{ .mFinished = written.mRendered.get(),
                .mIndex = image.mIndex,
                .mPresented = written.mPresented.has_value() ? &*written.mPresented : nullptr };
        };

        const auto mark
            = [&](const VkLatencyMarkerNV marker, const std::uint64_t id) { mSwapchain.mark(*mLatency, marker, id); };
        const std::uint64_t id = mSwapchain.passId(mLatency != nullptr ? mMarks.present(mark) : 0);

        PresentPacer::Batch batch{ .mReal = {}, .mFilled = blitted, .mId = id };
        for (const TakenImage& image : before)
            batch.mGenerated[batch.mGeneratedCount++] = handOver(image);
        batch.mReal = handOver(real);
        if (mPacer != nullptr)
            mPacer->show(batch);
        else
            judge(mSwapchain.present(batch.mReal.mFinished, batch.mReal.mIndex, batch.mReal.mPresented, id));

        if (mLatency != nullptr)
            mMarks.presented(mark);
    }

    void Presenter::judge(const Presented came)
    {
        switch (came)
        {
            case Presented::Shown:
                mRemade = false;
                break;
            case Presented::Suboptimal:
                mRemade = false;
                suboptimal();
                break;
            case Presented::Stale:
                mFit = Fit::Stale;
                break;
            case Presented::Lost:
                surfaceLost();
                break;
        }
    }
}

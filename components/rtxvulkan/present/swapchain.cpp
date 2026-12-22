#include "swapchain.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <components/crashcatcher/crash.hpp>
#include <components/crashcatcher/crashnote.hpp>
#include <components/debug/debuglog.hpp>
#include <components/platform/process.hpp>
#include <components/rtx/common/error.hpp>
#include <components/rtxvulkan/device/device.hpp>
#include <components/rtxvulkan/device/result.hpp>

#include "latency.hpp"
#include "presentfence.hpp"
#include "surface.hpp"

namespace Rtx
{
    namespace
    {
        /// How long a wait on the presentation engine stands before the frame goes on without it:
        /// an image to acquire, or a present to land. A tenth of a second, six refreshes at sixty,
        /// and not the lost device's `sPatience`: an engine that withholds images from a window it
        /// shows is normal (`Acquired::NotYet`), and ten seconds a frame would be a frozen game.
        constexpr std::uint64_t sPresentPatienceNs = 100'000'000;

        /// How long an acquire waits between two asks where another thread presents, and so needs the swapchain between
        /// them: a fraction of the shortest frame worth showing.
        constexpr std::chrono::microseconds sAcquireAskedEvery{ 250 };

        /// The images a swapchain holds past the least the surface takes, two: one to draw into while the rest are
        /// shown or wait, and where a pacer shows `shown` a frame, those of the frame drawn and of the two on their
        /// way.
        std::uint32_t spareImagesFor(const PresentsFrom caller, const std::uint32_t shown)
        {
            return caller == PresentsFrom::Pacer ? 3 * shown - 2 : 1;
        }

        bool hasNoExtent(const VkExtent2D extent)
        {
            return extent.width == 0 || extent.height == 0;
        }

        /// What the surface will accept, in the order the caller would rather have. FIFO is the
        /// only mode a surface must support, so it ends every list here and nothing below has to
        /// answer for a driver that offers little else.
        VkPresentModeKHR chooseFrom(
            const std::span<const VkPresentModeKHR> modes, std::initializer_list<VkPresentModeKHR> wanted)
        {
            for (const VkPresentModeKHR mode : wanted)
                if (std::find(modes.begin(), modes.end(), mode) != modes.end())
                    return mode;

            return VK_PRESENT_MODE_FIFO_KHR;
        }

        /// A surface format as the log says it: the two this renderer asks for by name, and any
        /// other by its numbers.
        std::string describeFormat(const VkSurfaceFormatKHR format)
        {
            const std::string space = format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
                ? std::string("sRGB")
                : "colour space " + std::to_string(static_cast<std::int32_t>(format.colorSpace));
            switch (format.format)
            {
                case VK_FORMAT_B8G8R8A8_UNORM:
                    return "B8G8R8A8_UNORM in " + space;
                case VK_FORMAT_R8G8B8A8_UNORM:
                    return "R8G8B8A8_UNORM in " + space;
                default:
                    return "format " + std::to_string(static_cast<std::int32_t>(format.format)) + " in " + space;
            }
        }

        std::string_view nameOf(VkPresentModeKHR mode)
        {
            switch (mode)
            {
                case VK_PRESENT_MODE_MAILBOX_KHR:
                    return "mailbox";
                case VK_PRESENT_MODE_IMMEDIATE_KHR:
                    return "immediate";
                case VK_PRESENT_MODE_FIFO_RELAXED_KHR:
                    return "fifo relaxed";
                default:
                    return "fifo";
            }
        }
    }

    VkSurfaceFormatKHR chooseSurfaceFormat(const std::span<const VkSurfaceFormatKHR> formats)
    {
        if (formats.empty())
            throw Unsupported("the surface offers no formats");

        // A plain unsigned-normalised format, because an sRGB target would encode an image `TonePass`
        // has already encoded. In the sRGB colour space, the one the curve encodes for: the same
        // format is offered again in HDR10's or a linear one, which would show it as something else.
        for (const VkSurfaceFormatKHR& format : formats)
            if ((format.format == VK_FORMAT_B8G8R8A8_UNORM || format.format == VK_FORMAT_R8G8B8A8_UNORM)
                && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                return format;

        Log(Debug::Warning) << "This surface offers no unsigned-normalised format in sRGB, so the blit that "
                               "fills it will encode an image that is already display-referred.";
        return formats.front();
    }

    VkPresentModeKHR presentModeFor(const std::span<const VkPresentModeKHR> modes, const VerticalSync mode)
    {
        switch (mode)
        {
            case VerticalSync::Off:
                return chooseFrom(modes, { VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR });
            case VerticalSync::Adaptive:
                return chooseFrom(modes, { VK_PRESENT_MODE_FIFO_RELAXED_KHR });
            case VerticalSync::On:
                break;
        }

        return VK_PRESENT_MODE_FIFO_KHR;
    }

    Swapchain::Swapchain(const Device& device, const Surface& surface, VkExtent2D extent,
        const VerticalSync verticalSync, const PresentsFrom caller, const std::uint32_t shownAFrame)
        : mDevice(device)
        , mSurface(surface)
        , mVerticalSync(verticalSync)
        , mCaller(caller)
        , mShownAFrame(shownAFrame)
    {
        const VkPhysicalDevice physical = device.getPhysicalDevice().getHandle();
        const std::optional<bool> presents = surface.supports(physical, device.getQueueFamily());
        Crash::contract(presents.value_or(true),
            "a device chosen for a queue that does not present to its window (`PhysicalDevice::select`)");

        if (!presents.has_value() || !choose() || !create(extent, "the first"))
            throw DeviceError("the window's surface was lost as its first swapchain was made");
    }

    bool Swapchain::create(VkExtent2D extent, const std::string_view why)
    {
        const Crash::NoteScope noted("making the swapchain at {}x{}", extent.width, extent.height);
        const std::optional<VkSurfaceCapabilitiesKHR> asked
            = mSurface.getCapabilities(mDevice.getPhysicalDevice().getHandle());
        if (!asked.has_value())
            return false;
        const VkSurfaceCapabilitiesKHR& capabilities = *asked;

        // A compositor that has already decided the size says so here; otherwise the window's size
        // is the request, clamped to what the surface will accept.
        if (capabilities.currentExtent.width != UINT32_MAX)
            mExtent = capabilities.currentExtent;
        else
            mExtent = VkExtent2D{
                std::clamp(extent.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width),
                std::clamp(extent.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height),
            };

        if (hasNoExtent(mExtent))
        {
            mExtent = VkExtent2D{};
            return true;
        }

        std::uint32_t images = capabilities.minImageCount + spareImagesFor(mCaller, mShownAFrame);
        if (capabilities.maxImageCount > 0)
            images = std::min(images, capabilities.maxImageCount);

        // What the surface will take, asked rather than assumed. The frame reaches the screen
        // as a blit, so a surface that will not be a transfer destination cannot be presented to at
        // all — and this renderer has no second way of filling one.
        if ((capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) == 0)
            throw Unsupported("this surface will not take a transfer, and the frame reaches it as a blit");

        // Opaque, and refused rather than substituted: the other modes blend a frame whose alpha
        // this renderer never set against whatever stands behind the window.
        if ((capabilities.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) == 0)
            throw Unsupported("this surface offers no opaque composite alpha, and the frame carries no alpha to blend");

        // Told as the swapchain is made: Reflex is asked of no other (`Latency::adopt`).
        const VkSwapchainLatencyCreateInfoNV latency{
            .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV,
            .pNext = nullptr,
            .latencyModeEnable = VK_TRUE,
        };

        // Filled on the frame's queue and shown through another family's: both name it, and neither hands it over.
        const std::array families{ mDevice.getQueueFamily(), mDevice.getPresentFamily() };
        const bool shared = families[0] != families[1];

        const VkSwapchainCreateInfoKHR create{
            .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
            .pNext = mDevice.hasLowLatency() ? &latency : nullptr,
            .flags = 0,
            .surface = mSurface.getHandle(),
            .minImageCount = images,
            .imageFormat = mFormat.format,
            .imageColorSpace = mFormat.colorSpace,
            .imageExtent = mExtent,
            .imageArrayLayers = 1,
            .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            .imageSharingMode = shared ? VK_SHARING_MODE_CONCURRENT : VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = shared ? static_cast<std::uint32_t>(families.size()) : 0u,
            .pQueueFamilyIndices = shared ? families.data() : nullptr,
            .preTransform = capabilities.currentTransform,
            .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
            .presentMode = mPresentMode,
            .clipped = VK_TRUE,
            .oldSwapchain = VK_NULL_HANDLE,
        };
        VkSwapchainKHR made = VK_NULL_HANDLE;
        const VkResult result = vkCreateSwapchainKHR(mDevice.getHandle(), &create, nullptr, &made);
        if (result == VK_ERROR_SURFACE_LOST_KHR)
            return false;
        // A session with no desktop is the cause, not the format the driver names: an AMD driver answers
        // `VK_ERROR_FORMAT_NOT_SUPPORTED` there, for any format and any size.
        if (result != VK_SUCCESS && !Platform::Process::showsADesktop())
            throw Unsupported(
                std::format("vkCreateSwapchainKHR answered {}: this process's session shows no "
                            "desktop to present to, as a service's does, an SSH server's among "
                            "them; start it in the signed-in user's session",
                    resultName(result)));
        checkVk(mDevice, result, "vkCreateSwapchainKHR");
        mHandle = Immediate<VkSwapchainKHR, vkDestroySwapchainKHR>(mDevice.getHandle(), made);
        mIds = PresentIds();

        mImages = enumerateVk<VkImage>(mDevice, "vkGetSwapchainImagesKHR", [&](std::uint32_t* count, VkImage* into) {
            return vkGetSwapchainImagesKHR(mDevice.getHandle(), mHandle.get(), count, into);
        });

        // **A line a swapchain**, so a log that ends in a present names the one it was made on.
        Log(Debug::Info) << std::format("Swapchain, {}: {}x{}, {} images, {}, {}, present fences {}, present wait {}",
            why, mExtent.width, mExtent.height, mImages.size(), describeFormat(mFormat), nameOf(mPresentMode),
            mDevice.hasPresentFences() ? "on" : "off", mDevice.hasPresentWait() ? "on" : "off");
        return true;
    }

    bool Swapchain::choose()
    {
        const VkPhysicalDevice physical = mDevice.getPhysicalDevice().getHandle();
        const std::optional<std::vector<VkSurfaceFormatKHR>> formats = mSurface.getFormats(physical);
        std::optional<std::vector<VkPresentModeKHR>> modes = mSurface.getPresentModes(physical);
        if (!formats.has_value() || !modes.has_value())
            return false;
        mFormat = chooseSurfaceFormat(*formats);
        mPresentModes = std::move(*modes);
        mPresentMode = presentModeFor(mPresentModes, mVerticalSync);
        return true;
    }

    void Swapchain::release()
    {
        mHandle.reset();
        mImages.clear();
        mIds = PresentIds();
    }

    bool Swapchain::recreate(VkExtent2D extent)
    {
        release();
        return create(extent, "made again");
    }

    bool Swapchain::renew(VkExtent2D extent)
    {
        assert(!isMade() && "a swapchain renewed before the old one was let go");
        return choose() && create(extent, "on a surface made again");
    }

    bool Swapchain::setVerticalSync(VerticalSync mode)
    {
        if (mode == mVerticalSync)
            return false;

        mVerticalSync = mode;

        // What the surface offers decides, so two settings can mean one mode. A driver with no
        // relaxed FIFO answers `Adaptive` with plain FIFO, and rebuilding the swapchain to arrive at
        // the mode it already had is a stall for nothing.
        const VkPresentModeKHR wanted = presentModeFor(mPresentModes, mVerticalSync);
        if (wanted == mPresentMode)
            return false;

        mPresentMode = wanted;
        Log(Debug::Info) << "Swapchain: presenting " << nameOf(mPresentMode);

        return true;
    }

    Acquired Swapchain::acquire(VkSemaphore ready, std::uint32_t& index)
    {
        assert(isMade() && "an image asked of a swapchain a hidden surface left unmade");

        // Bounded, and the bound is no image this frame rather than a failure: a compositor that
        // stops handing images back is indistinguishable from one that is merely slow, and both
        // `VK_TIMEOUT` and `VK_NOT_READY` are success codes of an acquire.
        const auto ask = [&](const std::uint64_t patience) {
            const std::scoped_lock held(mHeld);
            return vkAcquireNextImageKHR(mDevice.getHandle(), mHandle.get(), patience, ready, VK_NULL_HANDLE, &index);
        };

        // **Asked over and over where another thread presents**: the image waited for comes back only once that
        // thread was let at the swapchain.
        VkResult result = ask(mCaller == PresentsFrom::Caller ? sPresentPatienceNs : 0);
        if (mCaller == PresentsFrom::Pacer)
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::nanoseconds(sPresentPatienceNs);
            while ((result == VK_NOT_READY || result == VK_TIMEOUT) && std::chrono::steady_clock::now() < until)
            {
                std::this_thread::sleep_for(sAcquireAskedEvery);
                result = ask(0);
            }
        }

        switch (result)
        {
            case VK_SUCCESS:
            // Suboptimal still produces a usable image; taking it and rebuilding after the present
            // keeps the semaphore that was just signalled from being left dangling.
            case VK_SUBOPTIMAL_KHR:
                return Acquired::Image;
            case VK_ERROR_OUT_OF_DATE_KHR:
                return Acquired::Stale;
            case VK_TIMEOUT:
            case VK_NOT_READY:
                return Acquired::NotYet;
            case VK_ERROR_SURFACE_LOST_KHR:
                return Acquired::Lost;
            default:
                checkVk(mDevice, result, "vkAcquireNextImageKHR");
                return Acquired::Image;
        }
    }

    Presented Swapchain::present(
        const VkSemaphore finished, const std::uint32_t index, PresentFence* const presented, const std::uint64_t id)
    {
        const VkFence fence = presented != nullptr ? presented->arm(mDevice) : VK_NULL_HANDLE;
        const VkSwapchainPresentFenceInfoKHR signalled{
            .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR,
            .pNext = nullptr,
            .swapchainCount = 1,
            .pFences = &fence,
        };

        const VkPresentIdKHR identified{
            .sType = VK_STRUCTURE_TYPE_PRESENT_ID_KHR,
            .pNext = presented != nullptr ? &signalled : nullptr,
            .swapchainCount = 1,
            .pPresentIds = &id,
        };

        const VkSwapchainKHR presenting = mHandle.get();
        const VkPresentInfoKHR present{
            .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
            .pNext = id != 0 && mDevice.hasPresentIds() ? static_cast<const void*>(&identified) : identified.pNext,
            .waitSemaphoreCount = 1,
            .pWaitSemaphores = &finished,
            .swapchainCount = 1,
            .pSwapchains = &presenting,
            .pImageIndices = &index,
            .pResults = nullptr,
        };

        const VkResult result = [&] {
            const std::scoped_lock swapchain(mHeld);
            const std::unique_lock<std::mutex> queue = mDevice.holdPresentQueue();
            const VkResult answered = vkQueuePresentKHR(mDevice.getPresentQueue(), &present);
            // Under the same hold, so whoever acquires the image next finds the fence told.
            if (presented != nullptr)
                presented->answered(answered);
            return answered;
        }();
        if (mCaller == PresentsFrom::Caller && (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR))
            mIds.queued();
        if (result == VK_SUBOPTIMAL_KHR)
            return Presented::Suboptimal;
        if (result == VK_ERROR_OUT_OF_DATE_KHR)
            return Presented::Stale;
        if (result == VK_ERROR_SURFACE_LOST_KHR)
            return Presented::Lost;

        checkVk(mDevice, result, "vkQueuePresentKHR");
        return Presented::Shown;
    }

    void Swapchain::mark(const Latency& latency, const VkLatencyMarkerNV marker, const std::uint64_t id) const
    {
        const std::scoped_lock held(mHeld);
        latency.mark(mHandle.get(), marker, id);
    }

    void Swapchain::adopt(Latency& latency) const
    {
        const std::scoped_lock held(mHeld);
        latency.adopt(mHandle.get());
    }

    void Swapchain::sleep(Latency& latency) const
    {
        // Not held: the sleep reads the driver's own count of the swapchain's frames, and a present may land meanwhile.
        latency.sleep(mHandle.get());
    }

    void Swapchain::awaitLatency()
    {
        const bool refreshed
            = mPresentMode == VK_PRESENT_MODE_FIFO_KHR || mPresentMode == VK_PRESENT_MODE_FIFO_RELAXED_KHR;
        if (!mDevice.hasPresentWait() || !refreshed || !isMade())
            return;

        const std::optional<std::uint64_t> awaited = mIds.takeAwaited();
        if (!awaited.has_value())
            return;

        // A swapchain the surface outgrew or lost is the next present's to report, which the
        // presenter rebuilds from; a wait that ran out lets the frame go on.
        const VkResult result = vkWaitForPresentKHR(mDevice.getHandle(), mHandle.get(), *awaited, sPresentPatienceNs);
        if (result == VK_SUCCESS || result == VK_TIMEOUT || result == VK_SUBOPTIMAL_KHR
            || result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_SURFACE_LOST_KHR)
            return;
        checkVk(mDevice, result, "vkWaitForPresentKHR");
    }

    SurfaceState Swapchain::getSurfaceState() const
    {
        const std::optional<VkSurfaceCapabilitiesKHR> capabilities
            = mSurface.getCapabilities(mDevice.getPhysicalDevice().getHandle());
        if (!capabilities.has_value())
            return SurfaceState::Lost;
        return hasNoExtent(capabilities->currentExtent) ? SurfaceState::Hidden : SurfaceState::Shown;
    }
}

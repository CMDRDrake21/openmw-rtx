#include "latency.hpp"

#include <cassert>
#include <format>

#include <components/debug/debuglog.hpp>
#include <components/rtxvulkan/device/device.hpp>
#include <components/rtxvulkan/device/result.hpp>
#include <components/rtxvulkan/device/timeline.hpp>

namespace Rtx
{
    namespace
    {
        /// How long a frame stands for the driver at the most: longer than any frame worth pacing, and short enough
        /// that a driver that never answers is a stutter and not a frozen game.
        constexpr std::uint64_t sLongestSleepNs = 100'000'000;

        /// The sleeps in a row that may run out before the driver is asked no more.
        constexpr std::uint32_t sOversleptMost = 5;
    }

    Latency::Latency(const Device& device, const ReflexMode mode)
        : mDevice(device)
        , mMode(mode)
        , mAwake(makeTimelineSemaphore(device, "reflex sleep"))
    {
        assert(device.hasLowLatency() && "Reflex on a device that does not offer it");
        assert(mode != ReflexMode::Off && "Reflex made to be off");
    }

    void Latency::giveUp(const char* const why)
    {
        mPacing = false;
        Log(Debug::Warning) << "NVIDIA Reflex is off for this swapchain: " << why;
    }

    void Latency::adopt(const VkSwapchainKHR swapchain)
    {
        const VkLatencySleepModeInfoNV asked{
            .sType = VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV,
            .pNext = nullptr,
            .lowLatencyMode = VK_TRUE,
            .lowLatencyBoost = mMode == ReflexMode::Boost ? VK_TRUE : VK_FALSE,
            .minimumIntervalUs = 0,
        };
        mOverslept = 0;
        const VkResult result = vkSetLatencySleepModeNV(mDevice.getHandle(), swapchain, &asked);
        if (result != VK_SUCCESS)
        {
            giveUp(std::format("the driver answered {}", resultName(result)).c_str());
            return;
        }
        mPacing = true;
        Log(Debug::Info) << "NVIDIA Reflex: " << sReflexNames.name(mMode);
    }

    void Latency::sleep(const VkSwapchainKHR swapchain)
    {
        if (!mPacing)
            return;

        const VkSemaphore awake = mAwake.get();
        const VkLatencySleepInfoNV until{
            .sType = VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV,
            .pNext = nullptr,
            .signalSemaphore = awake,
            .value = ++mSleeps,
        };
        if (const VkResult asked = vkLatencySleepNV(mDevice.getHandle(), swapchain, &until); asked != VK_SUCCESS)
        {
            giveUp(std::format("a sleep answered {}", resultName(asked)).c_str());
            return;
        }

        const VkSemaphoreWaitInfo wait{
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
            .pNext = nullptr,
            .flags = 0,
            .semaphoreCount = 1,
            .pSemaphores = &awake,
            .pValues = &until.value,
        };
        const VkResult woke = vkWaitSemaphores(mDevice.getHandle(), &wait, sLongestSleepNs);
        if (woke == VK_TIMEOUT)
        {
            if (++mOverslept >= sOversleptMost)
                giveUp("the driver never ended its sleeps");
            return;
        }
        mOverslept = 0;
        checkVk(mDevice, woke, "vkWaitSemaphores");
    }

    void Latency::mark(const VkSwapchainKHR swapchain, const VkLatencyMarkerNV marker, const std::uint64_t id) const
    {
        const VkSetLatencyMarkerInfoNV at{
            .sType = VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV,
            .pNext = nullptr,
            .presentID = id,
            .marker = marker,
        };
        vkSetLatencyMarkerNV(mDevice.getHandle(), swapchain, &at);
    }

    void Latency::notifyApart(const VkQueue queue) const
    {
        const VkOutOfBandQueueTypeInfoNV apart{
            .sType = VK_STRUCTURE_TYPE_OUT_OF_BAND_QUEUE_TYPE_INFO_NV,
            .pNext = nullptr,
            .queueType = VK_OUT_OF_BAND_QUEUE_TYPE_PRESENT_NV,
        };
        vkQueueNotifyOutOfBandNV(queue, &apart);
    }
}

#pragma once

#include <cstdint>

#include <volk.h>

#include <components/rtx/frame/reflex.hpp>
#include <components/rtxvulkan/device/owned.hpp>

namespace Rtx
{
    class Device;

    /// NVIDIA Reflex on one device, through `VK_NV_low_latency2` and with none of NVIDIA's code: the driver is told
    /// where each frame stands (`LatencyMarks`) and says when the next may read its input. Made only on a device that
    /// has it (`Device::hasLowLatency`).
    ///
    /// **It never holds the game up**: a driver that refuses, or lets a sleep run out over and over, is asked no more,
    /// said once in the log.
    class Latency
    {
    public:
        Latency(const Device& device, ReflexMode mode);

        /// Asks for the mode on a swapchain just made, which starts with none.
        void adopt(VkSwapchainKHR swapchain);

        /// Stands until the driver says the frame about to begin should read its input.
        void sleep(VkSwapchainKHR swapchain);

        /// From any thread, the swapchain held by the caller where Vulkan asks it.
        void mark(VkSwapchainKHR swapchain, VkLatencyMarkerNV marker, std::uint64_t id) const;

        /// Says of `queue` that its presents stand beside the frame's own work and time nothing of it.
        void notifyApart(VkQueue queue) const;

        /// Whether the driver paces frames still, so nothing else needs to.
        bool isPacing() const { return mPacing; }

    private:
        void giveUp(const char* why);

        const Device& mDevice;
        ReflexMode mMode;

        /// What the driver signals as a sleep ends, the next value each. Immediate, because no submit names it: the
        /// host alone waits it, and the presenter waits the device idle before this goes.
        Immediate<VkSemaphore, vkDestroySemaphore> mAwake;
        std::uint64_t mSleeps = 0;

        std::uint32_t mOverslept = 0;
        bool mPacing = false;
    };
}

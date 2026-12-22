#include <array>
#include <cstdint>
#include <optional>

#include <gtest/gtest.h>

#include <vulkan/vulkan_core.h>

#include <components/rtxvulkan/device/device.hpp>

namespace Rtx
{
    namespace
    {
        VkQueueFamilyProperties family(const VkQueueFlags flags, const std::uint32_t count)
        {
            return VkQueueFamilyProperties{
                .queueFlags = flags, .queueCount = count, .timestampValidBits = 64, .minImageTransferGranularity = {}
            };
        }

        /// **A present stands on a queue the frame's work never does**: a compute family that presents, which NVIDIA's
        /// cards have beside the graphics one; a second queue of the frame's own where none does; and none on a card
        /// with one queue in all, where the caller shows no generated frame.
        TEST(RtxPresentQueueTest, aPresentGoesBesideTheFramesWorkOrNowhere)
        {
            constexpr VkQueueFlags sEverything = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT;
            constexpr VkQueueFlags sComputes = VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT;
            const std::array nvidia{ family(sEverything, 16), family(VK_QUEUE_TRANSFER_BIT, 2), family(sComputes, 8) };
            const auto every = [](std::uint32_t) { return true; };
            const auto graphicsAlone = [](const std::uint32_t at) { return at == 0; };

            EXPECT_EQ(presentQueueAmong(nvidia, 0, every), (QueueAt{ .mFamily = 2, .mIndex = 0 }));
            EXPECT_EQ(presentQueueAmong(nvidia, 0, graphicsAlone), (QueueAt{ .mFamily = 0, .mIndex = 1 }));

            const std::array lone{ family(sEverything, 1) };
            EXPECT_EQ(presentQueueAmong(lone, 0, every), std::nullopt);
        }
    }
}

#include <cstdint>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <vulkan/vulkan_core.h>

#include <components/rtxvulkan/present/latencymarks.hpp>

namespace Rtx
{
    namespace
    {
        using Mark = std::pair<VkLatencyMarkerNV, std::uint64_t>;

        struct RtxLatencyMarksTest : ::testing::Test
        {
            auto into()
            {
                return
                    [this](const VkLatencyMarkerNV marker, const std::uint64_t id) { mMade.emplace_back(marker, id); };
            }

            static std::vector<Mark> whole(const std::uint64_t id)
            {
                return {
                    { VK_LATENCY_MARKER_SIMULATION_START_NV, id },
                    { VK_LATENCY_MARKER_INPUT_SAMPLE_NV, id },
                    { VK_LATENCY_MARKER_SIMULATION_END_NV, id },
                    { VK_LATENCY_MARKER_RENDERSUBMIT_START_NV, id },
                    { VK_LATENCY_MARKER_RENDERSUBMIT_END_NV, id },
                    { VK_LATENCY_MARKER_PRESENT_START_NV, id },
                    { VK_LATENCY_MARKER_PRESENT_END_NV, id },
                };
            }

            LatencyMarks mMarks;
            std::vector<Mark> mMade;
        };

        /// **Every frame makes each mark once, in the order the driver reads them, under the id its present carries**,
        /// a loading screen's that draws no world among them.
        TEST_F(RtxLatencyMarksTest, aFrameMakesEveryMarkOnceAndInOrder)
        {
            mMarks.open(1, into());
            mMarks.draw(into());
            mMarks.draw(into());
            EXPECT_EQ(mMarks.present(into()), 1u);
            mMarks.presented(into());
            EXPECT_EQ(mMade, whole(1));

            mMade.clear();
            mMarks.open(2, into());
            EXPECT_EQ(mMarks.present(into()), 2u);
            mMarks.presented(into());
            EXPECT_EQ(mMade, whole(2)) << "a frame of the interface alone";
        }

        /// **A frame never shown leaves its id behind**, and no id is marked twice however a remade swapchain counts.
        TEST_F(RtxLatencyMarksTest, aFrameNeverShownLeavesItsIdBehind)
        {
            mMarks.open(1, into());
            mMarks.draw(into());
            mMade.clear();
            mMarks.open(1, into());
            EXPECT_EQ(mMarks.present(into()), 2u);
            mMarks.presented(into());
            EXPECT_EQ(mMade, whole(2));

            mMade.clear();
            mMarks.open(9, into());
            EXPECT_EQ(mMarks.present(into()), 9u) << "the swapchain's ids went ahead";
        }

        /// A present no frame was opened for, and the second of a frame, carries no id of the marks' and makes none.
        TEST_F(RtxLatencyMarksTest, aPresentWithNoFrameMarksNothing)
        {
            EXPECT_EQ(mMarks.present(into()), 0u);
            mMarks.presented(into());
            mMarks.draw(into());
            EXPECT_TRUE(mMade.empty());

            mMarks.open(1, into());
            mMarks.present(into());
            mMarks.presented(into());
            EXPECT_EQ(mMarks.present(into()), 0u);
            mMarks.presented(into());
            EXPECT_EQ(mMade, whole(1));
        }
    }
}

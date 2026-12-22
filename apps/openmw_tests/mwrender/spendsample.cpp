#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include <gtest/gtest.h>

#include <apps/openmw/mwrender/rtx/spendsample.hpp>
#include <components/rtx/renderer/framespend.hpp>

namespace MWRender
{
    namespace
    {
        using namespace std::chrono_literals;

        /// **A mean every half minute, of ordinary frames alone**: a load's frame is none of the pace, and a share too
        /// small to tell of is left out.
        TEST(RtxSpendSampleTest, theOrdinaryFramesMeanIsSaidEveryHalfMinute)
        {
            SpendSample sample;
            Rtx::FrameSpend frame;
            frame.at(Rtx::Timing::Frame) = 10.0;
            frame.at(Rtx::Timing::Wait) = 2.5;
            frame.at(Rtx::Timing::Walk) = 0.01;
            Rtx::FrameSpend load;
            load.at(Rtx::Timing::Frame) = 14'000.0;

            SpendSample::Clock::time_point now{ 1h };
            std::optional<std::string> said;
            for (std::int32_t at = 0; at <= 3000; ++at)
            {
                ASSERT_FALSE(said.has_value()) << at;
                EXPECT_FALSE(sample.add(now, load).has_value());
                said = sample.add(now, frame);
                now += 10ms;
            }
            ASSERT_TRUE(said.has_value());
            EXPECT_EQ(*said, "Picture, a mean of 3001 frames: frame 10.0 wait 2.5");
            EXPECT_FALSE(sample.add(now, frame).has_value());
        }
    }
}

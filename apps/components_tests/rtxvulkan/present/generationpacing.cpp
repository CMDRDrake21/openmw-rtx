#include <chrono>
#include <optional>

#include <gtest/gtest.h>

#include <components/rtxvulkan/present/generationpacing.hpp>

namespace Rtx
{
    namespace
    {
        using namespace std::chrono_literals;
        using Clock = GenerationPacing::Clock;

        /// **A steady game's real frame follows its generated one by half a step**: 16 ms apart, 8 ms. The first frame
        /// has no step to halve and waits for nothing.
        TEST(RtxGenerationPacingTest, theRealFrameWaitsHalfAStep)
        {
            GenerationPacing pacing;
            Clock::time_point now{ 1s };
            EXPECT_EQ(pacing.finished(now), 0ms);
            for (int frame = 0; frame < 5; ++frame)
                EXPECT_EQ(pacing.finished(now += 16ms), 8ms);
        }

        /// **A frame that took long is waited after by the pace before it, and one that came early never by more than
        /// half of its own step**: at 16 ms a step, one of 32 is held as (3 * 16 + 32) / 4 = 20 are, 10 ms; and after a
        /// level of 20, one of 8 is held 4.
        TEST(RtxGenerationPacingTest, aLongStepIsLevelledAndAShortOneHoldsNoLonger)
        {
            GenerationPacing pacing;
            Clock::time_point now{ 1s };
            pacing.finished(now);
            pacing.finished(now += 16ms);
            EXPECT_EQ(pacing.finished(now += 32ms), 10ms);
            EXPECT_EQ(pacing.finished(now += 8ms), 4ms);
        }

        /// **A stall is waited after by nothing and forgotten**: a step past a tenth of a second, and one the clock did
        /// not move over. The step after it is the first of its own pace.
        TEST(RtxGenerationPacingTest, aStallIsForgotten)
        {
            GenerationPacing pacing;
            Clock::time_point now{ 1s };
            pacing.finished(now);
            pacing.finished(now += 40ms);
            EXPECT_EQ(pacing.finished(now += 3s), 0ms);
            EXPECT_EQ(pacing.finished(now += 10ms), 5ms) << "the 40 before the stall is no part of the pace after it";
            EXPECT_EQ(pacing.finished(now), 0ms);
        }

        /// **Real and shown frames are counted apart and said every half minute**: sixty a second with one generated
        /// ahead of every other is ninety shown. A stretch with none generated says nothing.
        TEST(RtxGenerationPacingTest, realAndShownFramesAreCountedApart)
        {
            ShownCount count;
            Clock::time_point now{ 1s };
            std::optional<ShownCount::Rates> said = count.add(now, 0);
            for (int frame = 1; frame <= 1800; ++frame)
            {
                EXPECT_FALSE(said.has_value()) << frame;
                said = count.add(now + frame * 30'000'000us / 1800, frame % 2 == 0 ? 1 : 0);
            }
            ASSERT_TRUE(said.has_value());
            EXPECT_NEAR(said->mReal, 60.0, 0.01);
            EXPECT_NEAR(said->mShown, 90.0, 0.01);

            now += 30s;
            for (int frame = 1; frame <= 1800; ++frame)
                EXPECT_FALSE(count.add(now + frame * 30'000'000us / 1800, 0).has_value()) << frame;
        }
    }
}

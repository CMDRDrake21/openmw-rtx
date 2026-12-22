#include <chrono>
#include <cstdint>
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
            for (std::int32_t frame = 0; frame < 5; ++frame)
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

        /// **More than one generated share the step evenly**: at 15 ms with two of them, the three shown stand 5 apart.
        TEST(RtxGenerationPacingTest, framesOfOneStepStandEvenlyApart)
        {
            GenerationPacing pacing;
            Clock::time_point now{ 1s };
            EXPECT_EQ(pacing.finished(now, 2), 0ms);
            EXPECT_EQ(pacing.finished(now += 15ms, 2), 5ms);
            EXPECT_EQ(pacing.finished(now += 15ms, 0), 15ms);
        }

        std::uint32_t settle(GenerationCount& count, Clock::time_point& now, const Clock::duration step,
            const double refresh, const std::uint32_t most)
        {
            std::uint32_t chosen = 0;
            for (std::int32_t frame = 0; frame < 300; ++frame)
                chosen = count.choose(now += step, refresh, most);
            return chosen;
        }

        /// **As many are generated as the screen has refreshes for**, held to the card's most, and one where nobody
        /// says how often the screen is drawn.
        TEST(RtxGenerationCountTest, theScreensRefreshesAreFilledAndNoMore)
        {
            struct Case
            {
                Clock::duration mStep;
                double mRefresh;
                std::uint32_t mMost;
                std::uint32_t mCount;
            };
            for (const Case& each :
                { Case{ 13889us, 240.0, 3, 2 }, Case{ 13889us, 240.0, 1, 1 }, Case{ 13889us, 144.0, 3, 1 },
                    Case{ 25ms, 240.0, 3, 3 }, Case{ 5ms, 240.0, 3, 1 }, Case{ 13889us, 0.0, 3, 1 } })
            {
                GenerationCount count;
                Clock::time_point now{ 1s };
                EXPECT_EQ(settle(count, now, each.mStep, each.mRefresh, each.mMost), each.mCount)
                    << each.mStep.count() << " at " << each.mRefresh;
            }
        }

        /// **A few odd frames change nothing**, nor does a stall.
        TEST(RtxGenerationCountTest, aCountIsHeldThroughAHitch)
        {
            GenerationCount count;
            Clock::time_point now{ 1s };
            ASSERT_EQ(settle(count, now, 13889us, 240.0, 3), 2u);
            EXPECT_EQ(count.choose(now += 3s, 240.0, 3), 2u);
            for (std::int32_t frame = 0; frame < 3; ++frame)
                EXPECT_EQ(count.choose(now += 40ms, 240.0, 3), 2u);
            EXPECT_EQ(settle(count, now, 13889us, 240.0, 3), 2u);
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
            for (std::int32_t frame = 1; frame <= 1800; ++frame)
            {
                EXPECT_FALSE(said.has_value()) << frame;
                said = count.add(now + frame * 30'000'000us / 1800, frame % 2 == 0 ? 1 : 0);
            }
            ASSERT_TRUE(said.has_value());
            EXPECT_NEAR(said->mReal, 60.0, 0.01);
            EXPECT_NEAR(said->mShown, 90.0, 0.01);

            now += 30s;
            for (std::int32_t frame = 1; frame <= 1800; ++frame)
                EXPECT_FALSE(count.add(now + frame * 30'000'000us / 1800, 0).has_value()) << frame;
        }
    }
}

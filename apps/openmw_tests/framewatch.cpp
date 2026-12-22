#include <chrono>
#include <cstdint>
#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <apps/openmw/framewatch.hpp>
#include <components/lua/collector.hpp>

namespace
{
    using namespace testing;
    using namespace std::chrono_literals;

    struct FrameWatchTest : Test
    {
        std::string frame(std::chrono::milliseconds took)
        {
            mNow += took;
            return mWatch.endFrame(mNow, mCollector, 141.2, "L@0x1[scripts/heavy.lua]");
        }

        OMW::FrameWatch mWatch;
        LuaUtil::CollectorReport mCollector;
        OMW::FrameWatch::Clock::time_point mNow{ 1h };
    };

    TEST_F(FrameWatchTest, saysNothingOfOrdinaryFrames)
    {
        for (std::int32_t i = 0; i < 100; ++i)
            EXPECT_EQ(frame(16ms), "");
    }

    TEST_F(FrameWatchTest, namesWhatALongFrameWasMadeOf)
    {
        for (std::int32_t i = 0; i < 100; ++i)
            frame(16ms);
        mWatch.add(OMW::FramePart::Render, 12ms);
        mWatch.add(OMW::FramePart::LuaWait, 150ms);
        mWatch.add(OMW::FramePart::LuaBeside, 160ms);
        mWatch.add(OMW::FramePart::Input, 1ms);
        const std::string line = frame(180ms);
        EXPECT_THAT(line,
            HasSubstr("[Frame] 180 ms where 16 is usual: waiting for the scripts 150.0, picture 12.0, elsewhere 17.0"));
        EXPECT_THAT(line, HasSubstr("scripts beside 160.0, the slowest call 141.2 in L@0x1[scripts/heavy.lua]"));
        EXPECT_THAT(line, Not(HasSubstr("the slowest thing asked")));
    }

    /// What the scripts asked for is a share of their part, and is counted once.
    TEST_F(FrameWatchTest, namesWhatTheScriptsAskedFor)
    {
        for (std::int32_t i = 0; i < 100; ++i)
            frame(16ms);
        mWatch.add(OMW::FramePart::LuaSync, 170ms);
        mWatch.add(OMW::FramePart::LuaApply, 120ms);
        mNow += 180ms;
        const std::string line = mWatch.endFrame(mNow, mCollector, 7.8, "a script", 90.0, "Create UI");
        EXPECT_THAT(
            line, HasSubstr("scripts on the main thread 170.0, of it doing what they asked 120.0, elsewhere 10.0"));
        EXPECT_THAT(line, HasSubstr("the slowest call 7.8 in a script, the slowest thing asked 90.0 for Create UI"));
    }

    TEST_F(FrameWatchTest, tellsWhatTheOrdinaryFramesAreMadeOf)
    {
        std::string line;
        std::int32_t frames = 0;
        for (; line.empty() && frames < 4000; ++frames)
        {
            mWatch.add(OMW::FramePart::Pace, 9ms);
            mWatch.add(OMW::FramePart::Mechanics, 2ms);
            line = frame(20ms);
        }
        // The first frame begins the count and has no time of its own, and the sample opens as the next ends.
        EXPECT_EQ(frames, 1502);
        EXPECT_THAT(line,
            HasSubstr("[Frame] 20.0 ms over 1501 ordinary frames: waiting for the card or the limit 9.0, "
                      "mechanics and AI 2.0"));
    }

    TEST_F(FrameWatchTest, countsWhatFollowsClosely)
    {
        for (std::int32_t i = 0; i < 100; ++i)
            frame(16ms);
        EXPECT_NE(frame(100ms), "");
        EXPECT_EQ(frame(100ms), "");
        EXPECT_EQ(frame(100ms), "");
        for (std::int32_t i = 0; i < 40; ++i)
            frame(16ms);
        EXPECT_THAT(frame(100ms), HasSubstr("2 more since the last line"));
    }

    TEST_F(FrameWatchTest, forgetsAFramesPartsWithIt)
    {
        for (std::int32_t i = 0; i < 100; ++i)
        {
            mWatch.add(OMW::FramePart::Gui, 5ms);
            frame(16ms);
        }
        EXPECT_THAT(frame(100ms), Not(HasSubstr("interface")));
    }
}

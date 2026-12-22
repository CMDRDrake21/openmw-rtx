#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <sol/sol.hpp>

#include <components/lua/collector.hpp>

namespace
{
    using namespace testing;
    using namespace std::chrono_literals;

    struct Plain
    {
        double mValue = 0.0;
    };

    struct Counted
    {
        std::shared_ptr<std::int32_t> mCount;
    };

    struct LuaCollectorTest : Test
    {
        LuaCollectorTest()
        {
            mLua.open_libraries(sol::lib::base, sol::lib::table);
            mLua.new_usertype<Plain>("Plain", "value", &Plain::mValue);
            mLua.new_usertype<Counted>("Counted");
            mLua["plain"] = [] { return Plain{ 1.0 }; };
            mLua["counted"] = [this] { return Counted{ mCount }; };
            mLua.collect_garbage();
        }

        void runCycle(LuaUtil::Collector& collector)
        {
            for (std::int32_t i = 0; i < 100000 && mEnded == 0; ++i)
            {
                collector.slice(0ms, 1ms, mStop);
                mEnded += collector.takeReport().mCyclesEnded;
            }
        }

        std::shared_ptr<std::int32_t> mCount = std::make_shared<std::int32_t>(0);
        std::atomic<bool> mStop{ false };
        std::uint32_t mEnded = 0;
        sol::state mLua;
    };

    /// A small heap is left alone: a cycle marks everything alive, and is worth that once there is garbage.
    TEST_F(LuaCollectorTest, collectsNothingWithoutGarbage)
    {
        LuaUtil::Collector collector(mLua);
        collector.slice(0ms, 1ms, mStop);
        EXPECT_EQ(collector.takeReport().mSteps, 0u);
        EXPECT_EQ(collector.owed(), 0ms);
    }

    TEST_F(LuaCollectorTest, freesWhatTheScriptsLetGo)
    {
        LuaUtil::Collector collector(mLua);
        const std::int32_t before = lua_gc(mLua, LUA_GCCOUNT, 0);
        lua_gc(mLua, LUA_GCSTOP, 0);
        mLua.script(R"(
            waste = {}
            for i = 1, 400000 do waste[i] = { i, plain() } end
            for i = 1, 100 do waste[i] = counted() end
            waste = nil
        )");
        const std::int32_t littered = lua_gc(mLua, LUA_GCCOUNT, 0);
        ASSERT_GT(littered, before + 32 * 1024);
        runCycle(collector);
        EXPECT_EQ(mEnded, 1u);
        EXPECT_LT(lua_gc(mLua, LUA_GCCOUNT, 0), before + (littered - before) / 10);
        EXPECT_EQ(mCount.use_count(), 1) << "a value with a destructor is destroyed once collected";
    }

    /// A stop ends the slice after the step in flight, unless the scripts are ahead.
    TEST_F(LuaCollectorTest, stopsWhenAsked)
    {
        LuaUtil::Collector collector(mLua);
        lua_gc(mLua, LUA_GCSTOP, 0);
        mLua.script("waste = {}; for i = 1, 600000 do waste[i] = { i } end; waste = nil");
        mStop = true;
        collector.slice(0ms, 1000ms, mStop);
        EXPECT_EQ(collector.takeReport().mSteps, 0u);
        collector.slice(1ms, 1000ms, mStop);
        const LuaUtil::CollectorReport report = collector.takeReport();
        EXPECT_GT(report.mSteps, 0u);
        EXPECT_EQ(report.mCyclesEnded, 0u);
    }

#ifdef LUAJIT_HAS_GCINFO
    /// The stop the scripts wait through walks the values with a destructor, and the ones without left the list before.
    TEST_F(LuaCollectorTest, atomicPhaseWalksOnlyWhatHasADestructor)
    {
        LuaUtil::Collector collector(mLua);
        lua_gc(mLua, LUA_GCSTOP, 0);
        mLua.script(R"(
            keep = {}
            for i = 1, 500000 do keep[i % 1000] = { plain() } end
            for i = 1, 5000 do keep[i % 1000] = { counted() } end
        )");
        std::uint32_t walked = 0;
        for (std::int32_t i = 0; i < 100000 && mEnded == 0; ++i)
        {
            collector.slice(0ms, 1ms, mStop);
            const LuaUtil::CollectorReport report = collector.takeReport();
            mEnded += report.mCyclesEnded;
            walked = report.mAtomicUserdata;
        }
        EXPECT_GT(mEnded, 0u);
        EXPECT_LT(walked, 20000u);
    }

    /// A value whose metatable gains a finalizer after it left the list is finalized all the same.
    TEST_F(LuaCollectorTest, finalizesAValueGivenAFinalizerLate)
    {
        lua_State* const state = mLua;
        static std::int32_t finalized;
        finalized = 0;
        lua_newuserdata(state, 8);
        lua_newtable(state);
        lua_setmetatable(state, -2);
        lua_setglobal(state, "late");
        lua_gc(state, LUA_GCCOLLECT, 0);
        lua_getglobal(state, "late");
        lua_newtable(state);
        lua_pushcfunction(state, [](lua_State*) {
            ++finalized;
            return 0;
        });
        lua_setfield(state, -2, "__gc");
        lua_setmetatable(state, -2);
        lua_pop(state, 1);
        lua_gc(state, LUA_GCCOLLECT, 0);
        EXPECT_EQ(finalized, 0);
        lua_pushnil(state);
        lua_setglobal(state, "late");
        lua_gc(state, LUA_GCCOLLECT, 0);
        EXPECT_EQ(finalized, 1);
    }
#endif
}

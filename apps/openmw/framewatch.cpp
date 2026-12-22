#include "framewatch.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <vector>

#include <components/lua/collector.hpp>

namespace OMW
{
    namespace
    {
        constexpr std::array<std::string_view, static_cast<std::size_t>(FramePart::Number)> sNames{
            "waiting for the card or the limit",
            "waiting for Lua's collector",
            "input",
            "sound",
            "scripts on the main thread",
            "of it doing what they asked",
            "saving and loading",
            "Morrowind's own scripts",
            "mechanics and AI",
            "physics",
            "world and cells",
            "interface",
            "upkeep",
            "focus",
            "picture",
            "waiting for the scripts",
            "scripts beside",
        };

        /// What is left out of a line.
        constexpr double sSmallMs = 2.0;

        double toMs(FrameWatch::Clock::duration duration)
        {
            return std::chrono::duration<double, std::milli>(duration).count();
        }
    }

    void FrameWatch::add(FramePart part, Clock::duration took)
    {
        mParts[static_cast<std::size_t>(part)].fetch_add(took.count(), std::memory_order_relaxed);
    }

    std::string FrameWatch::sample(const Clock::time_point now, const double frameMs,
        const std::array<double, static_cast<std::size_t>(FramePart::Number)>& parts)
    {
        if (mSampledFrames == 0)
            mSampledSince = now;
        ++mSampledFrames;
        mSampledMs += frameMs;
        std::ranges::transform(mSampledParts, parts, mSampledParts.begin(), std::plus{});
        if (now - mSampledSince < sSample)
            return {};

        const double frames = mSampledFrames;
        std::string line
            = std::format("[Frame] {:.1f} ms over {} ordinary frames:", mSampledMs / frames, mSampledFrames);
        std::string_view separator = " ";
        for (std::size_t part = 0; part < parts.size(); ++part)
        {
            constexpr double telling = 0.1;
            if (const double partMs = mSampledParts[part] / frames; partMs >= telling)
            {
                line += std::format("{}{} {:.1f}", separator, sNames[part], partMs);
                separator = ", ";
            }
        }
        mSampledParts.fill(0.0);
        mSampledMs = 0.0;
        mSampledFrames = 0;
        return line;
    }

    std::string FrameWatch::endFrame(Clock::time_point now, const LuaUtil::CollectorReport& collector,
        double slowestScriptMs, std::string_view slowestScript, const double slowestActionMs,
        const std::string_view slowestAction)
    {
        std::array<double, static_cast<std::size_t>(FramePart::Number)> parts{};
        std::ranges::transform(mParts, parts.begin(),
            [](std::atomic<Clock::duration::rep>& part) { return toMs(Clock::duration(part.exchange(0))); });

        const bool first = mBegan == Clock::time_point{};
        const double frameMs = first ? 0.0 : toMs(now - mBegan);
        mBegan = now;
        if (first)
            return {};

        const bool isLong = frameMs > toMs(sLong) && frameMs > 2.0 * mUsualMs;
        // A long frame moves the usual as far as a frame twice the usual does, so a run of them is still told of.
        mUsualMs = mUsualMs == 0.0 ? std::min(frameMs, toMs(sLong))
                                   : mUsualMs + (std::min(frameMs, 2.0 * mUsualMs) - mUsualMs) / 64.0;
        if (!isLong)
            return sample(now, frameMs, parts);
        if (mTold != Clock::time_point{} && now - mTold < sApart)
        {
            ++mUntold;
            return {};
        }

        constexpr auto beside = static_cast<std::size_t>(FramePart::LuaBeside);
        double other = frameMs;
        std::vector<std::size_t> order;
        for (std::size_t part = 0; part < beside; ++part)
        {
            // A share of the part before it, which holds it already.
            if (part != static_cast<std::size_t>(FramePart::LuaApply))
                other -= parts[part];
            if (parts[part] >= sSmallMs)
                order.push_back(part);
        }
        std::ranges::sort(order, std::greater{}, [&](std::size_t part) { return parts[part]; });

        std::string line = std::format("[Frame] {:.0f} ms where {:.0f} is usual:", frameMs, mUsualMs);
        std::string_view separator = " ";
        for (const std::size_t part : order)
        {
            line += std::format("{}{} {:.1f}", separator, sNames[part], parts[part]);
            separator = ", ";
        }
        if (other >= sSmallMs)
            line += std::format("{}elsewhere {:.1f}", separator, other);

        line += std::format(" | {} {:.1f}", sNames[beside], parts[beside]);
        if (!slowestScript.empty())
            line += std::format(", the slowest call {:.1f} in {}", slowestScriptMs, slowestScript);
        if (slowestActionMs >= sSmallMs)
            line += std::format(", the slowest thing asked {:.1f} for {}", slowestActionMs, slowestAction);
        line += std::format(
            " | collector: {:.1f} in {} steps, the longest {:.1f} ({}), {} userdata at the last stop, {} MB",
            toMs(collector.mSpent), collector.mSteps, toMs(collector.mLongestStep), collector.mLongestPhase,
            collector.mAtomicUserdata, collector.mHeapKb / 1024);
        if (mUntold > 0)
            line += std::format(" | {} more since the last line", mUntold);

        mTold = now;
        mUntold = 0;
        return line;
    }
}

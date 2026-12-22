#pragma once

#include <algorithm>
#include <cstdint>
#include <utility>

#include <vulkan/vulkan_core.h>

namespace Rtx
{
    /// Where a frame stands, as NVIDIA Reflex is told of it: each frame under one id, the id its present carries, and
    /// every mark in the order the driver reads them in — the simulation's start and the input it samples, its end
    /// where the drawing starts, the drawing's end where the present starts, and the present's end. **A frame that
    /// skips a step passes its marks all the same**, a loading screen's drawing nothing among them, and a frame that
    /// was never shown leaves its id behind.
    ///
    /// `Mark` is called with a marker and an id.
    class LatencyMarks
    {
    public:
        /// The frame whose input is about to be read. @param least the lowest id its present may carry.
        template <class Mark>
        void open(const std::uint64_t least, Mark&& mark)
        {
            mId = std::max(mId + 1, least);
            mStep = Step::Simulating;
            mark(VK_LATENCY_MARKER_SIMULATION_START_NV, mId);
            mark(VK_LATENCY_MARKER_INPUT_SAMPLE_NV, mId);
        }

        /// The world is settled and the frame's drawing begins.
        template <class Mark>
        void draw(Mark&& mark)
        {
            if (mStep != Step::Simulating)
                return;
            mStep = Step::Drawing;
            mark(VK_LATENCY_MARKER_SIMULATION_END_NV, mId);
            mark(VK_LATENCY_MARKER_RENDERSUBMIT_START_NV, mId);
        }

        /// The frame is on the queue whole and its present is next. Answers the id the present carries, or nought for a
        /// second present of a frame, or one no frame was opened for.
        template <class Mark>
        std::uint64_t present(Mark&& mark)
        {
            draw(mark);
            if (mStep != Step::Drawing)
                return 0;
            mStep = Step::Presenting;
            mark(VK_LATENCY_MARKER_RENDERSUBMIT_END_NV, mId);
            mark(VK_LATENCY_MARKER_PRESENT_START_NV, mId);
            return mId;
        }

        template <class Mark>
        void presented(Mark&& mark)
        {
            if (std::exchange(mStep, Step::Done) == Step::Presenting)
                mark(VK_LATENCY_MARKER_PRESENT_END_NV, mId);
        }

    private:
        enum class Step : std::uint8_t
        {
            Done,
            Simulating,
            Drawing,
            Presenting,
        };

        std::uint64_t mId = 0;
        Step mStep = Step::Done;
    };
}

#pragma once

#include <array>
#include <cstdint>
#include <span>

#include <vulkan/vulkan_core.h>

#include <components/rtx/frame/generationcamera.hpp>
#include <components/rtxvulkan/device/memory/image.hpp>
#include <components/rtxvulkan/present/generationpacing.hpp>

#include "dlssupscaler.hpp"
#include "ngxgeneration.hpp"
#include "ngxresources.hpp"

namespace Rtx
{
    class Device;

    /// NVIDIA DLSS Frame Generation, through the NGX session Ray Reconstruction opened (`DlssUpscaler`): one to
    /// three frames evenly between the last shown and this one, made of the two pictures, this one's depth and motion,
    /// and the eye's own.
    /// **Handed the picture without the interface beside the shown frame**, so menus and text are kept from being
    /// dragged along with the world behind them.
    ///
    /// Shows nothing itself: `Presenter::presentBehind` puts what it made ahead of the real frame. Every refusal is an
    /// `UpscalerRefused` naming why, and a run goes on with its own frames.
    class FrameGenerator
    {
    public:
        struct Inputs
        {
            /// Taken in `Use::sBlitRead` and left there.
            const Image& mShown;

            /// Taken in `Use::sAnyGeneral`, where a target's images rest, and left there.
            const Image& mPicture;

            UpscaleGuides mGuides;
            const GenerationCamera& mCamera;

            /// How many are made, one to `getMost`.
            std::uint32_t mCount = 1;

            /// Whether the frame evaluated last is no neighbour of this one.
            bool mReset = false;
        };

        /// @param api the driver's core, opened for `device` already, as an upscaler that runs DLSS did.
        /// @param asked how many frames a real one has ahead of it at the most, which the card may make fewer of.
        FrameGenerator(const Device& device, const Dlss::Ngx::Api& api, std::uint32_t asked = 1);
        ~FrameGenerator();

        FrameGenerator(const FrameGenerator&) = delete;
        FrameGenerator& operator=(const FrameGenerator&) = delete;

        /// Makes the feature and the images it writes for one pair of extents, where they do not stand at them. The
        /// caller owes a `release`, with nothing on the queue, before it moves them.
        void prepare(VkExtent2D render, VkExtent2D output);
        void release();

        bool isBuilt() const { return mFeature != nullptr; }
        bool isAt(VkExtent2D render, VkExtent2D output) const;

        /// What both take of the device's memory at these extents: the feature's by the library's own estimate.
        VkDeviceSize bytesAt(VkExtent2D render, VkExtent2D output) const;

        /// The feature's part of it as it stands, which the driver allocates past the allocator.
        VkDeviceSize getHeldOutside() const { return mHeld; }

        /// How many frames it makes between two at the most: the card's own answer, held to what was asked.
        std::uint32_t getMost() const { return mMost; }

        /// Records `Inputs::mCount` evaluations behind what drew the shown frame, and leaves what they made in
        /// `Use::sBlitRead`. False where NGX refused one, said in the log, and then nothing was made.
        [[nodiscard]] bool record(VkCommandBuffer commands, const Inputs& inputs);

        /// What `record` made, in the order it is shown: the first `count` images.
        std::span<const Image> getGenerated(const std::uint32_t count) const
        {
            return std::span(mGenerated).first(count);
        }

    private:
        VkDeviceSize featureBytesAt(VkExtent2D render, VkExtent2D output) const;

        const Device& mDevice;
        const Dlss::Ngx::Api& mApi;
        Dlss::ParameterMap mCapabilities;
        Dlss::ParameterMap mParameters;

        VkExtent2D mRender{};
        VkExtent2D mOutput{};
        VkDeviceSize mHeld = 0;
        Dlss::Ngx::Handle* mFeature = nullptr;
        std::uint32_t mMost = 1;
        std::array<Image, GenerationCount::sMost> mGenerated;
    };
}

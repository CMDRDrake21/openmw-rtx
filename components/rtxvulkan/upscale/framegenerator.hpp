#pragma once

#include <vulkan/vulkan_core.h>

#include <components/rtx/frame/generationcamera.hpp>
#include <components/rtxvulkan/device/memory/image.hpp>

#include "dlssupscaler.hpp"
#include "ngxgeneration.hpp"
#include "ngxresources.hpp"

namespace Rtx
{
    class Device;

    /// NVIDIA DLSS Frame Generation, through the NGX session Ray Reconstruction opened (`DlssUpscaler`): a frame
    /// halfway between the last shown and this one, made of the two pictures, this one's depth and motion, and the
    /// eye's own.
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

            /// Whether the frame evaluated last is no neighbour of this one.
            bool mReset = false;
        };

        /// @param api the driver's core, opened for `device` already, as an upscaler that runs DLSS did.
        FrameGenerator(const Device& device, const Dlss::Ngx::Api& api);
        ~FrameGenerator();

        FrameGenerator(const FrameGenerator&) = delete;
        FrameGenerator& operator=(const FrameGenerator&) = delete;

        /// Makes the feature and the image it writes for one pair of extents, where they do not stand at them. The
        /// caller owes a `release`, with nothing on the queue, before it moves them.
        void prepare(VkExtent2D render, VkExtent2D output);
        void release();

        bool isBuilt() const { return mFeature != nullptr; }
        bool isAt(VkExtent2D render, VkExtent2D output) const;

        /// What both take of the device's memory at these extents: the feature's by the library's own estimate.
        VkDeviceSize bytesAt(VkExtent2D render, VkExtent2D output) const;

        /// The feature's part of it as it stands, which the driver allocates past the allocator.
        VkDeviceSize getHeldOutside() const { return mHeld; }

        /// Records one evaluation behind what drew the shown frame, and leaves what it made in `Use::sBlitRead`. False
        /// where NGX refused, said in the log, and then nothing was made.
        [[nodiscard]] bool record(VkCommandBuffer commands, const Inputs& inputs);

        const Image& getGenerated() const { return mGenerated; }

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
        Image mGenerated;
    };
}

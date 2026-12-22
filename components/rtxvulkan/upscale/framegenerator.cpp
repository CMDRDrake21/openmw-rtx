#include "framegenerator.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <format>
#include <span>
#include <string>

#include <volk.h>

#include <components/crashcatcher/crashnote.hpp>
#include <components/debug/debuglog.hpp>
#include <components/dlss/dlss.hpp>
#include <components/rtx/common/error.hpp>
#include <components/rtxvulkan/device/commands.hpp>
#include <components/rtxvulkan/device/device.hpp>
#include <components/rtxvulkan/device/memory/barriers.hpp>
#include <components/rtxvulkan/device/memory/formats.hpp>
#include <components/rtxvulkan/device/memory/imageuse.hpp>
#include <components/rtxvulkan/device/memory/memory.hpp>
#include <components/rtxvulkan/shaders/shared/dlss.h>
#include <components/rtxvulkan/shaders/shared/tone.h>

namespace Rtx
{
    namespace Ngx = Dlss::Ngx;

    namespace
    {
        /// The shown frame's and the picture's, which the generated one stands beside: `PresentTarget::sShownFormat`.
        constexpr VkFormat sFormat = toVulkanFormat(TONE_TARGET_FORMAT);

        /// What a feature is taken to hold for each shown pixel where the library gives no estimate: NVIDIA's guide
        /// states some 600 MB at 3840 by 2160.
        constexpr VkDeviceSize sBytesAPixel = 72;

        /// Why the capability map says the feature is not there, in the order the programming guide has it read.
        std::string refusalOf(const Ngx::Parameter& capabilities)
        {
            std::int32_t needsDriver = 0;
            if (Ngx::succeeded(capabilities.Get(Ngx::sGenerationNeedsUpdatedDriver, &needsDriver)) && needsDriver != 0)
            {
                std::uint32_t major = 0;
                std::uint32_t minor = 0;
                capabilities.Get(Ngx::sGenerationMinDriverMajor, &major);
                capabilities.Get(Ngx::sGenerationMinDriverMinor, &minor);
                return std::format("it needs a newer graphics driver, {}.{} or later", major, minor);
            }

            std::int32_t started = 0;
            capabilities.Get(Ngx::sGenerationFeatureInitResult, &started);
            return std::format(
                "the card, its driver or the library refuses it ({}); it needs a GeForce RTX 40 series "
                "card or later and {} beside the DLSS library",
                Dlss::resultText(static_cast<Ngx::Result>(static_cast<std::uint32_t>(started))),
                DlssLibrary::generationDownload().mFileName);
        }

        /// Of the shown frame's own size and format, as NGX asks, which NGX writes as storage and clears or copies
        /// into.
        ImageDescription generatedDescription(const VkExtent2D output)
        {
            return ImageDescription{ .mWidth = output.width,
                .mHeight = output.height,
                .mFormat = sFormat,
                .mUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                    | VK_IMAGE_USAGE_TRANSFER_DST_BIT };
        }

        Ngx::GenerationFeature featureAt(const VkExtent2D render, const VkExtent2D output)
        {
            return Ngx::GenerationFeature{ .mOutput = output, .mRender = render, .mFormat = sFormat };
        }
    }

    FrameGenerator::FrameGenerator(const Device& device, const Ngx::Api& api, const std::uint32_t asked)
        : mDevice(device)
        , mApi(api)
        , mCapabilities(api, api.GetCapabilityParameters, "capabilities")
        , mParameters(api, api.AllocateParameters, "parameter map")
    {
        std::int32_t available = 0;
        if (Ngx::failed(mCapabilities.get().Get(Ngx::sGenerationAvailable, &available)) || available == 0)
            throw UpscalerRefused(refusalOf(mCapabilities.get()));

        std::uint32_t most = 0;
        if (Ngx::failed(mCapabilities.get().Get(Ngx::sGenerationCountMost, &most)))
            most = 1;
        mMost = std::clamp(std::min(most, asked), 1u, GenerationCount::sMost);
        Log(Debug::Info) << "Frame generation: the card makes up to " << std::max(most, 1u)
                         << " frames between two of the game's, and up to " << mMost << " are asked of it";

        mParameters.get().Set(Ngx::sFreeMemoryOnRelease, 1);
        Ngx::setGenerationConstants(mParameters.get());
    }

    FrameGenerator::~FrameGenerator()
    {
        release();
    }

    void FrameGenerator::prepare(const VkExtent2D render, const VkExtent2D output)
    {
        if (isAt(render, output))
            return;
        assert(!isBuilt() && "a frame generator moved with its feature standing");

        const Crash::NoteScope noted("creating NVIDIA DLSS Frame Generation's feature at {}x{} from {}x{}",
            output.width, output.height, render.width, render.height);
        Ngx::Result result = Ngx::Result::Failure;
        mDevice.getPool().submitAndWait([&](const VkCommandBuffer commands) {
            result = Ngx::createGeneration(mApi, commands, mParameters.get(), featureAt(render, output), &mFeature);
        });
        if (Ngx::failed(result) || mFeature == nullptr)
        {
            release();
            throw UpscalerRefused(std::format("its feature could not be created at {}x{} from {}x{}: {}", output.width,
                output.height, render.width, render.height, Dlss::resultText(result)));
        }

        for (std::uint32_t at = 0; at < mMost; ++at)
            mGenerated[at] = Image(MemoryUse::Frame, mDevice, generatedDescription(output), "generated");
        mRender = render;
        mOutput = output;
        mHeld = featureBytesAt(render, output);
    }

    void FrameGenerator::release()
    {
        if (mFeature != nullptr)
            mApi.ReleaseFeature(mFeature);
        mFeature = nullptr;
        for (Image& generated : mGenerated)
            generated = Image();
        mHeld = 0;
    }

    bool FrameGenerator::isAt(const VkExtent2D render, const VkExtent2D output) const
    {
        return isBuilt() && mRender.width == render.width && mRender.height == render.height
            && mOutput.width == output.width && mOutput.height == output.height;
    }

    VkDeviceSize FrameGenerator::featureBytesAt(const VkExtent2D render, const VkExtent2D output) const
    {
        const std::uint64_t stated = Ngx::estimateGenerationBytes(mCapabilities.get(), featureAt(render, output),
            toVulkanFormat(RR_MOTION_FORMAT), toVulkanFormat(RR_DEPTH_FORMAT));
        return stated != 0 ? stated : sBytesAPixel * output.width * output.height;
    }

    VkDeviceSize FrameGenerator::bytesAt(const VkExtent2D render, const VkExtent2D output) const
    {
        return featureBytesAt(render, output) + mMost * Image::bytesFor(mDevice, generatedDescription(output));
    }

    bool FrameGenerator::record(const VkCommandBuffer commands, const Inputs& inputs)
    {
        assert(isBuilt() && "a frame generated before `prepare`");
        assert(inputs.mShown.getWidth() == mOutput.width && inputs.mGuides.mDepth.getWidth() == mRender.width
            && "a frame generated of images of another extent");
        assert(inputs.mCount >= 1 && inputs.mCount <= mMost && "more frames generated than there are images for");
        const std::span<const Image> made = getGenerated(inputs.mCount);

        // The guides stand where the upscale left them, which is where this reads them.
        {
            Barriers barriers(commands);
            inputs.mShown.addTransition(barriers, Use::sBlitRead, Dlss::sNgxRead);
            inputs.mPicture.addTransition(barriers, Use::sAnyGeneral, Dlss::sNgxRead);
            for (const Image& generated : made)
                generated.addTransition(barriers, Use::sUndefined, Dlss::sNgxWrite);
            barriers.flush();
        }

        Ngx::Resource shown = Dlss::viewOf(inputs.mShown, false);
        Ngx::Resource picture = Dlss::viewOf(inputs.mPicture, false);
        Ngx::Resource depth = Dlss::viewOf(inputs.mGuides.mDepth, false);
        Ngx::Resource motion = Dlss::viewOf(inputs.mGuides.mMotion, false);
        const Crash::NoteScope noted("generating a frame at {}x{}", mOutput.width, mOutput.height);
        Ngx::Result result = Ngx::Result::Success;
        for (std::uint32_t at = 0; at < inputs.mCount && !Ngx::failed(result); ++at)
        {
            // What one evaluation left in the feature's own memory the next reads.
            if (at > 0)
            {
                constexpr VkMemoryBarrier2 between{
                    .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
                    .pNext = nullptr,
                    .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT,
                    .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
                };
                const VkDependencyInfo waits{
                    .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                    .pNext = nullptr,
                    .dependencyFlags = 0,
                    .memoryBarrierCount = 1,
                    .pMemoryBarriers = &between,
                    .bufferMemoryBarrierCount = 0,
                    .pBufferMemoryBarriers = nullptr,
                    .imageMemoryBarrierCount = 0,
                    .pImageMemoryBarriers = nullptr,
                };
                vkCmdPipelineBarrier2(commands, &waits);
            }

            Ngx::Resource generated = Dlss::viewOf(made[at], true);
            result = Ngx::evaluateGeneration(mApi, commands, mFeature, mParameters.get(),
                Ngx::GenerationFrame{ .mShown = &shown,
                    .mPicture = &picture,
                    .mDepth = &depth,
                    .mMotion = &motion,
                    .mGenerated = &generated,
                    .mCamera = &inputs.mCamera,
                    .mIndex = at + 1,
                    .mCount = inputs.mCount,
                    .mReset = inputs.mReset });
        }

        {
            Barriers barriers(commands);
            inputs.mShown.addTransition(barriers, Dlss::sNgxRead, Use::sBlitRead);
            inputs.mPicture.addTransition(barriers, Dlss::sNgxRead, Use::sAnyGeneral);
            for (const Image& generated : made)
                generated.addTransition(barriers, Dlss::sNgxWrite, Use::sBlitRead);
            barriers.flush();
        }

        if (!Ngx::failed(result))
            return true;
        Log(Debug::Warning) << "Frame generation: NVIDIA DLSS refused a frame, " << Dlss::resultText(result);
        return false;
    }
}

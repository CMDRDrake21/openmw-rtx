#pragma once

#include <components/rtx/frame/generationcamera.hpp>

#include "ngx.hpp"

/// **Frame generation's half of the NGX interface, declared here as `ngx.hpp` declares the rest**: the names DLSS Frame
/// Generation's feature is asked by, each with the type NGX reads it as, off the public interface as the SDK's 310.9.16
/// headers state it, and no line of NVIDIA's in it.
namespace Rtx::Dlss::Ngx
{
    inline constexpr const char* sGenerationAvailable = "FrameGeneration.Available";
    inline constexpr const char* sGenerationNeedsUpdatedDriver = "FrameGeneration.NeedsUpdatedDriver";
    inline constexpr const char* sGenerationMinDriverMajor = "FrameGeneration.MinDriverVersionMajor";
    inline constexpr const char* sGenerationMinDriverMinor = "FrameGeneration.MinDriverVersionMinor";
    inline constexpr const char* sGenerationFeatureInitResult = "FrameGeneration.FeatureInitResult";

    /// The most frames made between two, 3 for four shown a frame. One, or no answer, is one.
    inline constexpr const char* sGenerationCountMost = "DLSSG.MultiFrameCountMax";
    inline constexpr const char* sGenerationEstimateCallback = "DLSSG.EstimateVRAMCallback";

    /// What a feature is made for: the shown frame's extent and format, and the traced one's, which the depth and the
    /// motion are of.
    struct GenerationFeature
    {
        VkExtent2D mOutput{};
        VkExtent2D mRender{};
        VkFormat mFormat = VK_FORMAT_UNDEFINED;
    };

    /// What one evaluation reads and writes, every image at its feature's extents.
    struct GenerationFrame
    {
        /// The frame as it is shown, interface and all, and the same without the interface.
        Resource* mShown = nullptr;
        Resource* mPicture = nullptr;

        /// Reversed device depth, and how far each pixel's surface moved: the previous pixel less this one, in the
        /// traced extent's pixels, y down.
        Resource* mDepth = nullptr;
        Resource* mMotion = nullptr;

        /// Where the generated frame goes.
        Resource* mGenerated = nullptr;

        /// Read as it is evaluated, and so the caller's until then.
        const GenerationCamera* mCamera = nullptr;

        /// Which of how many made between the two frames this is, counted from one.
        std::uint32_t mIndex = 1;
        std::uint32_t mCount = 1;

        /// Whether the frame before is no neighbour of this one.
        bool mReset = false;
    };

    /// As the SDK's `NGX_VK_CREATE_DLSSG` sets the map up, with the traced extent the guide asks for beside it.
    Result createGeneration(const Api& api, VkCommandBuffer commands, Parameter& parameters,
        const GenerationFeature& create, Handle** feature);

    /// Sets once what no frame moves, on the map every evaluation is handed: every
    /// image whole, and what the renderer never has (a lens, a jitter in its vectors, a high dynamic range).
    void setGenerationConstants(Parameter& parameters);

    /// Sets what moves from frame to frame over `setGenerationConstants`, then evaluates `feature` on `commands`.
    Result evaluateGeneration(const Api& api, VkCommandBuffer commands, const Handle* feature, Parameter& parameters,
        const GenerationFrame& frame);

    /// What a feature takes of the device's memory by the library's own word, or nought where it gives none.
    std::uint64_t estimateGenerationBytes(
        const Parameter& capabilities, const GenerationFeature& feature, VkFormat motion, VkFormat depth);
}

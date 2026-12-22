#include "ngxgeneration.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>

#include <components/rtx/frame/camera.hpp>
#include <components/rtx/frame/upscale.hpp>

namespace Rtx::Dlss::Ngx
{
    namespace
    {
        /// The images the feature takes that this renderer has none of: the interface apart, which the shown frame less
        /// the picture says as well, a lens, a copy of the real frame, and the word of whether it generated.
        constexpr std::array sNoImages{
            "DLSSG.UI",
            "DLSSG.UIAlpha",
            "DLSSG.BidirectionalDistortionField",
            "DLSSG.OutputReal",
            "DLSSG.OutputDisableInterpolation",
        };

        /// Every image is read and written whole, which nought by nought at the corner says.
        constexpr std::array sWholeImages{
            "DLSSG.MVecsSubrectBaseX",
            "DLSSG.MVecsSubrectBaseY",
            "DLSSG.MVecsSubrectWidth",
            "DLSSG.MVecsSubrectHeight",
            "DLSSG.DepthSubrectBaseX",
            "DLSSG.DepthSubrectBaseY",
            "DLSSG.DepthSubrectWidth",
            "DLSSG.DepthSubrectHeight",
            "DLSSG.HUDLessSubrectBaseX",
            "DLSSG.HUDLessSubrectBaseY",
            "DLSSG.HUDLessSubrectWidth",
            "DLSSG.HUDLessSubrectHeight",
            "DLSSG.UISubrectBaseX",
            "DLSSG.UISubrectBaseY",
            "DLSSG.UISubrectWidth",
            "DLSSG.UISubrectHeight",
            "DLSSG.UIAlphaSubrectBaseX",
            "DLSSG.UIAlphaSubrectBaseY",
            "DLSSG.UIAlphaSubrectWidth",
            "DLSSG.UIAlphaSubrectHeight",
            "DLSSG.BidirectionalDistortionFieldSubrectBaseX",
            "DLSSG.BidirectionalDistortionFieldSubrectBaseY",
            "DLSSG.BidirectionalDistortionFieldSubrectWidth",
            "DLSSG.BidirectionalDistortionFieldSubrectHeight",
            "DLSSG.InputBackbufferSubrectBaseX",
            "DLSSG.InputBackbufferSubrectBaseY",
            "DLSSG.InputBackbufferSubrectWidth",
            "DLSSG.InputBackbufferSubrectHeight",
            "DLSSG.OutputInterpolatedSubrectBaseX",
            "DLSSG.OutputInterpolatedSubrectBaseY",
            "DLSSG.OutputInterpolatedSubrectWidth",
            "DLSSG.OutputInterpolatedSubrectHeight",
            "DLSSG.OutputRealSubrectBaseX",
            "DLSSG.OutputRealSubrectBaseY",
            "DLSSG.OutputRealSubrectWidth",
            "DLSSG.OutputRealSubrectHeight",
        };

        struct Whole
        {
            const char* mName;
            std::uint32_t mValue;
        };

        constexpr std::array sWholes{
            Whole{ "DLSSG.ColorBuffersHDR", 0 },
            Whole{ "DLSSG.DepthInverted", 1 },
            Whole{ "DLSSG.CameraMotionIncluded", 1 },
            Whole{ "DLSSG.AutomodeOverrideReset", 0 },
            Whole{ "DLSSG.NotRenderingGameFrames", 0 },
            Whole{ "DLSSG.OrthoProjection", 0 },
            Whole{ "DLSSG.MvecDilated", 0 },
            Whole{ "DLSSG.MenuDetectionEnabled", 0 },
            Whole{ "DLSSG.BidirectionalDistortionFieldLowPrecision.IsLowPrecision", 0 },
        };

        struct Fraction
        {
            const char* mName;
            float mValue;
        };

        constexpr std::array sFractions{
            // The trace's vectors are between two pixels' centres and carry no jitter, and neither do the matrices.
            Fraction{ "DLSSG.JitterOffsetX", 0.0f },
            Fraction{ "DLSSG.JitterOffsetY", 0.0f },
            // In pixels of their own image, as the programming guide asks them.
            Fraction{ "DLSSG.MvecScaleX", 1.0f },
            Fraction{ "DLSSG.MvecScaleY", 1.0f },
            // A picture whose centre a script moved has it in its matrices.
            Fraction{ "DLSSG.CameraPinholeOffsetX", 0.0f },
            Fraction{ "DLSSG.CameraPinholeOffsetY", 0.0f },
            Fraction{ "DLSSG.CameraNear", sUpscaleNear },
            Fraction{ "DLSSG.CameraFar", sFarPlane },
            // No pixel goes without a vector, so what marks one that does is a value none holds.
            Fraction{ "DLSSG.MvecInvalidValue", std::numeric_limits<float>::max() },
            Fraction{ "DLSSG.BidirectionalDistortionFieldLowPrecision.Bias", 0.0f },
            Fraction{ "DLSSG.BidirectionalDistortionFieldLowPrecision.Scale", 0.0f },
            // The guide's own default, which a linear depth in the world's units suits.
            Fraction{ "DLSSG.MinRelativeLinearDepthObjectSeparation", 40.0f },
        };

        /// A matrix through the `void*` slot, which NGX only reads through.
        void* pointerTo(const GenerationMatrix& matrix)
        {
            return const_cast<float*>(matrix.front().data());
        }

        using EstimateCallback = Result (*)(std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
            std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::size_t*);
    }

    Result createGeneration(const Api& api, const VkCommandBuffer commands, Parameter& parameters,
        const GenerationFeature& create, Handle** feature)
    {
        parameters.Set(sCreationNodeMask, 1u);
        parameters.Set(sVisibilityNodeMask, 1u);
        parameters.Set(sWidth, create.mOutput.width);
        parameters.Set(sHeight, create.mOutput.height);
        parameters.Set("DLSSG.BackbufferFormat", static_cast<std::uint32_t>(create.mFormat));
        parameters.Set("DLSSG.InternalWidth", create.mRender.width);
        parameters.Set("DLSSG.InternalHeight", create.mRender.height);
        parameters.Set("DLSSG.DynamicResolution", 0u);
        return api.CreateFeature(commands, Feature::FrameGeneration, &parameters, feature);
    }

    void setGenerationConstants(Parameter& parameters)
    {
        static_assert(sizeof(GenerationMatrix) == 16 * sizeof(float), "sixteen numbers and nothing between them");

        void* const none = nullptr;
        for (const char* const name : sNoImages)
            parameters.Set(name, none);
        for (const char* const name : sWholeImages)
            parameters.Set(name, 0u);
        for (const Whole& whole : sWholes)
            parameters.Set(whole.mName, whole.mValue);
        for (const Fraction& fraction : sFractions)
            parameters.Set(fraction.mName, fraction.mValue);
        parameters.Set("DLSSG.ClipToLensClip", none);
    }

    Result evaluateGeneration(const Api& api, const VkCommandBuffer commands, const Handle* const feature,
        Parameter& parameters, const GenerationFrame& frame)
    {
        assert(frame.mCamera != nullptr && "a frame generated with no camera");
        assert(frame.mIndex >= 1 && frame.mIndex <= frame.mCount && "a frame generated past the count of them");

        // Every `Resource*` through the `void*` slot, as Ray Reconstruction's are.
        const auto resource = [](Resource* value) { return static_cast<void*>(value); };
        parameters.Set("DLSSG.Backbuffer", resource(frame.mShown));
        parameters.Set("DLSSG.HUDLess", resource(frame.mPicture));
        parameters.Set("DLSSG.Depth", resource(frame.mDepth));
        parameters.Set("DLSSG.MVecs", resource(frame.mMotion));
        parameters.Set("DLSSG.OutputInterpolated", resource(frame.mGenerated));
        parameters.Set("DLSSG.Reset", frame.mReset ? 1u : 0u);
        parameters.Set("DLSSG.MultiFrameCount", frame.mCount);
        parameters.Set("DLSSG.MultiFrameIndex", frame.mIndex);

        const GenerationCamera& camera = *frame.mCamera;
        parameters.Set("DLSSG.CameraViewToClip", pointerTo(camera.mViewToClip));
        parameters.Set("DLSSG.ClipToCameraView", pointerTo(camera.mClipToView));
        parameters.Set("DLSSG.ClipToPrevClip", pointerTo(camera.mClipToPrevious));
        parameters.Set("DLSSG.PrevClipToClip", pointerTo(camera.mPreviousToClip));
        parameters.Set("DLSSG.CameraPosX", camera.mPosition.x());
        parameters.Set("DLSSG.CameraPosY", camera.mPosition.y());
        parameters.Set("DLSSG.CameraPosZ", camera.mPosition.z());
        parameters.Set("DLSSG.CameraUpX", camera.mUp.x());
        parameters.Set("DLSSG.CameraUpY", camera.mUp.y());
        parameters.Set("DLSSG.CameraUpZ", camera.mUp.z());
        parameters.Set("DLSSG.CameraRightX", camera.mRight.x());
        parameters.Set("DLSSG.CameraRightY", camera.mRight.y());
        parameters.Set("DLSSG.CameraRightZ", camera.mRight.z());
        parameters.Set("DLSSG.CameraFwdX", camera.mForward.x());
        parameters.Set("DLSSG.CameraFwdY", camera.mForward.y());
        parameters.Set("DLSSG.CameraFwdZ", camera.mForward.z());
        parameters.Set("DLSSG.CameraFOV", camera.mFieldOfView);
        parameters.Set("DLSSG.CameraAspectRatio", camera.mAspect);

        return api.EvaluateFeature(commands, feature, &parameters, nullptr);
    }

    std::uint64_t estimateGenerationBytes(
        const Parameter& capabilities, const GenerationFeature& feature, const VkFormat motion, const VkFormat depth)
    {
        void* published = nullptr;
        if (failed(capabilities.Get(sGenerationEstimateCallback, &published)) || published == nullptr)
            return 0;

        // NGX hands the callback through a void*. The interface apart is none of this renderer's, and so no format.
        const auto estimate = reinterpret_cast<EstimateCallback>(published);
        std::size_t bytes = 0;
        const auto shown = static_cast<std::uint32_t>(feature.mFormat);
        if (failed(
                estimate(feature.mRender.width, feature.mRender.height, feature.mOutput.width, feature.mOutput.height,
                    shown, static_cast<std::uint32_t>(motion), static_cast<std::uint32_t>(depth), shown, 0, &bytes)))
            return 0;
        return bytes;
    }
}

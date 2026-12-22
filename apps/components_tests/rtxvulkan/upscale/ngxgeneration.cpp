#include <cstddef>
#include <cstdint>

#include <gtest/gtest.h>

#include <vulkan/vulkan_core.h>

#include <apps/components_tests/rtxvulkan/support/keptparameters.hpp>
#include <components/rtx/frame/generationcamera.hpp>
#include <components/rtxvulkan/upscale/ngxgeneration.hpp>

namespace Rtx::Dlss::Ngx
{
    namespace
    {
        using Testing::KeptParameters;

        template <class T>
        T held(const KeptParameters& parameters, const char* name)
        {
            T value{};
            EXPECT_EQ(parameters.Get(name, &value), Result::Success) << name;
            return value;
        }

        /// What the core was asked, and what it answers.
        struct Asked
        {
            Feature mFeature{};
            std::int32_t mCreated = 0;
            std::int32_t mEvaluated = 0;
            Result mAnswer = Result::Success;
        };
        Asked sAsked;

        Api fakeApi()
        {
            sAsked = Asked{};
            Api api;
            api.CreateFeature = [](VkCommandBuffer, const Feature feature, Parameter*, Handle**) {
                sAsked.mFeature = feature;
                ++sAsked.mCreated;
                return sAsked.mAnswer;
            };
            api.EvaluateFeature = [](VkCommandBuffer, const Handle*, const Parameter*, void*) {
                ++sAsked.mEvaluated;
                return sAsked.mAnswer;
            };
            return api;
        }

        /// **The feature is frame generation's, made for the shown extent and told the traced one**, each key the whole
        /// number NGX reads it as.
        TEST(RtxNgxGenerationTest, theFeatureIsMadeForBothExtents)
        {
            const Api api = fakeApi();
            KeptParameters parameters;
            const GenerationFeature create{
                .mOutput = { 3840, 2160 }, .mRender = { 1920, 1080 }, .mFormat = VK_FORMAT_R8G8B8A8_UNORM
            };
            EXPECT_EQ(createGeneration(api, VK_NULL_HANDLE, parameters, create, nullptr), Result::Success);
            EXPECT_EQ(static_cast<std::int32_t>(sAsked.mFeature), 11);
            EXPECT_EQ(held<std::uint32_t>(parameters, "Width"), 3840u);
            EXPECT_EQ(held<std::uint32_t>(parameters, "Height"), 2160u);
            EXPECT_EQ(held<std::uint32_t>(parameters, "DLSSG.InternalWidth"), 1920u);
            EXPECT_EQ(held<std::uint32_t>(parameters, "DLSSG.InternalHeight"), 1080u);
            EXPECT_EQ(held<std::uint32_t>(parameters, "DLSSG.BackbufferFormat"), 37u);

            sAsked.mAnswer = Result::Failure;
            EXPECT_TRUE(failed(createGeneration(api, VK_NULL_HANDLE, parameters, create, nullptr)));
        }

        /// **An evaluation is handed both pictures, the guides and the output through the pointer slot, which of
        /// how many frames it is, a reversed depth, and the frame's own matrices**, and answers what NGX does.
        TEST(RtxNgxGenerationTest, anEvaluationIsHandedTheFrameWhole)
        {
            const Api api = fakeApi();
            KeptParameters parameters;
            setGenerationConstants(parameters);
            Resource shown{};
            Resource picture{};
            Resource depth{};
            Resource motion{};
            Resource generated{};
            GenerationCamera camera;
            camera.mPosition = { 1.0f, 2.0f, 3.0f };
            camera.mAspect = 1.5f;
            const GenerationFrame frame{ .mShown = &shown,
                .mPicture = &picture,
                .mDepth = &depth,
                .mMotion = &motion,
                .mGenerated = &generated,
                .mCamera = &camera,
                .mIndex = 2,
                .mCount = 3,
                .mReset = true };
            EXPECT_EQ(evaluateGeneration(api, VK_NULL_HANDLE, nullptr, parameters, frame), Result::Success);
            EXPECT_EQ(sAsked.mEvaluated, 1);

            EXPECT_EQ(held<void*>(parameters, "DLSSG.Backbuffer"), &shown);
            EXPECT_EQ(held<void*>(parameters, "DLSSG.HUDLess"), &picture);
            EXPECT_EQ(held<void*>(parameters, "DLSSG.Depth"), &depth);
            EXPECT_EQ(held<void*>(parameters, "DLSSG.MVecs"), &motion);
            EXPECT_EQ(held<void*>(parameters, "DLSSG.OutputInterpolated"), &generated);
            EXPECT_EQ(held<void*>(parameters, "DLSSG.UI"), nullptr);
            EXPECT_EQ(held<void*>(parameters, "DLSSG.ClipToPrevClip"), camera.mClipToPrevious.data());
            EXPECT_EQ(held<void*>(parameters, "DLSSG.PrevClipToClip"), camera.mPreviousToClip.data());
            EXPECT_EQ(held<void*>(parameters, "DLSSG.CameraViewToClip"), camera.mViewToClip.data());
            EXPECT_EQ(held<void*>(parameters, "DLSSG.ClipToCameraView"), camera.mClipToView.data());
            EXPECT_EQ(held<std::uint32_t>(parameters, "DLSSG.MultiFrameCount"), 3u);
            EXPECT_EQ(held<std::uint32_t>(parameters, "DLSSG.MultiFrameIndex"), 2u);
            EXPECT_EQ(held<std::uint32_t>(parameters, "DLSSG.DepthInverted"), 1u);
            EXPECT_EQ(held<std::uint32_t>(parameters, "DLSSG.CameraMotionIncluded"), 1u);
            EXPECT_EQ(held<std::uint32_t>(parameters, "DLSSG.ColorBuffersHDR"), 0u);
            EXPECT_EQ(held<std::uint32_t>(parameters, "DLSSG.Reset"), 1u);
            EXPECT_EQ(held<float>(parameters, "DLSSG.MvecScaleX"), 1.0f);
            EXPECT_EQ(held<float>(parameters, "DLSSG.CameraPosZ"), 3.0f);
            EXPECT_EQ(held<float>(parameters, "DLSSG.CameraAspectRatio"), 1.5f);

            sAsked.mAnswer = Result::Failure;
            EXPECT_TRUE(failed(evaluateGeneration(api, VK_NULL_HANDLE, nullptr, parameters, frame)));
        }

        /// A library that states no estimate, or fails at it, is nought, and one that does is asked with its formats.
        TEST(RtxNgxGenerationTest, theEstimateIsTheLibrarysOrNought)
        {
            const GenerationFeature feature{
                .mOutput = { 3840, 2160 }, .mRender = { 1920, 1080 }, .mFormat = VK_FORMAT_R8G8B8A8_UNORM
            };
            KeptParameters parameters;
            const auto estimated = [&] {
                return estimateGenerationBytes(parameters, feature, VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R32_SFLOAT);
            };
            EXPECT_EQ(estimated(), 0u);

            using Callback = Result (*)(std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::size_t*);
            const Callback answers = [](const std::uint32_t guideWidth, std::uint32_t, const std::uint32_t width,
                                         std::uint32_t, std::uint32_t, const std::uint32_t motion,
                                         const std::uint32_t depth, std::uint32_t, std::uint32_t, std::size_t* bytes) {
                *bytes = guideWidth + width + (motion == VK_FORMAT_R16G16_SFLOAT ? 100'000 : 0)
                    + (depth == VK_FORMAT_R32_SFLOAT ? 1'000'000 : 0);
                return Result::Success;
            };
            parameters.Set("DLSSG.EstimateVRAMCallback", reinterpret_cast<void*>(answers));
            EXPECT_EQ(estimated(), 1'105'760u);

            const Callback fails
                = [](std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                      std::uint32_t, std::uint32_t, std::uint32_t, std::size_t*) { return Result::Failure; };
            parameters.Set("DLSSG.EstimateVRAMCallback", reinterpret_cast<void*>(fails));
            EXPECT_EQ(estimated(), 0u);
        }
    }
}

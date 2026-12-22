#include <cstdint>
#include <optional>
#include <string>

#include <gtest/gtest.h>

#include <vulkan/vulkan_core.h>

#include <apps/components_tests/rtxvulkan/support/device/harness.hpp>
#include <apps/components_tests/rtxvulkan/support/keptparameters.hpp>
#include <components/rtx/common/error.hpp>
#include <components/rtx/frame/generationcamera.hpp>
#include <components/rtxvulkan/device/commands.hpp>
#include <components/rtxvulkan/device/device.hpp>
#include <components/rtxvulkan/device/memory/formats.hpp>
#include <components/rtxvulkan/device/memory/image.hpp>
#include <components/rtxvulkan/device/memory/imageuse.hpp>
#include <components/rtxvulkan/device/memory/memory.hpp>
#include <components/rtxvulkan/present/presenttarget.hpp>
#include <components/rtxvulkan/shaders/shared/dlss.h>
#include <components/rtxvulkan/upscale/framegenerator.hpp>
#include <components/rtxvulkan/upscale/ngx.hpp>
#include <components/rtxvulkan/upscale/ngxresources.hpp>

namespace Rtx
{
    namespace
    {
        namespace Ngx = Dlss::Ngx;

        using RtxFrameGeneratorTest = Testing::DeviceTest;

        /// A core that makes and evaluates nothing, and says what it was asked: what a frame generator does around NGX
        /// needs no card of NVIDIA's.
        struct FakeCore
        {
            Testing::KeptParameters mCapabilities;
            Testing::KeptParameters mParameters;
            std::int32_t mStanding = 0;
            std::int32_t mEvaluated = 0;
            Ngx::Result mCreates = Ngx::Result::Success;
            Ngx::Result mEvaluates = Ngx::Result::Success;
        };
        FakeCore* sCore = nullptr;

        Ngx::Api apiOf(FakeCore& core)
        {
            sCore = &core;
            Ngx::Api api;
            api.GetCapabilityParameters = [](Ngx::Parameter** into) {
                *into = &sCore->mCapabilities;
                return Ngx::Result::Success;
            };
            api.AllocateParameters = [](Ngx::Parameter** into) {
                *into = &sCore->mParameters;
                return Ngx::Result::Success;
            };
            api.DestroyParameters = [](Ngx::Parameter*) { return Ngx::Result::Success; };
            api.CreateFeature = [](VkCommandBuffer, Ngx::Feature, Ngx::Parameter*, Ngx::Handle** handle) {
                if (Ngx::failed(sCore->mCreates))
                    return sCore->mCreates;
                *handle = reinterpret_cast<Ngx::Handle*>(sCore);
                ++sCore->mStanding;
                return Ngx::Result::Success;
            };
            api.ReleaseFeature = [](Ngx::Handle*) {
                --sCore->mStanding;
                return Ngx::Result::Success;
            };
            api.EvaluateFeature = [](VkCommandBuffer, const Ngx::Handle*, const Ngx::Parameter*, void*) {
                ++sCore->mEvaluated;
                return sCore->mEvaluates;
            };
            return api;
        }

        Image guide(const Device& device, const VkExtent2D extent, const VkFormat format, const char* name)
        {
            Image image(MemoryUse::Frame, device,
                ImageDescription{ .mWidth = extent.width,
                    .mHeight = extent.height,
                    .mFormat = format,
                    .mUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT },
                name);
            device.getPool().submitAndWait(
                [&](const VkCommandBuffer commands) { image.transition(commands, Use::sUndefined, Dlss::sNgxRead); });
            return image;
        }

        /// **The generator leaves every image where it met it and its own where a blit reads it**, which validation
        /// holds, whether NGX made the frame or refused; its feature stands once at one pair of extents and goes with a
        /// release; and what it holds is counted, by the guide's own figure where the library states none.
        TEST_F(RtxFrameGeneratorTest, aFrameIsGeneratedAndEveryImageLeftAsItWasMet)
        {
            const Device& device = getDevice();
            const VkExtent2D output{ 64, 32 };
            const VkExtent2D render{ 32, 16 };
            PresentTarget target;
            target.resize(device, output.width, output.height);
            const Image depth = guide(device, render, toVulkanFormat(RR_DEPTH_FORMAT), "depth");
            const Image motion = guide(device, render, toVulkanFormat(RR_MOTION_FORMAT), "motion");

            FakeCore core;
            core.mCapabilities.Set("FrameGeneration.Available", std::int32_t{ 1 });
            const Ngx::Api api = apiOf(core);
            {
                FrameGenerator generator(device, api);
                EXPECT_FALSE(generator.isBuilt());
                generator.prepare(render, output);
                generator.prepare(render, output);
                EXPECT_EQ(core.mStanding, 1);
                EXPECT_TRUE(generator.isAt(render, output));
                EXPECT_FALSE(generator.isAt(output, output));
                EXPECT_EQ(generator.getHeldOutside(), 72u * 64u * 32u);
                EXPECT_GT(generator.bytesAt(render, output), generator.getHeldOutside());

                const GenerationCamera camera{};
                for (const bool refuses : { false, true, false })
                {
                    core.mEvaluates = refuses ? Ngx::Result::Failure : Ngx::Result::Success;
                    device.getPool().submitAndWait([&](const VkCommandBuffer commands) {
                        target.getShown().transition(commands, PresentTarget::sResting, Use::sBlitRead);
                        EXPECT_EQ(generator.record(commands,
                                      FrameGenerator::Inputs{ .mShown = target.getShown(),
                                          .mPicture = target.getPicture(),
                                          .mGuides = UpscaleGuides{ .mDepth = depth, .mMotion = motion },
                                          .mCamera = camera,
                                          .mReset = refuses }),
                            !refuses);
                        generator.getGenerated(1).front().transition(commands, Use::sBlitRead, PresentTarget::sResting);
                        target.getShown().transition(commands, Use::sBlitRead, PresentTarget::sResting);
                    });
                }
                EXPECT_EQ(core.mEvaluated, 3);

                generator.release();
                EXPECT_EQ(core.mStanding, 0);
                EXPECT_EQ(generator.getHeldOutside(), 0u);
                generator.prepare(output, output);
                EXPECT_EQ(core.mStanding, 1);
            }
            EXPECT_EQ(core.mStanding, 0) << "a generator that goes lets its feature go";
        }

        /// **As many are made as the card says and as were asked, whichever is the fewer**, each an evaluation and an
        /// image of its own.
        TEST_F(RtxFrameGeneratorTest, severalFramesAreMadeWhereTheCardMakesThem)
        {
            const Device& device = getDevice();
            const VkExtent2D output{ 64, 32 };
            const VkExtent2D render{ 32, 16 };
            PresentTarget target;
            target.resize(device, output.width, output.height);
            const Image depth = guide(device, render, toVulkanFormat(RR_DEPTH_FORMAT), "depth");
            const Image motion = guide(device, render, toVulkanFormat(RR_MOTION_FORMAT), "motion");

            FakeCore core;
            core.mCapabilities.Set("FrameGeneration.Available", std::int32_t{ 1 });
            const Ngx::Api api = apiOf(core);
            EXPECT_EQ(FrameGenerator(device, api, 3).getMost(), 1u) << "a card that says nothing of several makes one";

            core.mCapabilities.Set("DLSSG.MultiFrameCountMax", 5u);
            EXPECT_EQ(FrameGenerator(device, api, 2).getMost(), 2u);
            FrameGenerator generator(device, api, 9);
            ASSERT_EQ(generator.getMost(), 3u);
            generator.prepare(render, output);

            const GenerationCamera camera{};
            device.getPool().submitAndWait([&](const VkCommandBuffer commands) {
                target.getShown().transition(commands, PresentTarget::sResting, Use::sBlitRead);
                EXPECT_TRUE(generator.record(commands,
                    FrameGenerator::Inputs{ .mShown = target.getShown(),
                        .mPicture = target.getPicture(),
                        .mGuides = UpscaleGuides{ .mDepth = depth, .mMotion = motion },
                        .mCamera = camera,
                        .mCount = 3 }));
                for (const Image& made : generator.getGenerated(3))
                    made.transition(commands, Use::sBlitRead, PresentTarget::sResting);
                target.getShown().transition(commands, Use::sBlitRead, PresentTarget::sResting);
            });
            EXPECT_EQ(core.mEvaluated, 3);
        }

        /// **What refuses says why and leaves nothing standing**: a card or a library the capabilities call
        /// unavailable, a driver too old by name, and a feature NGX would not make.
        TEST_F(RtxFrameGeneratorTest, aRefusalSaysWhyAndLeavesNothing)
        {
            FakeCore core;
            const Ngx::Api api = apiOf(core);
            const auto whyNot = [&]() -> std::string {
                try
                {
                    FrameGenerator generator(getDevice(), api);
                    generator.prepare(VkExtent2D{ 32, 16 }, VkExtent2D{ 64, 32 });
                }
                catch (const UpscalerRefused& refused)
                {
                    return refused.what();
                }
                return {};
            };

            EXPECT_NE(whyNot().find("dlssg"), std::string::npos) << "the library it needs by name";

            core.mCapabilities.Set("FrameGeneration.NeedsUpdatedDriver", std::int32_t{ 1 });
            core.mCapabilities.Set("FrameGeneration.MinDriverVersionMajor", 571u);
            core.mCapabilities.Set("FrameGeneration.MinDriverVersionMinor", 86u);
            EXPECT_NE(whyNot().find("571.86"), std::string::npos);

            core.mCapabilities.Set("FrameGeneration.Available", std::int32_t{ 1 });
            core.mCreates = Ngx::Result::Failure;
            EXPECT_NE(whyNot().find("could not be created at 64x32 from 32x16"), std::string::npos);
            EXPECT_EQ(core.mStanding, 0);
        }
    }
}

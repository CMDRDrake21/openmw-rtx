#include <cmath>
#include <cstdint>

#include <gtest/gtest.h>

#include <osg/Vec2f>
#include <osg/Vec3f>
#include <osg/Vec4f>

#include <components/rtx/frame/generationcamera.hpp>
#include <components/rtx/frame/upscale.hpp>
#include <components/rtx/shaders/camera.h>

namespace Rtx
{
    namespace
    {
        /// An eye that looks along no axis, 16 by 9, half a unit up at unit distance.
        Shaders::Basis eye(osg::Vec3f forward)
        {
            forward.normalize();
            osg::Vec3f right = forward ^ osg::Vec3f(0.0f, 0.0f, 1.0f);
            right.normalize();
            const osg::Vec3f up = right ^ forward;
            Shaders::Basis basis{};
            basis.mForward = forward;
            basis.mRight = right * (0.5f * 16.0f / 9.0f);
            basis.mUp = up * 0.5f;
            return basis;
        }

        osg::Vec4f times(const osg::Vec4f& row, const GenerationMatrix& matrix)
        {
            osg::Vec4f into;
            for (std::uint32_t column = 0; column < 4; ++column)
                for (std::uint32_t at = 0; at < 4; ++at)
                    into[column] += row[at] * matrix[at][column];
            return into;
        }

        /// Where the trace shows `offset` from an eye: `uv` of the ray that meets it, y down, by solving `rayAcross`.
        osg::Vec2f shownAt(const Shaders::Basis& basis, const osg::Vec3f& offset)
        {
            const float ahead = offset * basis.mForward;
            return osg::Vec2f((offset * basis.mRight) / basis.mRight.length2() / ahead + basis.mCentre.x(),
                -(offset * basis.mUp) / basis.mUp.length2() / ahead + basis.mCentre.y());
        }

        osg::Vec4f clipOf(const Shaders::Basis& basis, const osg::Vec3f& offset)
        {
            const osg::Vec2f uv = shownAt(basis, offset);
            const float ahead = offset * basis.mForward;
            return osg::Vec4f(uv.x() * ahead, -uv.y() * ahead, sUpscaleNear, ahead);
        }

        void expectNear(const osg::Vec4f& found, const osg::Vec4f& meant, const float within)
        {
            for (std::uint32_t at = 0; at < 4; ++at)
                EXPECT_NEAR(found[at], meant[at], within) << at;
        }

        /// **The matrices are the trace's own projection**: a point the ray through (0.4, -0.3) meets 800 units ahead
        /// stands at (0.4, 0.3) of the clip space, y up, its depth the near plane over the distance ahead, as
        /// `upscaleDepth` writes it; and the inverse brings it back to its place along the eye's right, up and forward.
        /// A centre a script moved goes with it.
        TEST(RtxGenerationCameraTest, theClipSpaceIsTheTracesOwn)
        {
            Shaders::Basis basis = eye(osg::Vec3f(1.0f, 2.0f, -0.4f));
            for (const osg::Vec2f& centre : { osg::Vec2f(), osg::Vec2f(0.2f, -0.1f) })
            {
                basis.mCentre = centre;
                const GenerationCamera camera = generationCameraOf(basis, osg::Vec3f(1, 2, 3), nullptr, osg::Vec3f());

                const osg::Vec3f offset
                    = (basis.mForward + basis.mRight * (0.4f - centre.x()) - basis.mUp * (-0.3f - centre.y())) * 800.0f;
                const osg::Vec4f view(offset * camera.mRight, offset * camera.mUp, offset * camera.mForward, 1.0f);
                const osg::Vec4f clip = times(view, camera.mViewToClip);
                EXPECT_NEAR(clip.x() / clip.w(), 0.4f, 1e-5f);
                EXPECT_NEAR(clip.y() / clip.w(), 0.3f, 1e-5f);
                EXPECT_NEAR(clip.z() / clip.w(), sUpscaleNear / 800.0f, 1e-8f);
                expectNear(times(clip, camera.mClipToView), view, 1e-2f);
                EXPECT_EQ(camera.mPosition, osg::Vec3f(1, 2, 3));
            }
        }

        /// **A still point this frame shows is taken to where the frame before showed it, and back**: the eye turned
        /// and moved 30 units, which is the motion the trace's vectors state for it.
        TEST(RtxGenerationCameraTest, theFrameBeforeIsReachedThroughTheEyesMotion)
        {
            const Shaders::Basis now = eye(osg::Vec3f(1.0f, 2.0f, -0.4f));
            const Shaders::Basis before = eye(osg::Vec3f(1.1f, 1.9f, -0.35f));
            const osg::Vec3f moved(20.0f, -20.0f, 10.0f);
            const GenerationCamera camera = generationCameraOf(now, osg::Vec3f(), &before, moved);

            const osg::Vec3f offset = (now.mForward + now.mRight * 0.2f + now.mUp * 0.6f) * 500.0f;
            const osg::Vec4f here = clipOf(now, offset);
            const osg::Vec4f there = clipOf(before, offset + moved);
            expectNear(times(here, camera.mClipToPrevious), there, 1e-2f);
            expectNear(times(there, camera.mPreviousToClip), here, 1e-2f);
        }

        /// A frame with none before it stands where it stood, and the eye is stated as NGX asks it: unit axes, the
        /// angle from top to bottom, and the width over the height.
        TEST(RtxGenerationCameraTest, theEyeIsStatedInUnitAxesAndAnAngle)
        {
            const GenerationCamera camera
                = generationCameraOf(eye(osg::Vec3f(0.0f, 1.0f, 0.0f)), osg::Vec3f(), nullptr, osg::Vec3f(5, 5, 5));
            const osg::Vec4f any(1.0f, 2.0f, 3.0f, 4.0f);
            EXPECT_EQ(times(any, camera.mClipToPrevious), any);
            EXPECT_EQ(times(any, camera.mPreviousToClip), any);
            EXPECT_NEAR(camera.mRight.length(), 1.0f, 1e-6f);
            EXPECT_NEAR(camera.mUp.length(), 1.0f, 1e-6f);
            EXPECT_NEAR(camera.mFieldOfView, 2.0f * std::atan(0.5f), 1e-6f);
            EXPECT_NEAR(camera.mAspect, 16.0f / 9.0f, 1e-5f);
        }
    }
}

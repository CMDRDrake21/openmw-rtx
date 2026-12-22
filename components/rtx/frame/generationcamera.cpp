#include "generationcamera.hpp"

#include <cassert>
#include <cmath>
#include <cstddef>

#include <osg/Vec3d>

#include "upscale.hpp"

namespace Rtx
{
    namespace
    {
        /// In doubles, because two of these multiplied out differ by what the eye moved in a frame.
        using Matrix = std::array<std::array<double, 4>, 4>;

        Matrix product(const Matrix& a, const Matrix& b)
        {
            Matrix into{};
            for (std::size_t row = 0; row < 4; ++row)
                for (std::size_t column = 0; column < 4; ++column)
                    for (std::size_t at = 0; at < 4; ++at)
                        into[row][column] += a[row][at] * b[at][column];
            return into;
        }

        GenerationMatrix narrowed(const Matrix& matrix)
        {
            GenerationMatrix into{};
            for (std::size_t row = 0; row < 4; ++row)
                for (std::size_t column = 0; column < 4; ++column)
                    into[row][column] = static_cast<float>(matrix[row][column]);
            return into;
        }

        /// A basis taken apart: unit axes, and the half extents its two carried.
        struct Eye
        {
            explicit Eye(const Shaders::Basis& basis)
                : mRight(basis.mRight)
                , mUp(basis.mUp)
                , mForward(basis.mForward)
                , mHalfWidth(mRight.normalize())
                , mHalfHeight(mUp.normalize())
                , mAcross(basis.mCentre.x())
                , mDown(basis.mCentre.y())
            {
                assert(mHalfWidth > 0.0 && "an eye with no width");
                assert(mHalfHeight > 0.0 && "an eye with no height");
            }

            /// `rayAt` read the other way: across is a view's x over the half width and its depth, past the centre, and
            /// up is down turned round.
            Matrix toClip() const
            {
                const double near = sUpscaleNear;
                return Matrix{ {
                    { 1.0 / mHalfWidth, 0.0, 0.0, 0.0 },
                    { 0.0, 1.0 / mHalfHeight, 0.0, 0.0 },
                    { mAcross, -mDown, 0.0, 1.0 },
                    { 0.0, 0.0, near, 0.0 },
                } };
            }

            Matrix fromClip() const
            {
                const double near = sUpscaleNear;
                return Matrix{ {
                    { mHalfWidth, 0.0, 0.0, 0.0 },
                    { 0.0, mHalfHeight, 0.0, 0.0 },
                    { 0.0, 0.0, 0.0, 1.0 / near },
                    { -mAcross * mHalfWidth, mDown * mHalfHeight, 1.0, 0.0 },
                } };
            }

            /// Off a point stated from an eye that stands `from` away from this one, along the world's axes.
            Matrix toView(const osg::Vec3d& from) const
            {
                return Matrix{ {
                    { mRight.x(), mUp.x(), mForward.x(), 0.0 },
                    { mRight.y(), mUp.y(), mForward.y(), 0.0 },
                    { mRight.z(), mUp.z(), mForward.z(), 0.0 },
                    { from * mRight, from * mUp, from * mForward, 1.0 },
                } };
            }

            /// To a point stated from an eye this one stands `from` away from.
            Matrix fromView(const osg::Vec3d& from) const
            {
                return Matrix{ {
                    { mRight.x(), mRight.y(), mRight.z(), 0.0 },
                    { mUp.x(), mUp.y(), mUp.z(), 0.0 },
                    { mForward.x(), mForward.y(), mForward.z(), 0.0 },
                    { from.x(), from.y(), from.z(), 1.0 },
                } };
            }

            osg::Vec3d mRight;
            osg::Vec3d mUp;
            osg::Vec3d mForward;
            double mHalfWidth;
            double mHalfHeight;
            double mAcross;
            double mDown;
        };

        constexpr GenerationMatrix sOne{ {
            { 1.0f, 0.0f, 0.0f, 0.0f },
            { 0.0f, 1.0f, 0.0f, 0.0f },
            { 0.0f, 0.0f, 1.0f, 0.0f },
            { 0.0f, 0.0f, 0.0f, 1.0f },
        } };
    }

    GenerationCamera generationCameraOf(const Shaders::Basis& basis, const osg::Vec3f& position,
        const Shaders::Basis* const before, const osg::Vec3f& eyeMotion)
    {
        const Eye now(basis);
        GenerationCamera camera{
            .mViewToClip = narrowed(now.toClip()),
            .mClipToView = narrowed(now.fromClip()),
            .mClipToPrevious = sOne,
            .mPreviousToClip = sOne,
            .mPosition = position,
            .mRight = osg::Vec3f(now.mRight),
            .mUp = osg::Vec3f(now.mUp),
            .mForward = osg::Vec3f(now.mForward),
            .mFieldOfView = static_cast<float>(2.0 * std::atan(now.mHalfHeight)),
            .mAspect = static_cast<float>(now.mHalfWidth / now.mHalfHeight),
        };
        if (before == nullptr)
            return camera;

        // A point `p` from this eye stands `p + moved` from the one before: both ends of the motion the trace's own
        // vectors are of.
        const Eye then(*before);
        const osg::Vec3d moved(eyeMotion);
        const osg::Vec3d none;
        camera.mClipToPrevious = narrowed(
            product(product(now.fromClip(), now.fromView(none)), product(then.toView(moved), then.toClip())));
        camera.mPreviousToClip = narrowed(
            product(product(then.fromClip(), then.fromView(-moved)), product(now.toView(none), now.toClip())));
        return camera;
    }
}

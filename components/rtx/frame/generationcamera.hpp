#pragma once

#include <array>

#include <osg/Vec3f>

#include <components/rtx/shaders/camera.h>

namespace Rtx
{
    /// A matrix as DLSS Frame Generation reads one: four rows of four, a point a row on its left.
    using GenerationMatrix = std::array<std::array<float, 4>, 4>;

    /// What a frame generator is told of the eye two frames were seen through, off the traced basis and without its
    /// jitter. **The clip space is the one the depth beside it is of** (`upscaleDepth`): reversed, its far plane at
    /// infinity, its near one at `sUpscaleNear`, x to the right and y up, w the distance along the forward. The view
    /// space is the eye's right, up and forward.
    struct GenerationCamera
    {
        GenerationMatrix mViewToClip{};
        GenerationMatrix mClipToView{};

        /// Where a still point this frame shows stood in the frame before, and back: one where there is none before.
        GenerationMatrix mClipToPrevious{};
        GenerationMatrix mPreviousToClip{};

        osg::Vec3f mPosition;

        /// Unit.
        osg::Vec3f mRight;
        osg::Vec3f mUp;
        osg::Vec3f mForward;

        /// The picture's height at the eye, in radians, and its width over its height.
        float mFieldOfView = 0.0f;
        float mAspect = 1.0f;
    };

    /// @param position the eye's place, in the units of `eyeMotion`.
    /// @param before the frame before's basis, or null where this frame has none.
    /// @param eyeMotion how far the eye moved since it (`FrameBefore::mEyeMotion`).
    GenerationCamera generationCameraOf(const Shaders::Basis& basis, const osg::Vec3f& position,
        const Shaders::Basis* before, const osg::Vec3f& eyeMotion);
}

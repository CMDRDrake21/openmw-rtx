#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <osg/Callback>
#include <osg/MatrixTransform>
#include <osg/Node>
#include <osg/NodeVisitor>
#include <osg/ref_ptr>
#include <osgUtil/UpdateVisitor>

#include <components/sceneutil/skeleton.hpp>

namespace
{
    /// Counts the updates that reach the bone it stands on.
    struct Count : osg::NodeCallback
    {
        std::uint32_t mUpdates = 0;

        void operator()(osg::Node* node, osg::NodeVisitor* visitor) override
        {
            ++mUpdates;
            traverse(node, visitor);
        }
    };

    struct SkeletonTest : testing::Test
    {
        osg::ref_ptr<SceneUtil::Skeleton> mSkeleton = new SceneUtil::Skeleton;
        osg::ref_ptr<osg::MatrixTransform> mBone = new osg::MatrixTransform;
        osg::ref_ptr<Count> mCount = new Count;
        std::uint32_t mFrame = 0;

        SkeletonTest()
        {
            mBone->addUpdateCallback(mCount);
            mSkeleton->addChild(mBone);
        }

        /// How many of the next `frames` updates reach the bone.
        std::uint32_t reached(std::uint32_t frames)
        {
            const std::uint32_t before = mCount->mUpdates;
            for (std::uint32_t i = 0; i < frames; ++i)
            {
                osgUtil::UpdateVisitor visitor;
                visitor.setTraversalNumber(++mFrame);
                mSkeleton->accept(visitor);
            }
            return mCount->mUpdates - before;
        }
    };

    TEST_F(SkeletonTest, isPosedOnEveryUpdateByDefault)
    {
        EXPECT_EQ(reached(12), 12u);
    }

    TEST_F(SkeletonTest, isPosedOnOneUpdateInItsStride)
    {
        reached(1);
        mSkeleton->setUpdateStride(3);
        EXPECT_EQ(reached(12), 4u);
        mSkeleton->setUpdateStride(1);
        EXPECT_EQ(reached(12), 12u);
    }

    TEST_F(SkeletonTest, isPosedAtOnceWhereItHasNotBeen)
    {
        mSkeleton->setUpdateStride(100);
        EXPECT_EQ(reached(1), 1u);
        EXPECT_LE(reached(10), 1u);

        mSkeleton->poseNext();
        EXPECT_EQ(reached(1), 1u);

        osg::ref_ptr<osg::MatrixTransform> part = new osg::MatrixTransform;
        mSkeleton->addChild(part);
        EXPECT_EQ(reached(1), 1u);
    }

    TEST_F(SkeletonTest, takesTurnsWithTheOthers)
    {
        std::vector<osg::ref_ptr<SceneUtil::Skeleton>> crowd;
        const osg::ref_ptr<Count> count = new Count;
        for (std::uint32_t i = 0; i < 4; ++i)
        {
            const osg::ref_ptr<osg::MatrixTransform> bone = new osg::MatrixTransform;
            bone->addUpdateCallback(count);
            crowd.push_back(new SceneUtil::Skeleton);
            crowd.back()->addChild(bone);
        }
        const auto update = [&](std::uint32_t frame) {
            const std::uint32_t before = count->mUpdates;
            for (const osg::ref_ptr<SceneUtil::Skeleton>& skeleton : crowd)
            {
                osgUtil::UpdateVisitor visitor;
                visitor.setTraversalNumber(frame);
                skeleton->accept(visitor);
            }
            return count->mUpdates - before;
        };
        EXPECT_EQ(update(1), 4u);
        for (const osg::ref_ptr<SceneUtil::Skeleton>& skeleton : crowd)
            skeleton->setUpdateStride(2);
        for (std::uint32_t frame = 2; frame < 8; ++frame)
            EXPECT_EQ(update(frame), 2u);
    }
}

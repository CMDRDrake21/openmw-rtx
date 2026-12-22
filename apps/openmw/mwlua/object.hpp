#pragma once

#include <cstdint>
#include <stdexcept>
#include <type_traits>

#include <sol/sol.hpp>

#include <apps/openmw/mwworld/ptr.hpp>
#include <components/esm3/cellref.hpp>

#include "dynamicrecords.hpp"

namespace MWLua
{
    // ObjectId is a unique identifier of a game object.
    // It can change only if the order of content files was change.
    using ObjectId = ESM::RefNum;
    inline ObjectId getId(const MWWorld::Ptr& ptr)
    {
        return ptr.getCellRef().getRefNum();
    }

    // Lua scripts can't use MWWorld::Ptr directly, because lifetime of a script can be longer than lifetime of Ptr.
    // `GObject` and `LObject` are intended to be passed to Lua as a userdata.
    // It automatically updates the underlying Ptr when needed.
    //
    // Values, never deleted through a base, so no destructor of theirs is virtual: a script makes thousands of them and
    // of what holds one (a stat, a spell list) a second, and Lua frees a value whose destructor does nothing without
    // queueing it for a finalizer, for which the scripts stood still until every one was found.
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnon-virtual-dtor"
#endif
    class Object : public MWWorld::SafePtr
    {
    public:
        using SafePtr::SafePtr;
        const MWWorld::Ptr& ptr() const
        {
            const MWWorld::Ptr& res = ptrOrEmpty();
            if (res.isEmpty())
                throw std::runtime_error("Object is not available: " + id().toString());
            return res;
        }

        virtual bool isLObject() const { return false; }
        virtual bool isGObject() const { return false; }
        virtual bool isSelfObject() const { return false; }
    };

    // Used only in local scripts
    struct LCell
    {
        MWWorld::CellStore* mStore;
    };
    class LObject : public Object
    {
        using Object::Object;

        bool isLObject() const override { return true; }
    };

    // Used only in global scripts
    struct GCell
    {
        MWWorld::CellStore* mStore;
    };
    class GObject : public Object
    {
        using Object::Object;

        bool isGObject() const override { return true; }
    };
#ifdef __clang__
#pragma clang diagnostic pop
#endif
    static_assert(std::is_trivially_destructible_v<LObject>);
    static_assert(std::is_trivially_destructible_v<GObject>);

    using ObjectIdList = std::shared_ptr<std::vector<ObjectId>>;
    template <typename Obj>
    struct ObjectList
    {
        ObjectIdList mIds;
    };
    using GObjectList = ObjectList<GObject>;
    using LObjectList = ObjectList<LObject>;

    template <typename Obj>
    struct Inventory
    {
        Obj mObj;
    };

    template <typename Obj>
    struct Owner
    {
        Obj mObj;
    };

    // Reuse userdata across equivalent pushes.
    std::int32_t pushCachedObject(lua_State* state, const LObject& value);
    std::int32_t pushCachedObject(lua_State* state, const GObject& value);
    std::int32_t pushCachedObject(lua_State* state, const LCell& value);
    std::int32_t pushCachedObject(lua_State* state, const GCell& value);

    // Forget world-bound cache entries.
    void clearObjectCaches(lua_State* state);
}

namespace sol
{
    namespace stack
    {
        template <>
        struct unqualified_pusher<MWLua::LObject>
        {
            static std::int32_t push(lua_State* state, const MWLua::LObject& value)
            {
                return MWLua::pushCachedObject(state, value);
            }
        };
        template <>
        struct unqualified_pusher<MWLua::GObject>
        {
            static std::int32_t push(lua_State* state, const MWLua::GObject& value)
            {
                return MWLua::pushCachedObject(state, value);
            }
        };
        template <>
        struct unqualified_pusher<MWLua::LCell>
        {
            static std::int32_t push(lua_State* state, const MWLua::LCell& value)
            {
                return MWLua::pushCachedObject(state, value);
            }
        };
        template <>
        struct unqualified_pusher<MWLua::GCell>
        {
            static std::int32_t push(lua_State* state, const MWLua::GCell& value)
            {
                return MWLua::pushCachedObject(state, value);
            }
        };
    }
}

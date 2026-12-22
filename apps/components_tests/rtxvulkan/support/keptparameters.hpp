#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <variant>

#include <gtest/gtest.h>

#include <components/rtxvulkan/upscale/ngx.hpp>

namespace Rtx::Testing
{
    /// NGX's map, kept as what each key was set to and as which type: a key of another type is one NGX never finds.
    class KeptParameters final : public Dlss::Ngx::Parameter
    {
    public:
        // NOLINTNEXTLINE(google-runtime-int): NGX's type
        using Value = std::variant<unsigned long long, float, double, std::uint32_t, std::int32_t, void*>;

        // NOLINTNEXTLINE(google-runtime-int): NGX's type
        void Set(const char* name, unsigned long long value) override { mHeld[name] = value; }
        void Set(const char* name, float value) override { mHeld[name] = value; }
        void Set(const char* name, double value) override { mHeld[name] = value; }
        void Set(const char* name, std::uint32_t value) override { mHeld[name] = value; }
        void Set(const char* name, std::int32_t value) override { mHeld[name] = value; }
        void Set(const char*, Dlss::Ngx::D3D11Resource*) override { FAIL() << "a Direct3D slot"; }
        void Set(const char*, Dlss::Ngx::D3D12Resource*) override { FAIL() << "a Direct3D slot"; }
        void Set(const char* name, void* value) override { mHeld[name] = value; }

        // NOLINTNEXTLINE(google-runtime-int): NGX's type
        Dlss::Ngx::Result Get(const char* name, unsigned long long* value) const override { return get(name, value); }
        Dlss::Ngx::Result Get(const char* name, float* value) const override { return get(name, value); }
        Dlss::Ngx::Result Get(const char* name, double* value) const override { return get(name, value); }
        Dlss::Ngx::Result Get(const char* name, std::uint32_t* value) const override { return get(name, value); }
        Dlss::Ngx::Result Get(const char* name, std::int32_t* value) const override { return get(name, value); }
        Dlss::Ngx::Result Get(const char*, Dlss::Ngx::D3D11Resource**) const override
        {
            return Dlss::Ngx::Result::Failure;
        }
        Dlss::Ngx::Result Get(const char*, Dlss::Ngx::D3D12Resource**) const override
        {
            return Dlss::Ngx::Result::Failure;
        }
        Dlss::Ngx::Result Get(const char* name, void** value) const override { return get(name, value); }

        void Reset() override { mHeld.clear(); }

        std::map<std::string, Value> mHeld;

    private:
        template <class T>
        Dlss::Ngx::Result get(const char* name, T* value) const
        {
            const auto found = mHeld.find(name);
            if (found == mHeld.end() || !std::holds_alternative<T>(found->second))
                return Dlss::Ngx::Result::Failure;
            *value = std::get<T>(found->second);
            return Dlss::Ngx::Result::Success;
        }
    };
}

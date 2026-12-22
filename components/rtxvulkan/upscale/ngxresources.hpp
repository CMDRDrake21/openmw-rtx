#pragma once

#include <string>
#include <string_view>

#include <vulkan/vulkan_core.h>

#include <components/rtxvulkan/device/memory/imageuse.hpp>

#include "ngx.hpp"

namespace Rtx
{
    class Image;
}

/// What every NGX feature this backend makes is handed its images and its keys through.
namespace Rtx::Dlss
{
    /// The layout NGX is documented to read its inputs in, and the one it leaves its output in (the programming
    /// guide's 3.4). Every stage and every access: the evaluation records dispatches, clears and copies of its own
    /// with no barrier ahead of them, so the barriers either side stand for whatever it does, a
    /// `vkCmdClearColorImage` of the output among it (the validation layers' synchronization check found it on
    /// 310.9.16).
    inline constexpr ImageUse sNgxRead{ VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        VK_ACCESS_2_MEMORY_READ_BIT };
    inline constexpr ImageUse sNgxWrite{ VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };

    std::string resultText(Ngx::Result result);

    /// `image` whole, as NGX takes a colour image.
    Ngx::Resource viewOf(const Image& image, bool readWrite);

    /// A parameter map NGX hands out, destroyed with this: `make` is the call that allocates it,
    /// `GetCapabilityParameters` or `AllocateParameters`.
    class ParameterMap
    {
    public:
        /// Throws `UpscalerRefused` naming `what` where NGX makes none.
        ParameterMap(const Ngx::Api& api, Ngx::Result (*make)(Ngx::Parameter**), std::string_view what);
        ~ParameterMap() { mApi.DestroyParameters(mMap); }

        ParameterMap(const ParameterMap&) = delete;
        ParameterMap& operator=(const ParameterMap&) = delete;

        Ngx::Parameter& get() const { return *mMap; }

    private:
        const Ngx::Api& mApi;
        Ngx::Parameter* mMap = nullptr;
    };
}

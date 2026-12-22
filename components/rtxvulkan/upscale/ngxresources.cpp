#include "ngxresources.hpp"

#include <cstdint>
#include <format>

#include <components/rtx/common/error.hpp>
#include <components/rtxvulkan/device/memory/image.hpp>

namespace Rtx::Dlss
{
    std::string resultText(const Ngx::Result result)
    {
        return std::format("NGX result {:#x}", static_cast<std::uint32_t>(result));
    }

    Ngx::Resource viewOf(const Image& image, const bool readWrite)
    {
        Ngx::Resource resource{};
        resource.Content.ImageView.ImageView = image.getView();
        resource.Content.ImageView.Image = image.getHandle();
        resource.Content.ImageView.SubresourceRange = VkImageSubresourceRange{ .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1 };
        resource.Content.ImageView.Format = image.getFormat();
        resource.Content.ImageView.Width = image.getWidth();
        resource.Content.ImageView.Height = image.getHeight();
        resource.Type = Ngx::ResourceKind::ImageView;
        resource.ReadWrite = readWrite;
        return resource;
    }

    ParameterMap::ParameterMap(
        const Ngx::Api& api, Ngx::Result (*const make)(Ngx::Parameter**), const std::string_view what)
        : mApi(api)
    {
        const Ngx::Result made = make(&mMap);
        if (Ngx::failed(made) || mMap == nullptr)
            throw UpscalerRefused(std::format("NVIDIA DLSS could not make NGX's {}: {}", what, resultText(made)));
    }
}

#include "dlss.hpp"

#include <Windows.h>

namespace DlssLibrary
{
    namespace
    {
        constexpr Download sDownload{
            .mUrl = "https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlssd.dll",
            .mFileName = "nvngx_dlssd.dll",
            .mSha256 = "b49435ae346f227feafe7bbe937d88277ea0ee7323975ec06488f377fdb46cee",
            .mBytes = 48343664,
        };
        static_assert(sDownload.mUrl.find(sVersion) != std::string_view::npos, "a download of another release");

        constexpr Download sGenerationDownload{
            .mUrl = "https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlssg.dll",
            .mFileName = "nvngx_dlssg.dll",
            .mSha256 = "8d59d49b36410dd6b62fef2503a5871d347415bd85d943fa0848563a95dd50c7",
            .mBytes = 7506544,
        };
        static_assert(
            sGenerationDownload.mUrl.find(sVersion) != std::string_view::npos, "a download of another release");

        /// The download's name, as the system spells a file name: Ray Reconstruction's library, and not
        /// Super Resolution's `nvngx_dlss.dll` or frame generation's `nvngx_dlssg.dll`.
        constexpr const wchar_t* sLibraryName = L"nvngx_dlssd.dll";
        constexpr const wchar_t* sGenerationName = L"nvngx_dlssg.dll";
    }

    Download download()
    {
        return sDownload;
    }

    Download generationDownload()
    {
        return sGenerationDownload;
    }

    bool isFeatureLibrary(const std::filesystem::path& fileName)
    {
        // A file name on Windows is the same file in any case, and NGX's load finds it so.
        return CompareStringOrdinal(fileName.c_str(), -1, sLibraryName, -1, TRUE) == CSTR_EQUAL;
    }

    bool isGenerationLibrary(const std::filesystem::path& fileName)
    {
        return CompareStringOrdinal(fileName.c_str(), -1, sGenerationName, -1, TRUE) == CSTR_EQUAL;
    }
}

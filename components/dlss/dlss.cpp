#include "dlss.hpp"

#include <algorithm>
#include <optional>
#include <system_error>
#include <vector>

#include <components/platform/folder.hpp>

namespace DlssLibrary
{
    Folders foldersIn(const std::filesystem::path& userLocalData, const std::filesystem::path& game)
    {
        return Folders{ .mRuntime = userLocalData.empty() ? std::filesystem::path() : userLocalData / "dlss",
            .mGame = game };
    }

    namespace
    {
        bool holdsAny(const std::filesystem::path& directory, bool (*const names)(const std::filesystem::path&))
        {
            if (directory.empty())
                return false;

            const std::optional<std::vector<std::filesystem::directory_entry>> entries
                = Platform::listFolder(directory);
            return entries.has_value()
                && std::ranges::any_of(*entries, [names](const std::filesystem::directory_entry& entry) {
                       std::error_code error;
                       return entry.is_regular_file(error) && names(entry.path().filename());
                   });
        }
    }

    bool installedIn(const Folders& folders)
    {
        return holdsAny(folders.mRuntime, isFeatureLibrary) || holdsAny(folders.mGame, isFeatureLibrary);
    }

    bool generationInstalledIn(const Folders& folders)
    {
        return holdsAny(folders.mRuntime, isGenerationLibrary) || holdsAny(folders.mGame, isGenerationLibrary);
    }
}

//
// Created by Limo on 09/06/2026.
//

#include "IconParser.hpp"

#include <cstdio>
#include <filesystem>
#include <vector>

#include "toml++/impl/node_view.hpp"
#include "toml++/impl/value.hpp"
#include "sdk/SoftObjectHelpers.hpp"
#include "util/Finders.hpp"
#include "util/Log.hpp"
#include "util/RegistryHelper.hpp"
#include "UnrealDef.hpp"
#include "UtfN.hpp"

#include <Helpers/String.hpp>
#include <UE4SSProgram.hpp>

namespace fs = std::filesystem;

using namespace RC;
using namespace Unreal;

namespace {

fs::path NormalizeRel(std::string rel)
{
    for (char& c : rel) {
        if (c == '\\')
            c = '/';
    }
    return fs::path(rel);
}

bool CrtCanOpen(const fs::path& path)
{
    const auto narrow = path.string();
    if (FILE* file = std::fopen(narrow.c_str(), "rb")) {
        std::fclose(file);
        return true;
    }
    return false;
}

fs::path ResolveExistingFile(const std::vector<fs::path>& candidates)
{
    auto& program = UE4SSProgram::get_program();
    for (auto candidate : candidates) {
        try {
            auto path = program.make_compatible_path(candidate);
            if (fs::exists(path) && fs::is_regular_file(path) && CrtCanOpen(path))
                return path;
        } catch (...) {
        }

        try {
            if (!candidate.is_absolute())
                candidate = fs::absolute(candidate);
            if (fs::exists(candidate) && fs::is_regular_file(candidate) && CrtCanOpen(candidate))
                return candidate;
        } catch (...) {
        }
    }
    return {};
}

std::string IconObjectNameFromPath(const fs::path& path)
{
    auto stem = path.stem().string();
    if (stem.empty())
        stem = "SDFIcon";
    return stem;
}

} // namespace

void IconParser::parseInternal(std::string content, const std::string &modName) {
    // Default Icon
    if (content == "DEFAULT") {
        texture = Finders::searchTexture("T_DefaultImage");
        result = texture ? Success : FailedMessage;
        if (!texture)
            errorMessage = "Could not find default texture T_DefaultImage";
        return;
    }

    // Copy Item Icon
    if (content.starts_with("ITEM ")) {
        if (const auto item = Finders::searchItem(content.substr(5)); item == nullptr) {
            errorMessage = "Could not find item: " + content.substr(5);
            result = FailedMessage;
        } else {
            // Soft-ref only — never LoadAsset_Blocking ItemType thumbnails (Proton crash).
            texture = item->GetThumbnailLoaded();
            result = texture ? Success : FailedMessage;
            if (!texture)
                errorMessage = "Item has no loaded thumbnail: " + content.substr(5);
        }
        return;
    }

    if (content.starts_with("PATH ")) {
        const auto widePath = UtfN::StringToWString(content.substr(5));
        auto* ptr = RC::UObjectGlobals::StaticFindObject(nullptr, nullptr, widePath.c_str());
        if (!ptr)
            ptr = SoftObjectHelpers::LoadBySoftPath(widePath);
        if (!ptr) {
            errorMessage = "Could not find texture: " + content.substr(5);
            result = FailedMessage;
        } else {
            texture = reinterpret_cast<UTexture2D*>(ptr);
            result = Success;
        }
        return;
    }

    // Load From File
    if (content.starts_with("FILE ")) {
        content = content.substr(5);

        std::string rel;
        enum class BaseKind { Mod, Sdf, Ue4ss } kind;
        if (content.starts_with("MOD ")) {
            rel = content.substr(4);
            kind = BaseKind::Mod;
        } else if (content.starts_with("SDF ")) {
            rel = content.substr(4);
            kind = BaseKind::Sdf;
        } else if (content.starts_with("UE4SS ")) {
            rel = content.substr(6);
            kind = BaseKind::Ue4ss;
        } else {
            errorMessage = "File has invalid base location identifier. Available: MOD, SDF, UE4SS";
            result = FailedMessage;
            return;
        }

        const fs::path relPath = NormalizeRel(rel);

        // Prefer the cooked icon from the mod's pak (/Game/Mods/<Mod>/Icons/T_*): the inventory
        // UI streams it by soft path like any vanilla icon. PNG import below is the fallback.
        if (kind == BaseKind::Mod) {
            if (auto* cooked = RegistryHelper::TryLoadCookedModIcon(modName, IconObjectNameFromPath(relPath))) {
                texture = cooked;
                result = Success;
                RegistryHelper::RegisterCustomIcon(cooked, IconObjectNameFromPath(relPath));
                Log::Normal(
                    "Using cooked icon {} soft={}",
                    IconObjectNameFromPath(relPath),
                    UtfN::WStringToString(texture->GetPathName()));
                return;
            }
        }

        auto& program = UE4SSProgram::get_program();
        const fs::path modsDir = to_string(program.get_mods_directory());
        const fs::path workingDir = to_string(program.get_working_directory());

        std::vector<fs::path> candidates;
        switch (kind) {
        case BaseKind::Mod:
            candidates = {
                fs::path("ue4ss") / "Mods" / modName / relPath,
                modsDir / modName / relPath,
                workingDir / "Mods" / modName / relPath,
                fs::path("Mods") / modName / relPath,
            };
            break;
        case BaseKind::Sdf:
            candidates = {
                fs::path("ue4ss") / "Mods" / modName / "SDF" / relPath,
                modsDir / modName / "SDF" / relPath,
                workingDir / "Mods" / modName / "SDF" / relPath,
                fs::path("Mods") / modName / "SDF" / relPath,
            };
            break;
        case BaseKind::Ue4ss:
            candidates = {
                fs::path("ue4ss") / relPath,
                workingDir / relPath,
                fs::path(".") / relPath,
            };
            break;
        }

        const fs::path actualPath = ResolveExistingFile(candidates);
        if (actualPath.empty()) {
            errorMessage = "Could not find file: " + (candidates.empty() ? rel : candidates.front().string());
            result = FailedMessage;
            return;
        }

        // Upstream SDF import: ImportFileAsTexture2D and use the texture as-is.
        const auto fileName = FString(absolute(actualPath).wstring().c_str());
        auto* imported = UKismetRenderingLibrary::DefaultObject()->InvokeImportFileAsTexture2D(nullptr, fileName);
        if (imported == nullptr) {
            errorMessage = "Could not read file: " + actualPath.string();
            result = FailedMessage;
            return;
        }

        // Inventory slots load Thumbnail by soft path; /Engine/Transient can't be loaded by
        // path, so the slot drew white. Rename under a loaded /Game package (stable name,
        // reused on LoadMap re-apply) and root it so GC keeps it.
        const std::string nameFromFile = IconObjectNameFromPath(actualPath);
        texture = RegistryHelper::MakePersistentIconTexture(imported, nameFromFile);
        result = Success;
        Log::Normal(
            "Imported icon {} from {} soft={}",
            nameFromFile,
            actualPath.string(),
            UtfN::WStringToString(texture->GetPathName()));
        return;
    }

    errorMessage = "Invalid path: " + content;
    result = FailedMessage;
}

IconParser::IconParser(const toml::node_view<const toml::node> node, const std::string& modName)
    : texture(nullptr), result(FailedUnexpected) {

    if (!node.is_string()) {
        result = InvalidToml;
        return;
    }
    parseInternal(node.as_string()->get(), modName);
}

IconParser::IconParser(const std::string &content, const std::string &modName)
    : texture(nullptr), result(FailedUnexpected) {
    parseInternal(content, modName);
}

IconParseResult IconParser::getResult() const {
    return result;
}

std::string IconParser::getErrorMessage() const {
    return errorMessage;
}

UTexture2D* IconParser::getTexture() const {
    return texture;
}

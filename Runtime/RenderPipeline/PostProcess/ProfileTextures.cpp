#include "pch.h"

#include "RenderPipeline/PostProcess/ProfileTextures.h"

#include <array>

#include "Core/ResourceDirectory.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ColorLookup.h"
#include "RenderPipeline/Volume/VolumeProfile.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // FilmGrainLookup の 0〜9 に対応する、同梱のノイズのファイル名（Runtime/Resources/PostProcess/FilmGrain/）。
        constexpr std::array<const char*, 10> GRAIN_FILE_NAMES = {
            "Thin1.png",   "Thin2.png",   "Medium1.png", "Medium2.png", "Medium3.png",
            "Medium4.png", "Medium5.png", "Medium6.png", "Large01.png", "Large02.png"};

        template <typename T> const T* FindComponent(const VolumeProfile& profile)
        {
            const auto found = profile.Find(VolumeComponentRegistry::Get().FindRequired(typeid(T)));
            return found ? static_cast<const T*>(&found->get()) : nullptr;
        }
    }

    std::vector<MaterialTextureUse> ListTextures(const VolumeProfile& profile)
    {
        std::vector<MaterialTextureUse> uses;
        const auto add = [&uses](const AssetRef& reference, bool is_srgb) {
            if (reference.guid != Guid{})
            {
                uses.push_back({.reference = reference, .is_srgb = is_srgb});
            }
        };
        if (const ColorLookup* lookup = FindComponent<ColorLookup>(profile))
        {
            add(lookup->texture.value, false);
        }
        if (const Bloom* bloom = FindComponent<Bloom>(profile))
        {
            add(bloom->dirt_texture.value, true);
        }
        if (const FilmGrain* grain = FindComponent<FilmGrain>(profile);
            grain != nullptr && grain->type.value == FilmGrainLookup::Custom)
        {
            add(grain->texture.value, false);
        }
        return uses;
    }

    std::filesystem::path GetFilmGrainTexturePath(FilmGrainLookup type)
    {
        const auto index = static_cast<size_t>(type);
        const std::filesystem::path directory = GetResourceDirectory();
        if (index >= GRAIN_FILE_NAMES.size() || directory.empty())
        {
            return {};
        }
        return directory / "PostProcess" / "FilmGrain" / GRAIN_FILE_NAMES[index];
    }

    std::filesystem::path GetFilmGrainTexturePath(const VolumeProfile& profile)
    {
        const FilmGrain* grain = FindComponent<FilmGrain>(profile);
        return grain == nullptr ? std::filesystem::path() : GetFilmGrainTexturePath(grain->type.value);
    }
}

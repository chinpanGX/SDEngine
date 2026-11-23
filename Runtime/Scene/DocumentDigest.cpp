#include "pch.h"
#include "Scene/DocumentDigest.h"

#include "Core/Assert.h"

namespace SDEngine::Scene
{
    DocumentDigestRegistry::DocumentDigestRegistry()
    {
        this->reference_fields.push_back({.component = "Volume", .field = "profile", .kind = "VolumeProfile"});
    }

    void DocumentDigestRegistry::Register(std::string kind, DigestFunction function)
    {
        Check(!this->HasKind(kind), "同じ種類のドキュメントの digest を 2 回登録した");
        this->entries.push_back({.kind = std::move(kind), .function = std::move(function)});
    }

    void DocumentDigestRegistry::RegisterReferenceField(ReferenceField field)
    {
        this->reference_fields.push_back(std::move(field));
    }

    bool DocumentDigestRegistry::HasKind(std::string_view kind) const
    {
        return std::ranges::any_of(this->entries, [kind](const Entry& entry) { return entry.kind == kind; });
    }

    std::span<const DocumentDigestRegistry::ReferenceField> DocumentDigestRegistry::GetReferenceFields() const noexcept
    {
        return this->reference_fields;
    }

    std::optional<uint64_t> DocumentDigestRegistry::Find(std::string_view kind, std::string_view guid) const
    {
        for (const Entry& entry : this->entries)
        {
            if (entry.kind == kind)
            {
                return entry.function(guid);
            }
        }
        return std::nullopt;
    }
}

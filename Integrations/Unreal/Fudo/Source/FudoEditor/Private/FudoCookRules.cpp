// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoCookRules.h"

#include "Settings/FudoSettings.h"

namespace FudoCookRules
{
void AddPackages(UE::Cook::ICookInfo& /*cookInfo*/, TArray<UE::Cook::FPackageCookRule>& rules)
{
    const UFudoSettings& settings = *GetDefault<UFudoSettings>();
    if (settings.MaterialsTable.IsNull())
    {
        return;
    }
    UE::Cook::FPackageCookRule& rule = rules.AddDefaulted_GetRef();
    rule.PackageName = settings.MaterialsTable.ToSoftObjectPath().GetLongPackageFName();
    rule.InstigatorName = TEXT("Fudo materials table");
    rule.CookRule = UE::Cook::EPackageCookRule::AddToCook;
}
} // namespace FudoCookRules

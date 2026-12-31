// SPDX-License-Identifier: MPL-2.0
using UnrealBuildTool;

public class CharacterRuntime : ModuleRules
{
    public CharacterRuntime(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "CharacterCore" });
    }
}

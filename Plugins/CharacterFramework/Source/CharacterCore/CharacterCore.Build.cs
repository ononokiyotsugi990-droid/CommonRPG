// SPDX-License-Identifier: MPL-2.0
using UnrealBuildTool;

public class CharacterCore : ModuleRules
{
    public CharacterCore(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject" });
        PrivateDependencyModuleNames.Add("Json");
    }
}

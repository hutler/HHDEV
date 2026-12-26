using UnrealBuildTool;

public class HeelLab : ModuleRules
{
    public HeelLab(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        OptimizeCode = CodeOptimization.Always;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "PhysicsCore" });
        PrivateDependencyModuleNames.AddRange(new[] { "HHDEVRuntime", "ProceduralMeshComponent", "Json", "InputCore" });
        RuntimeDependencies.Add("$(ProjectDir)/Profiles/...", StagedFileType.NonUFS);
    }
}

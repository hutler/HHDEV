#include "HeelLabMode.h"
#include "HeelStand.h"

#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, HeelLab, "HeelLab");

namespace
{
    constexpr auto BaseDir = TEXT("/Game/Characters/Mannequins/");
    const FName Joints[] = { TEXT("root"), TEXT("pelvis"), TEXT("thigh_l"), TEXT("calf_l"),
        TEXT("foot_l"), TEXT("ball_l"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r") };

    bool SaveReport(const TCHAR* Name, const FString& Data)
    {
        return FFileHelper::SaveStringToFile(Data, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Baseline"), Name),
            FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    }
}

AHeelLabMode::AHeelLabMode()
{
    PrimaryActorTick.bCanEverTick = true;
    DefaultPawnClass = nullptr;
    HUDClass = AHeelHud::StaticClass();
}

void AHeelLabMode::StopLab(const TCHAR* Error)
{
    Rate = 0;
    if (Error)
    {
        UE_LOG(LogTemp, Error, TEXT("HeelLab failed: %s"), Error);
    }
    else
    {
        UE_LOG(LogTemp, Display, TEXT("HeelLab baseline OK"));
    }
    FPlatformMisc::RequestExitWithStatus(false, Error ? 1 : 0);
}

void AHeelLabMode::StartPlay()
{
    Super::StartPlay();
    if (!FParse::Param(FCommandLine::Get(), TEXT("HeelBaseline")))
    {
        Stand = MakeShared<FHeelStand>();
        Stand->Start(GetWorld());
        return;
    }
    const bool bMeasure = FParse::Param(FCommandLine::Get(), TEXT("HeelBaseline")) && !GIsEditor;
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    USkeletalMesh* Quinn = LoadObject<USkeletalMesh>(nullptr,
        *(FString(BaseDir) + TEXT("Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple")));
    Walk = LoadObject<UAnimSequence>(nullptr,
        *(FString(BaseDir) + TEXT("Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd.MF_Unarmed_Walk_Fwd")));
    if (!Cube || !Quinn || !Walk || Walk->GetPlayLength() <= 0)
    {
        if (bMeasure) StopLab(TEXT("Missing template resources"));
        return;
    }

    AStaticMeshActor* Plate = GetWorld()->SpawnActor<AStaticMeshActor>();
    UStaticMeshComponent* FloorMesh = Plate->GetStaticMeshComponent();
    FloorMesh->SetMobility(EComponentMobility::Movable);
    FloorMesh->SetStaticMesh(Cube);
    FloorMesh->SetWorldScale3D(FVector(10, 4, 0.1));
    FloorMesh->SetWorldLocation(FVector(0, 0, -5));
    FloorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PlateMaterial = NewObject<UPhysicalMaterial>(this, TEXT("HeelLabPlate"));
    UBoxComponent* Box = NewObject<UBoxComponent>(Plate);
    Box->InitBoxExtent(FVector(500, 200, 5));
    Box->SetWorldLocation(FVector(0, 0, -5));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->SetPhysMaterialOverride(PlateMaterial);
    Box->RegisterComponent();

    Body = GetWorld()->SpawnActor<ASkeletalMeshActor>()->GetSkeletalMeshComponent();
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Body->SetSkeletalMeshAsset(Quinn);
    Body->SetWorldRotation(FRotator(0, -90, 0));
    Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Body->PlayAnimation(Walk, true);
    if (!bMeasure) return;
    Body->SetComponentTickEnabled(false);

    const FReferenceSkeleton& Ref = Quinn->GetRefSkeleton();
    FString Bones(TEXT("bone,parent,local_x_mm,local_y_mm,local_z_mm,qx,qy,qz,qw,component_x_mm,component_y_mm,component_z_mm,length_mm\n"));
    Frames = TEXT("hz,frame,time_s,dt_s,origin_x_mm,hit_z_mm,material,read_us");
    for (const FName& Bone : Joints)
    {
        const int32 Idx = Ref.FindBoneIndex(Bone);
        if (Idx == INDEX_NONE) return StopLab(TEXT("Unexpected rig"));
        const FTransform Local = Ref.GetRefBonePose()[Idx];
        FTransform CS = Local;
        const int32 Parent = Ref.GetParentIndex(Idx);
        for (int32 I = Parent; I != INDEX_NONE; I = Ref.GetParentIndex(I)) CS *= Ref.GetRefBonePose()[I];
        const FVector L = Local.GetLocation() * 10, P = CS.GetLocation() * 10;
        const FQuat Q = Local.GetRotation();
        Bones += FString::Printf(TEXT("%s,%s,%.5f,%.5f,%.5f,%.8f,%.8f,%.8f,%.8f,%.5f,%.5f,%.5f,%.5f\n"),
            *Bone.ToString(), Parent == INDEX_NONE ? TEXT("-") : *Ref.GetBoneName(Parent).ToString(),
            L.X, L.Y, L.Z, Q.X, Q.Y, Q.Z, Q.W, P.X, P.Y, P.Z, L.Size());
        const FString Name = Bone.ToString();
        Frames += FString::Printf(TEXT(",%s_x_mm,%s_y_mm,%s_z_mm,%s_angle_deg"), *Name, *Name, *Name, *Name);
    }
    Frames += TEXT("\n");
    FString Clips(TEXT("clip,length_s,root_motion_enabled,net_root_mm\n"));
    for (const TCHAR* Path : { TEXT("MM_Idle"), TEXT("Walk/MF_Unarmed_Walk_Fwd"), TEXT("Jog/MF_Unarmed_Jog_Fwd"),
        TEXT("Jump/MM_Dash"), TEXT("Jump/MM_Jump"), TEXT("Jump/MM_Land") })
    {
        const FString Package = FString(BaseDir) + TEXT("Anims/Unarmed/") + Path;
        UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr, *(Package + TEXT(".") + FPaths::GetCleanFilename(Package)));
        if (!Clip) return StopLab(TEXT("Missing control animation"));
        const double Length = Clip->GetPlayLength();
        const FTransform Delta = Clip->ExtractRootMotionFromRange(0., Length, FAnimExtractContext(0., true));
        Clips += FString::Printf(TEXT("%s,%.6f,%d,%.5f\n"), Path, Length, Clip->HasRootMotion() ? 1 : 0, Delta.GetLocation().Size() * 10);
    }
    if (!SaveReport(TEXT("rig.csv"), Bones) || !SaveReport(TEXT("clips.csv"), Clips)) return StopLab(TEXT("Cannot save rig"));
    if (!FParse::Value(FCommandLine::Get(), TEXT("FPS="), Rate) || (Rate != 30 && Rate != 60 && Rate != 120))
        return StopLab(TEXT("Pass -UseFixedTimeStep -fps=30, 60 or 120"));
    Sample = -Rate;
}

void AHeelLabMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (Stand) { Stand->Tick(DeltaSeconds); return; }
    if (Rate == 0) return;
    // One warm-up second per rate, then 2 s including both endpoints.
    const double T = double(Sample) / Rate;
    // The local walk clip travels 450 cm in 1.5 s. Apply that speed once.
    const double X = -300.0 + 300.0 * FMath::Max(T, 0.);
    Body->SetWorldLocation(FVector(X, 0, 0));
    Body->SetPosition(float(FMath::Fmod(FMath::Max(T, 0.), double(Walk->GetPlayLength()))), false);
    Body->TickAnimation(0.f, false);
    Body->RefreshBoneTransforms();
    const double Start = FPlatformTime::Seconds();
    const TArrayView<const FTransform> Local = Body->GetBoneSpaceTransformsView();
    const auto& CS = Body->GetComponentSpaceTransforms();
    const auto& Ref = Body->GetSkeletalMeshAsset()->GetRefSkeleton();
    FCollisionQueryParams Params;
    Params.bReturnPhysicalMaterial = true;
    FHitResult Hit;
    const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, FVector(X,0,25), FVector(X,0,-35), ECC_Visibility, Params);
    const double ReadUs = (FPlatformTime::Seconds() - Start) * 1.e6;
    if (Sample >= 0)
    {
        if (!bHit || Hit.PhysMaterial.Get() != PlateMaterial.Get() || FMath::Abs(Hit.ImpactPoint.Z) > 0.01)
        {
            UE_LOG(LogTemp, Error, TEXT("Hit=%d component=%s z=%f material=%s"), int32(bHit),
                *GetNameSafe(Hit.GetComponent()), Hit.ImpactPoint.Z, *GetNameSafe(Hit.PhysMaterial.Get()));
            return StopLab(TEXT("Plate trace or material mismatch"));
        }
        if (FMath::Abs(double(DeltaSeconds) - 1.0/Rate) > 1.e-6)
        {
            UE_LOG(LogTemp, Error, TEXT("rate=%d frame=%d actual dt=%.9f"), Rate, Sample, DeltaSeconds);
            return StopLab(TEXT("Wrong fixed delta"));
        }
        Frames += FString::Printf(TEXT("%d,%d,%.9f,%.9f,%.4f,%.5f,%s,%.4f"), Rate, Sample, T,
            DeltaSeconds, Body->GetComponentLocation().X * 10, Hit.ImpactPoint.Z * 10, *Hit.PhysMaterial->GetName(), ReadUs);
        for (const FName& Bone : Joints)
        {
            const int32 Idx = Ref.FindBoneIndex(Bone);
            if (!CS.IsValidIndex(Idx) || !Local.IsValidIndex(Idx)) return StopLab(TEXT("Missing pose"));
            const FVector P = Body->GetComponentTransform().TransformPosition(CS[Idx].GetTranslation()) * 10;
            const double Angle = FMath::RadiansToDegrees(Local[Idx].GetRotation().AngularDistance(Ref.GetRefBonePose()[Idx].GetRotation()));
            if (P.ContainsNaN() || !FMath::IsFinite(Angle)) return StopLab(TEXT("Non-finite pose"));
            Frames += FString::Printf(TEXT(",%.5f,%.5f,%.5f,%.5f"), P.X, P.Y, P.Z, Angle);
        }
        Frames += TEXT("\n");
    }
    if (++Sample <= 2 * Rate) return;
    const FString FileName = FString::Printf(TEXT("frames-%d.csv"), Rate);
    StopLab(SaveReport(*FileName, Frames) ? nullptr : TEXT("Cannot save samples"));
}

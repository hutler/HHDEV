#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "HeelLabMode.generated.h"

UCLASS()
class AHeelHud : public AHUD
{
    GENERATED_BODY()
public:
    virtual void DrawHUD() override;
};

UCLASS()
class AHeelLabMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AHeelLabMode();
    virtual void StartPlay() override;
    virtual void Tick(float DeltaSeconds) override;
private:
    friend class AHeelHud;
    TSharedPtr<class FHeelStand> Stand;
    UPROPERTY()
    TObjectPtr<USkeletalMeshComponent> Body;
    UPROPERTY()
    TObjectPtr<UPhysicalMaterial> PlateMaterial;
    UPROPERTY()
    TObjectPtr<UAnimSequence> Walk;
    int32 Rate = 0;
    int32 Sample = 0;
    FString Frames;
    void StopLab(const TCHAR* Error = nullptr);
};

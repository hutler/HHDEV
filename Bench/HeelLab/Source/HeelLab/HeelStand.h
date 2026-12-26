#pragma once
#include "CoreMinimal.h"
#include "HHAdapter.h"
#include "Q65.h"
#include "HeelMetrics.h"

class FHeelStand {
    friend class FWalkLab;
    friend class FCourse;
    friend class AHeelHud;
    TSharedPtr<class FWalkLab> Motion;
    UWorld* World=nullptr;
    hh::Rig Rig;
    hh::Catalog Catalog;
    hh::Character Subject;
    hh::Fit Fits[4];
    TArray<q65::Mesh> Shapes;
    TSet<FString> Models;
    FString Output, Rows, Errors, PumpJson;
    int32 Hz=0, Step=-10, View=0, Focus=-1;
    bool bTest=false,bCapture=false,bDone=false;
    bool bRange=false,bDemo=false;
    void CaptureDemo(const FString& Name);
    hh::Rig Original;
    TSharedPtr<class FHeelPerf> Perf;
    bool SetGallery();
    bool RangeCheck(FString& Error);
    double Flex=0;
    uint64 Sequence=0;
    TArray<class UProceduralMeshComponent*> Surfaces;
    heeltest::Track Anchors[2][2];
    void End(const FString& Reason);
    bool Prepare(FString& Error);
    bool VerifyInvalid();
    bool Measure(int Index,double Amount,bool Stance,double Dt);
    void Display();
    void Draw();
public:
    void Start(UWorld* InWorld);
    void Tick(float Dt);
};

#pragma once
#include "HHDetail.h"
#include "Q65.h"
#include "CoreMinimal.h"

class FHeelPerf {
    struct Result {double us;int rays,allocations;};
    struct Group {
        TArray<hh::motion::DetailDriver> actors;
        TArray<hh::Pose> poses;
        bool active=false;
    };
    Group Sets[4];
    hh::Rig Rig;
    hh::motion::Asset Bare,Shoe;
    UWorld* World=nullptr;
    TArray<TWeakObjectPtr<UPrimitiveComponent>> Supports;
    int Frame=-605,Alloc=0;
    bool Quick=false;
    double Load=0;
    double StartTime=0;
    FString Path,Timing;
    Result Sample(Group& group);
    bool Transition(FString& log);
public:
    bool Start(UWorld& world,const hh::Rig& rig,const hh::Fit& flat,const hh::Fit& bare,
               const TArray<q65::Mesh>& shapes,const FString& path);
    bool Tick(float dt,FString& error);
};

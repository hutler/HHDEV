#include "HeelPerf.h"
#include "HeelMetrics.h"
#include "HHFloor.h"
#include "Engine/World.h"
#include "Components/BoxComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/UnrealMemory.h"

#if MALLOC_GT_HOOKS
extern CORE_API TFunction<void(int32)>* GGameThreadMallocHook;
#endif
namespace {
using namespace hh;
using namespace hh::motion;
bool savePerf(const FString& file,const FString& text) {
    return FFileHelper::SaveStringToFile(text,*file,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
bool bind(DetailDriver& d,const Rig& rig,Asset bare,Asset shoe) {
    if(!d.player.BindRig(rig,bare))return false;
    auto& p=shoe->fit.profile;return d.player.Complete(d.player.RequestEquip(p.id,p.revision).id,shoe);
}
}
bool FHeelPerf::Start(UWorld& world,const hh::Rig& rig,const Fit& flat,const Fit& bare,
                      const TArray<q65::Mesh>& shapes,const FString& path) {
    World=&world;Rig=rig;Path=path;
    Quick=FParse::Param(FCommandLine::Get(),TEXT("HeelQuick"));
    auto* actor=world.SpawnActor<AActor>();
    auto* box=NewObject<UBoxComponent>(actor);actor->SetRootComponent(box);
    box->SetMobility(EComponentMobility::Static);box->InitBoxExtent({2000,2000,5});
    box->SetWorldLocation({0,0,-5});box->SetCollisionProfileName(TEXT("BlockAll"));
    box->SetPhysMaterialOverride(NewObject<UPhysicalMaterial>(box,TEXT("Tile")));box->RegisterComponent();
    Supports.Add(box);
    double start=FPlatformTime::Seconds();
    auto shoe=std::make_shared<hh::motion::Shoe>(),base=std::make_shared<hh::motion::Shoe>();
    shoe->fit=flat;base->fit=bare;
    for(int s=0;s<2;++s)for(auto& part:shapes[2+s].parts)if(part.sole)
        for(auto& x:part.vertices)shoe->sole[s].push_back({x.m0,x.m1,x.blend});
    Bare=base;Shoe=shoe;
    for(int i=0;i<4;++i) {
        auto& set=Sets[i];set.active=i%2==1;
        set.poses.SetNum(i<2?1:50);
        if(set.active) {
            set.actors.SetNum(set.poses.Num());
            for(auto& d:set.actors)if(!bind(d,rig,base,shoe))return false;
        }
    }
    Load=(FPlatformTime::Seconds()-start)*1000;
    Timing=TEXT("group,run,frame,us,probes,allocs\n");
    Timing.Reserve(2400000);
    if(Quick)Frame=-35;
    return true;
}
FHeelPerf::Result FHeelPerf::Sample(Group& group) {
    int rays=0;
    Alloc=0;
    double begin=FPlatformTime::Seconds();
    const int tick=Frame+601;
    for(int i=0;i<group.poses.Num();++i) {
        Input f;f.pose=Rig.rest;f.id=tick;f.dt=1./60;f.character=i+1;
        f.detail=i==0?Detail::L0:i<10?Detail::L1:Detail::L2;
        f.clipMaterial="Tile";
        V at{double(i%10)*650,double(i/10)*650,0};
        for(auto& b:f.pose)b.p=b.p+at;
        for(int s=0;s<2;++s) {
            int k=(tick+i*3+s*30)%60;
            if(k<34)f.legs[s].curves={1,1,0};
            else {
                double height=65*std::sin((k-34)*std::numbers::pi/26.);
                f.pose[hip(s)+2].p.z+=height;f.pose[hip(s)+3].p.z+=height;
            }
            f.steps[s].notify=k==0;
        }
        if(!group.active){group.poses[i]=f.pose;continue;}
        auto& d=group.actors[i];
        if(!d.advance(f,1,[&](auto& plan,auto& cfg,auto& hits){
            return Probe(*World,nullptr,plan,cfg,hits,Supports);
        }))return {-1,-1,-1};
        rays+=d.probes;
        group.poses[i]=d.pose();
        if(d.player.visible().limited || group.poses[i][AnkleL].p.z<84)return {-2,-2,-2};
    }
    return {(FPlatformTime::Seconds()-begin)*1.e6,rays,Alloc};
}
bool FHeelPerf::Transition(FString& log) {
    DetailDriver driver;
    if(!bind(driver,Rig,Bare,Shoe))return false;
    auto probe=[&](auto& plan,auto& cfg,auto& hits){return Probe(*World,nullptr,plan,cfg,hits,Supports);};
    int events=0;
    for(int k=0;k<240;++k) {
        Input f;f.id=k+1;f.dt=1./60;f.pose=Rig.rest;f.clipMaterial="Tile";
        f.detail=k<40 || k>=200?Detail::L0:k<80 || k>=160?Detail::L1:Detail::L2;
        if(k>=100)for(auto& b:f.pose)b.p.x+=150;
        if(k>=120 && k<130) {
            f.scene.mode=Mode::Button;f.scene.arm={{0,0,350},{0,-150,40},300,300};
            f.scene.action={"test",Effector::HandR,{100,0,0},{{650,-150,1300},{}},{},1,5};
        }
        for(int s=0;s<2;++s) {
            if(k%60<50)f.legs[s].curves={1,1,0};
            f.steps[s].cycle=k/60+1;f.steps[s].notify=k%60==0;
        }
        if(!driver.advance(f,1,probe))return false;
        auto& o=driver.player.visible();
        if(heeltest::bindingError(Rig,driver.pose())>heeltest::MaxBindingMm)return false;
        int rays=driver.probes;
        auto level=f.level();
        events+=int(o.events.size());
        if(o.shoe!=Shoe || o.level!=level || o.limited ||
           rays!=(level==Detail::L0?10:level==Detail::L1 && k%2==0?4:0) ||
           (level==Detail::L2 && o.foot[0].surface) || o.events.size()!=(k%60==0?2u:0u) ||
           (k>=160 && k%60<50 && (o.foot[0].pivot<0 || o.target[0].x<100)) ||
           (f.scene.mode==Mode::Button && !o.interaction.success))return false;
        for(int j=HipL;j<Count;++j) {
            int parent=Parents[j];
            if(std::abs((driver.pose()[j].p-driver.pose()[parent].p).size()-
                (Rig.rest[j].p-Rig.rest[parent].p).size())>.001)return false;
        }
        auto alpha=driver.alpha();
        if(driver.advance(f,1,probe))return false;
        Input pause=f;pause.id++;pause.dt=0;
        if(driver.advance(pause,1,probe) || driver.alpha()!=alpha)return false;
        log+=FString::Printf(TEXT("%d,%d,%d,%.6f,%d,%d,%d,%.5f,%.5f,%llu\n"),k,int(f.detail),int(o.level),
            alpha,rays,int(o.events.size()),o.foot[0].pivot,driver.pose()[AnkleL].p.x,driver.pose()[AnkleL].p.z,o.ticket);
    }
    return events==8;
}
bool FHeelPerf::Tick(float dt,FString& error) {
#if MALLOC_GT_HOOKS
    if(std::abs(dt-1./60)>1.e-6 || GGameThreadMallocHook){error=TEXT("T16 clock or hook");return true;}
    TFunction<void(int32)> counter=[this](int32 kind){if(kind==0 || kind==1)++Alloc;};
    if(Frame<(Quick?-30:-600)){++Frame;return false;}
    if(Frame==(Quick?-30:-600)) {
        Alloc=0;
        {
            TGuardValue<TFunction<void(int32)>*> scope(GGameThreadMallocHook,&counter);
            auto* p=FMemory::Malloc(111);FMemory::Free(p);
        }
        if(!Alloc){error=TEXT("Missing allocation counter");return true;}
        FString a,b;
        if(!Transition(a) || !Transition(b) || a!=b){error=TEXT("LOD ")+a.Right(120);return true;}
        if(!savePerf(Path/TEXT("lod.csv"),TEXT("frame,requested,actual,alpha,rays,events,anchor,x_mm,z_mm,ticket\n")+a)){
            error=TEXT("LOD export");return true;
        }
        StartTime=FPlatformTime::Seconds();
    }
    if(!Quick) {
        double wait=StartTime+(Frame+600)/60.-FPlatformTime::Seconds();
        if(wait>0)FPlatformProcess::SleepNoStats(float(wait));
    }
    for(int g=0;g<4;++g) {
        Result r;
        {
            TGuardValue<TFunction<void(int32)>*> scope(GGameThreadMallocHook,&counter);
            r=Sample(Sets[g]);
        }
        if(r.rays<0){error=FString::Printf(TEXT("T16 frame %d group %d rays %d"),Frame,g,r.rays);return true;}
        if(Frame>=0)Timing+=FString::Printf(TEXT("%d,%d,%d,%.4f,%d,%d\n"),g,Frame/3600,Frame%3600,r.us,r.rays,r.allocations);
    }
    if(++Frame<(Quick?120:10800))return false;
    if(!savePerf(Path/(Quick?TEXT("pilot.csv"):TEXT("cpu.csv")),Timing) ||
       !savePerf(Path/TEXT("timing.txt"),FString::Printf(TEXT("setup_ms=%.5f\nwall_s=%.4f\n"),Load,FPlatformTime::Seconds()-StartTime)))
        error=TEXT("Performance data export");
#else
    error=TEXT("T16 requires STATS");
#endif
    return true;
}

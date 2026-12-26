#pragma once
#include "HeelStand.h"
#include "HHPlayer.h"
#include "Async/Future.h"

class FWalkLab {
    friend class FCourse;
    TSharedPtr<class FCourse> Course;
    using Asset=hh::motion::Asset;
    using Player=hh::motion::Player;
    using Input=hh::motion::Input;
    using Ground=hh::motion::Ground;
    using Plan=hh::motion::Plan;
    using Output=hh::motion::Output;
    using Weights=hh::motion::Weights;
    struct Clip {hh::motion::Source source;bool curves=true;};
    struct Pending { uint64 id=0; TFuture<Asset> job; };
    FHeelStand& Lab;
    UWorld* World;
    class USkeletalMeshComponent* Body=nullptr;
    class UAnimSequence* Walk=nullptr;
    class UAnimSequence* Idle=nullptr;
    class UAnimSequence* Playing=nullptr;
    hh::Rig Native;
    Asset Items[4];
    TMap<FString,Clip> Clips;
    Weights Curves[180][2]{};
    int Truth[180][2]{};
    int Expected[2]{};
    std::shared_ptr<Player> Hero;
    Player Other,Control;
    TArray<Pending> Jobs;
    heeltest::Track Tracks[2][3];
    int Hz=60,Scenario=0,Frame=0,Applied=0,Edges=0,Total=0;
    bool Testing=false,Film=false,Debug=true,Paused=false;
    double Time=0,Net=0,ReplayMax=0;
    FString Path,Rows,Log,LastReason;
    TArray<TSharedPtr<class FJsonValue>> Frames;
    Plan Preview;
    Ground Hits;
    int Previous[2]{},PreviousShoe=-1;
    bool ReadClips();
    bool Checks();
    Pending Load(int index,Player& player);
    void Request(int index);
    void Poll();
    Input Sample(double t,int clip,uint64 id,double dt);
    bool Run();
    bool Observe(const Input& f,const Plan& plan,const Ground& g,int probes);
    void RecordFrame(const Input& f,const Ground& ground,int request);
    bool Replay(const FString& trial=FString(),int samples=0);
    bool Finish();
    void Inspect();
public:
    explicit FWalkLab(FHeelStand& lab):Lab(lab),World(lab.World){}
    void Start();
    void Tick(float dt);
    void Render(class AHUD& hud);
    bool OnCourse()const {return Course.IsValid();}
    FVector Project(hh::V v)const;
    const Output& Visible()const {return Hero->visible();}
    int Index(const Output& o)const {
        for(int i=0;i<4;++i) if(o.shoe->fit.profile.model==q65::Models[i])return i;
        return -1;
    }
};

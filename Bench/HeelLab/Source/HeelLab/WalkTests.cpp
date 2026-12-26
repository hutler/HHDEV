#include "WalkLab.h"
#include "Course.h"
#include "HHFloor.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "InputCoreTypes.h"
#include "GameFramework/PlayerController.h"
#include "UnrealClient.h"

namespace {
using namespace hh;
using namespace hh::motion;
const TCHAR* Runs[]={TEXT("T04"),TEXT("T05_root"),TEXT("T05_locked"),TEXT("T05_baked"),
    TEXT("T06_bare"),TEXT("T06_flat"),TEXT("T06_pump"),TEXT("T06_platform"),TEXT("T07")};
constexpr int Duration[]={15,30,30,30,5,5,5,5,2};
bool SaveWalk(const FString& file,const FString& text) {
    return FFileHelper::SaveStringToFile(text,*file,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
double Distance(const Pose& a,const Pose& b) {
    double d=0;
    for(int j=0;j<Count;++j)d=FMath::Max(d,(a[j].p-b[j].p).size());
    return d;
}
void SetPair(Player& user,const Asset& item) {
    const auto& p=item->fit.profile;
    if(p.id=="barefoot") {user.Unequip();return;}
    auto ticket=user.RequestEquip(p.id,p.revision);
    if(ticket.state==State::Loading)user.Complete(ticket.id,item);
}
}
bool FWalkLab::Checks() {
    using namespace hh;
    using namespace hh::motion;
    Input f=Sample(0,3,1,1./Hz);
    auto* owner=Body->GetOwner();
    auto* blocker=NewObject<UBoxComponent>(owner);
    blocker->InitBoxExtent({60,60,1});blocker->SetWorldLocation({0,0,10});
    blocker->SetCollisionProfileName(TEXT("BlockAll"));blocker->RegisterComponent();
    Plan p;Ground g;
    if(!Hero->PrepareFrame(f,p)){Log+=TEXT("Pose");return false;}
    if(Probe(*World,nullptr,p,Hero->config,g)!=6 || g.hit[0][0].point.z<90) {
        Log+=FString::Printf(TEXT("Owner z=%.4f predicted=%.4f"),g.hit[0][0].point.z,p.marker(0,0).z);return false;
    }
    Probe(*World,owner,p,Hero->config,g);
    blocker->DestroyComponent();
    if(!g.hit[0][0].valid() || g.hit[0][0].material!="WalkPlate" || std::abs(g.hit[0][0].point.z)>.01) {
        Log+=FString::Printf(TEXT("Plate z=%.4f material=%s"),g.hit[0][0].point.z,UTF8_TO_TCHAR(g.hit[0][0].material.c_str()));return false;
    }
    g.id=0;
    if(Hero->CommitFrame(f,p,g))return false;
    for(auto& t:p.pose)t.p.y+=50000;
    Probe(*World,owner,p,Hero->config,g);
    if(g.hit[0][0].valid())return false;
    Log+=TEXT("Floor PASS self ignored, miss, material, stale frame, six rays\n");
    // Verify a clip with no curves on the stationary calibration pose.
    Input idle=Sample(0,4,1,1./Hz);
    idle.pose=Lab.Rig.rest;
    for(int i=0;i<Hz/5;++i) {
        ++idle.id;
        if(!Hero->PrepareFrame(idle,p))return false;
        Probe(*World,owner,p,Hero->config,g);
        if(!Hero->CommitFrame(idle,p,g))return false;
        if(i==0 && Hero->visible().foot[0].phase!=Swing)return false;
    }
    for(auto& c:Hero->visible().foot)if(c.phase!=Full || c.down[2])return false;
    if(!Hero->BindRig(Lab.Rig,Items[0]))return false;
    Log+=TEXT("IdleEstimate PASS no curves, stationary fallback, T remains free\n");
    auto step=[&](Player& u) {
        f.id++;
        if(!u.PrepareFrame(f,p))return false;
        Probe(*World,owner,p,u.config,g);
        return u.CommitFrame(f,p,g);
    };
    Pending a=Load(1,*Hero);
    if(!step(*Hero) || Hero->visible().shoe!=Items[0])return false;
    Pending b=Load(2,*Hero);
    if(!Hero->Complete(b.id,b.job.Get()) || !step(*Hero) ||
       Hero->visible().event!=Event::EquipApplied || Hero->visible().shoe!=Items[2] ||
       Hero->Complete(a.id,a.job.Get()) || !step(*Hero) || Hero->visible().event!=Event::None ||
       Hero->RequestEquip("hhdev.pump.100",3).state!=State::AlreadyActive)return false;
    auto bad=Hero->RequestEquip("hhdev.pump.100",4);
    if(!Hero->Complete(bad.id,Items[2]) || !step(*Hero) || Hero->visible().event!=Event::EquipFailed ||
       Hero->visible().shoe!=Items[2] || !step(*Hero) || Hero->visible().event!=Event::None)return false;
    Log+=TEXT("T04 PASS actual worker loads, A -> B -> complete B -> complete A, AlreadyActive, EquipFailed once\n");
    for(int i=0;i<10;++i) {
        Hero->Disable(f.pose,f.clothing);
        auto& off=Hero->visible();
        if(Hero->ownsIK() || off.shoe || off.foot[0].surface || off.foot[1].surface ||
            off.hidden!=f.clothing || Distance(off.pose,f.pose)>.0001 || !Hero->Enable() ||
            Hero->Enable() || !Hero->ownsIK())return false;
        SetPair(*Hero,Items[2]);
        if(!step(*Hero) || Hero->visible().event!=Event::EquipApplied ||
           !step(*Hero) || Hero->visible().event!=Event::None)return false;
    }
    Pending late=Load(3,*Hero);
    std::weak_ptr<Player> removed=Hero;
    Hero->Unbind();Hero.reset();
    Asset resource=late.job.Get();
    if(!resource || removed.lock())return false;
    Log+=TEXT("T08 PASS 10 disable/enable cycles, 10 events, 0 lingering targets, weak owner expired before delivery\n");
    Hero=std::make_shared<Player>();
    return true;
}

bool FWalkLab::Observe(const Input& f,const Plan& plan,const Ground& g,int probes) {
    using namespace hh;
    using namespace hh::motion;
    const auto& out=Visible();
    const int index=Index(out);
    if(index<0 || heeltest::bindingError(Lab.Rig,out.pose)>heeltest::MaxBindingMm)return false;
    const auto& profile=Lab.Fits[index].profile;
    const double path=(out.pose[Root].p-f.pose[Root].p).size();
    for(int s=0;s<2;++s) {
        int h=hip(s),required=Expected[s],actual=0;
        const auto& mesh=Lab.Shapes[2*index+s];
        const auto& c=out.foot[s];
        heeltest::Observation o;
        const auto& p=out.pose;
        for(int j=h;j<h+3;++j)o.segment(p[j].p,p[j+1].p,(Lab.Rig.rest[j+1].p-Lab.Rig.rest[j].p).size());
        V x[3];
        for(int j=0;j<3;++j) {
            x[j]=mesh.marker(j,p);
            const auto& hit=g.hit[s][j];
            if(c.down[j] && hit.valid() && std::abs(x[j].z)<=3)actual|=1<<j;
            Tracks[s][j].sample(o,(required&(1<<j))!=0,(actual&(1<<j))!=0,x[j],hit.transform,
                hit.transform.local({0,0,0}),{0,0,1},index);
            if((x[j]-out.shoe->fit.markers[s][j].world(p)).size()>.001)return false;
        }
        if(index!=PreviousShoe && (Previous[s]&required))++Edges;
        Previous[s]=required;
        for(auto& part:mesh.parts)if(part.sole)for(auto& v:part.vertices)o.depth(v.pos(p),{},{0,0,1});
        o.revisions(index,plan.shoe==out.shoe && out.shoe->fit.profile.revision==profile.revision &&
            out.shoe->fit.profile.sound==profile.sound?index:-1,
            out.hidden[s]==(f.clothing[s]|profile.hide)?index:-2);
        const bool ok=o.pass() && actual==required && !out.limited && probes==2*profile.leg[0].count &&
            path<=1 && (f.style>0 || std::abs((p[Pelvis].q*f.pose[Pelvis].q.inverse()).w-1)<.00001) &&
            (!(Scenario>=4 && Scenario<=7 && Time>=4.5) || std::abs(x[2].z-7)<.001);
        Rows+=FString::Printf(TEXT("%s,%d,%llu,%.8f,%d,%d,%d,%llu,%d,%u,%d,%d,%d,%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.7f,%.7f,%.7f,%.7f,%d,%.6f,%.6f,%s,"),
            Runs[Scenario],Hz,f.id,Time,s,index,profile.revision,out.ticket,int(out.event),out.hidden[s],
            int(c.phase),c.pivot,required,actual,probes,p[Root].p.x,path,x[0].z,x[1].z,x[2].z,
            o.m1,o.m2,o.m3,o.m6,o.m7,out.offset,out.residual,ok?TEXT("PASS"):TEXT("FAIL"));
        Rows+=FString::Printf(TEXT("%.6f,%.7f,%.7f,%.7f,%.7f,%.7f,%.7f,%.6f\n"),
            2*std::atan2(f.heading.z,f.heading.w)/Rad,x[0].x,x[0].y,x[1].x,x[1].y,x[2].x,x[2].y,out.style);
        if(!ok)return false;
    }
    PreviousShoe=index;
    return true;
}
bool FWalkLab::Run() {
    using namespace hh;
    using namespace hh::motion;
    if(Frame==0) {
        Hero=std::make_shared<Player>();
        if(!Hero->BindRig(Lab.Rig,Items[0]))return false;
        for(auto& leg:Tracks)for(auto& track:leg)track={};
        Previous[0]=Previous[1]=0;PreviousShoe=-1;
        if(Scenario==8)for(auto* u:{&Other,&Control}) {
            if(!u->BindRig(Lab.Rig,Items[0]))return false;
            SetPair(*u,Items[1]);
        }
    }
    Time=double(Frame)/Hz;
    int clip=Scenario>=1 && Scenario<=3?Scenario-1:Scenario>=4 && Scenario<=7?5:0;
    Input f=Sample(Time,clip,Frame+1,1./Hz);
    f.style=Scenario==0?1.:0.;
    int request=-1;
    if(Scenario==0) {
        if(Applied<100 && Frame*100>=Applied*15*Hz)request=(Applied+1)%4;
    } else if(Scenario==8) {
        if(Frame==0)request=2;
        if(Frame==Hz)request=3;
    } else if(!Frame)request=Scenario<4?2:Scenario-4;
    if(request>=0)SetPair(*Hero,Items[request]);
    Plan plan;Ground ground;
    if(!Hero->PrepareFrame(f,plan))return false;
    if(clip==2 && Distance(plan.pose,f.pose)>.0001)return false;
    const int probes=Probe(*World,Body->GetOwner(),plan,Hero->config,ground);
    if(!Hero->CommitFrame(f,plan,ground))return false;
    if(request>=0 && Index(Visible())!=request)return false;
    if(Scenario==0) {
        if((Visible().event==Event::EquipApplied)!=(request>=0))return false;
        if(request>=0)++Applied;
    }
    if(!Observe(f,plan,ground,probes))return false;
    if(Scenario==8) {
        Input twin=f;
        for(auto& t:twin.pose)t.p.y+=1000;
        for(auto* u:{&Other,&Control}) {
            Plan alt;Ground floor;
            if(!u->PrepareFrame(twin,alt))return false;
            Probe(*World,Body->GetOwner(),alt,u->config,floor);
            if(!u->CommitFrame(twin,alt,floor))return false;
        }
        auto& b=Other.visible();auto& ref=Control.visible();
        if(b.shoe!=Items[1] || b.event!=ref.event || b.hidden!=ref.hidden || Distance(b.pose,ref.pose)>.0001)return false;
        RecordFrame(f,ground,request);
    }
    ++Total;
    if(++Frame>Duration[Scenario]*Hz) {
        if(Scenario==0 && (Applied!=100 || !Edges))return false;
        if(Scenario>=1 && Scenario<=3 && std::abs(Visible().pose[Root].p.x-90000)>1)return false;
        Log+=FString::Printf(TEXT("%s PASS frames=%d root=%.6f mm\n"),Runs[Scenario],Frame,Visible().pose[Root].p.x);
        ++Scenario;Frame=0;
    }
    return true;
}

bool FWalkLab::Finish() {
    if(!Replay())return false;
    Log+=FString::Printf(TEXT("MVP PASS hz=%d samples=%d applied=%d loaded_boundaries=%d replay_max_mm=%.9f\n"),
        Hz,Total,Applied,Edges,ReplayMax);
    return SaveWalk(Path/FString::Printf(TEXT("motion-%d.csv"),Hz),Rows) &&
           SaveWalk(Path/FString::Printf(TEXT("checks-%d.txt"),Hz),Log);
}

void FWalkLab::Tick(float dt) {
    if(Course)return Course->Tick(dt);
    if(!Testing)return Inspect();
    if(Frame<0) {
        if(++Frame==0 && !Checks())Lab.End(TEXT("Preflight failed: ")+Log);
        return;
    }
    if(std::abs(dt-1./Hz)>1.e-6)return Lab.End(TEXT("MVP time step"));
    for(int i=0;i<20;++i) {
        if(!Run()) {
            SaveWalk(Path/TEXT("failed.csv"),Rows);
            return Lab.End(FString::Printf(TEXT("MVP run %d frame %d: %s"),Scenario,Frame,*Rows.Right(360)));
        }
        if(Scenario==UE_ARRAY_COUNT(Runs))return Lab.End(Finish()?TEXT(""):TEXT("MVP report or replay failed"));
    }
}

void FWalkLab::Inspect() {
    auto* pc=World->GetFirstPlayerController();
    if(!pc)return;
    if(!Film) {
        const FKey keys[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four};
        for(int i=0;i<4;++i)if(pc->WasInputKeyJustPressed(keys[i]))Request(i);
        if(pc->WasInputKeyJustPressed(EKeys::D))Debug=!Debug;
        if(pc->WasInputKeyJustPressed(EKeys::SpaceBar))Paused=!Paused;
        if(pc->WasInputKeyJustPressed(EKeys::V))Lab.View=(Lab.View+1)%3;
        if(Paused && !pc->WasInputKeyJustPressed(EKeys::Right))return;
    }
    Poll();
    double dt=Film?1./60.:Paused?1./60.:std::clamp(double(World->GetDeltaSeconds()),.0001,.1);
    auto input=Sample(Time,0,++Frame,dt);
    input.style=1;
    if(!Hero->PrepareFrame(input,Preview))return Lab.End(TEXT("Walk pose"));
    hh::motion::Probe(*World,Body->GetOwner(),Preview,Hero->config,Hits);
    if(!Hero->CommitFrame(input,Preview,Hits)) {
        if(!Hero->PrepareFrame(input,Preview))return Lab.End(TEXT("Walk fallback"));
        hh::motion::Probe(*World,Body->GetOwner(),Preview,Hero->config,Hits);
        if(!Hero->CommitFrame(input,Preview,Hits))return Lab.End(TEXT("Walk solve"));
    }
    if(LastReason!=UTF8_TO_TCHAR(Visible().reason.c_str())) {
        LastReason=UTF8_TO_TCHAR(Visible().reason.c_str());
        if(!LastReason.IsEmpty()){UE_LOG(LogTemp,Warning,TEXT("HHDEV %s"),*LastReason);}
    }
    if(heeltest::bindingError(Lab.Rig,Visible().pose)>heeltest::MaxBindingMm)
        return Lab.End(TEXT("Walk leg binding"));
    Lab.Draw();
    if(Lab.bDemo) {
        if(Frame>30 && Frame<=570 && Frame%2==0)
            Lab.CaptureDemo(FString::Printf(TEXT("walk-%03d.png"),(Frame-32)/2));
        if(Frame==164)Request(2);
        if(Frame==300)Request(3);
        if(Frame==436)Request(0);
        if(Frame>=572 && !FScreenshotRequest::IsScreenshotRequested())return Lab.End(TEXT(""));
    } else if(Film) {
        if(Frame==28 || Frame==44 || Frame==62 || Frame==84 || Frame==108 || Frame==140) {
            FString name=Path/FString::Printf(TEXT("walk-%03d.png"),Frame);
            FScreenshotRequest::RequestScreenshot(name,false,false,false);
        }
        if(Frame==47)Request(3);
        if(Frame==90)Request(1);
        if(Frame==116)Request(0);
        if(Frame>=150 && !FScreenshotRequest::IsScreenshotRequested())return Lab.End(TEXT(""));
    }
    Time+=dt;
    if(Time>=30){Time-=30;Hero->Reset();}
}

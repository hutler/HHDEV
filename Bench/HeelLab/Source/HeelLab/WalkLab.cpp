#include "WalkLab.h"
#include "Course.h"
#include "HHFloor.h"
#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Async/Async.h"

namespace {
using namespace hh;
using namespace hh::motion;
const TCHAR* Names[]={TEXT("bare"),TEXT("flat"),TEXT("pump"),TEXT("platform")};
const TCHAR* ClipNames[]={TEXT("WalkRoot"),TEXT("WalkLocked"),TEXT("WalkPump"),TEXT("Idle"),TEXT("IdleEstimate"),TEXT("StopTurn")};

int MaskFor(const FString& name) {
    if(name==TEXT("Full"))return 3;
    if(name==TEXT("Heel"))return 1;
    if(name==TEXT("B"))return 2;
    if(name==TEXT("T"))return 4;
    return name==TEXT("Swing")?0:-1;
}
bool ReadTable(const TCHAR* name,TFunctionRef<bool(const TArray<FString>&)> row) {
    TArray<FString> lines,fields;
    if(!FFileHelper::LoadFileToStringArray(lines,*(FPaths::ProjectDir()/TEXT("Profiles/Motion")/name)))return false;
    for(int i=1;i<lines.Num();++i) {
        lines[i].ParseIntoArray(fields,TEXT(","),false);
        if(!row(fields))return false;
    }
    return lines.Num()>1;
}
}
bool FWalkLab::ReadClips() {
    int rejected=0;
    if(!ReadTable(TEXT("Clips.csv"),[&](const TArray<FString>& a) {
        if(a.Num()!=8)return false;
        Asset source;
        for(auto& item:Items) if(item->fit.profile.id==TCHAR_TO_UTF8(*a[1]) &&
            item->fit.profile.revision==FCString::Atoi(*a[2]))source=item;
        if(!source) {
            Log+=TEXT("UnknownSource ")+a[0]+TEXT(" ")+a[1]+TEXT("\n");
            ++rejected;return a[0]==TEXT("Invalid");
        }
        Clip clip;
        clip.source={source,a[3]==TEXT("1"),a[4]==TEXT("1"),a[5]==TEXT("1"),a[6]==TEXT("1")};
        clip.curves=a[7]==TEXT("1");Clips.Add(a[0],clip);return true;
    }) || rejected!=1)return false;
    for(auto* key:ClipNames) if(!Clips.Contains(key))return false;
    int last=-1;
    if(!ReadTable(TEXT("Walk-Weights.csv"),[&](const TArray<FString>& a) {
        if(a.Num()!=7)return false;
        int start=FCString::Atoi(*a[0]);
        if(start<=last || (last<0 && start!=0) || start>=180)return false;
        last=start;
        for(int t=start;t<180;++t)for(int s=0;s<2;++s)for(int j=0;j<3;++j)
            Curves[t][s][j]=FCString::Atod(*a[1+s*3+j]);
        return true;
    }))return false;
    int next=0;
    return ReadTable(TEXT("Walk-GroundTruth.csv"),[&](const TArray<FString>& a) {
        if(a.Num()!=4 || FCString::Atoi(*a[0])!=next)return false;
        int end=FCString::Atoi(*a[1]);
        if(end<=next || end>180)return false;
        for(;next<end;++next)for(int s=0;s<2;++s)
            if((Truth[next][s]=MaskFor(a[s+2]))<0)return false;
        return true;
    }) && next==180;
}

FWalkLab::Pending FWalkLab::Load(int index,Player& player) {
    auto item=Items[index];
    auto& p=item->fit.profile;
    auto ticket=player.RequestEquip(p.id,p.revision);
    if(ticket.state!=State::Loading)return {};
    FString file=FPaths::ProjectDir()/TEXT("Profiles")/(FString(Names[index])+TEXT(".json"));
    // No character, UObject or world reference escapes into a worker.
    return {ticket.id,Async(EAsyncExecution::ThreadPool,[file,item,rig=Lab.Rig,models=Lab.Models]() -> Asset {
        FString text,error;
        hh::Catalog library;
        if(!FFileHelper::LoadFileToString(text,*file) || !library.Install(text,file,rig,models,error))return {};
        const auto* fit=library.Find(UTF8_TO_TCHAR(item->fit.profile.id.c_str()));
        if(!fit || fit->profile.model!=item->fit.profile.model ||
            fit->profile.revision!=item->fit.profile.revision)return {};
        // Require an exact match to the immutable, calibrated geometry of this revision.
        const auto& orig=item->fit.profile;
        auto& got=fit->profile;
        if(orig.hide!=got.hide || orig.flexible!=got.flexible || orig.sound!=got.sound ||
           orig.style!=got.style || orig.rig!=got.rig)return {};
        for(int s=0;s<2;++s) {
            auto& a=orig.leg[s];auto& b=got.leg[s];
            if(a.ankleZ!=b.ankleZ || a.pitch!=b.pitch || a.toe!=b.toe || a.count!=b.count)return {};
            for(int j=0;j<a.count;++j)if((a.markers[j]-b.markers[j]).size()>1.e-6)return {};
        }
        return item;
    })};
}
void FWalkLab::Request(int index) {
    if(!index){Hero->Unequip();return;}
    auto job=Load(index,*Hero);
    if(job.id)Jobs.Add(MoveTemp(job));
}
void FWalkLab::Poll() {
    for(int i=Jobs.Num()-1;i>=0;--i) if(Jobs[i].job.IsReady()) {
        Hero->Complete(Jobs[i].id,Jobs[i].job.Get());
        Jobs.RemoveAtSwap(i);
    }
}

void FWalkLab::Start() {
    Testing=FParse::Param(FCommandLine::Get(),TEXT("HeelMVP"));
    Film=Lab.bDemo || FParse::Param(FCommandLine::Get(),TEXT("HeelFilm"));
    if(Testing && (!FParse::Value(FCommandLine::Get(),TEXT("FPS="),Hz) || (Hz!=30 && Hz!=60 && Hz!=120)))
        return Lab.End(TEXT("MVP rate"));
    Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Stage2"));
    IFileManager::Get().MakeDirectory(*Path,true);
    for(int i=0;i<4;++i) {
        auto item=std::make_shared<hh::motion::Shoe>();
        item->fit=Lab.Fits[i];
        for(int s=0;s<2;++s)for(const auto& part:Lab.Shapes[2*i+s].parts)if(part.sole)
            for(const auto& v:part.vertices)item->sole[s].push_back({v.m0,v.m1,v.blend});
        Items[i]=item;
    }
    if(Testing && FParse::Param(FCommandLine::Get(),TEXT("HeelReplay"))) {
        if(!Replay())return Lab.End(TEXT("Replay rejected"));
        UE_LOG(LogTemp,Display,TEXT("Replay OK %.9f mm"),ReplayMax);
        return Lab.End(TEXT(""));
    }
    auto* mesh=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    Walk=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd.MF_Unarmed_Walk_Fwd"));
    Idle=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle"));
    FString why;
    if(!mesh || !Walk || !Idle || !hh::ReadRig(*mesh,TEXT("Quinn@58902052"),Native,why))return Lab.End(TEXT("MVP assets"));
    Net=Walk->ExtractRootMotionFromRange(0.,1.5,FAnimExtractContext(0.,true)).GetLocation().Size()*10;
    if(std::abs(Net-4500)>.1 || !Walk->HasRootMotion())return Lab.End(TEXT("Root Motion revision"));
    Body=World->SpawnActor<ASkeletalMeshActor>()->GetSkeletalMeshComponent();
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Body->SetSkeletalMeshAsset(mesh);Body->SetVisibility(false);
    Body->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Body->SetComponentTickEnabled(false);
    Body->PlayAnimation(Walk,true);Playing=Walk;
    if(FParse::Param(FCommandLine::Get(),TEXT("HeelWorld"))) {
        Hero=std::make_shared<Player>();
        Course=MakeShared<FCourse>(*this);
        Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Stage3"));
        IFileManager::Get().MakeDirectory(*Path,true);
        Lab.bCapture=Film;
        if(!Hero->BindRig(Lab.Rig,Items[0]) || !Course->Start(*mesh))return Lab.End(TEXT("Course setup"));
        if(!Testing)Lab.Display();
        return;
    }
    auto* plate=World->SpawnActor<AActor>();
    auto* box=NewObject<UBoxComponent>(plate);
    plate->SetRootComponent(box);
    box->InitBoxExtent(FVector(12000,500,5));
    box->SetWorldLocation({0,0,-5});
    box->SetCollisionProfileName(TEXT("BlockAll"));
    box->SetPhysMaterialOverride(NewObject<UPhysicalMaterial>(box,TEXT("WalkPlate")));
    box->RegisterComponent();
    Hero=std::make_shared<Player>();
    if(!ReadClips() || !Hero->BindRig(Lab.Rig,Items[0]))return Lab.End(TEXT("MVP calibration"));
    if(Testing) {
        Frame=-4;
        Rows=TEXT("test,hz,frame,time_s,side,shoe,revision,ticket,event,mask,phase,pivot,required,actual,probes,root_mm,path_error_mm,H_z_mm,B_z_mm,T_z_mm,M1_mm,M2_mm,M3_pct,M6_mm,M7_frames,pelvis_mm,residual_mm,status,heading_deg,H_x_mm,H_y_mm,B_x_mm,B_y_mm,T_x_mm,T_y_mm,style\n");
    } else {
        Lab.bCapture=Film;
        Lab.Display();
        if(Lab.bDemo)Debug=false;
        Request(Lab.bDemo?1:2);
    }
}

FWalkLab::Input FWalkLab::Sample(double t,int clip,uint64 id,double dt) {
    using namespace hh;
    Input f;f.id=id;f.dt=dt;f.clothing={CalfHigh,CalfHigh};
    auto& metadata=Clips.FindChecked(ClipNames[clip]);
    f.source=metadata.source;
    const bool stop=clip==5 && t>=1.5;
    bool idle=clip==3 || clip==4 || stop;
    auto* sequence=idle?Idle:Walk;
    if(Playing!=sequence){Body->PlayAnimation(sequence,true);Playing=sequence;}
    double phase=std::fmod(t,1.5);
    int slot=std::clamp(int(phase*120+1.e-5),0,179);
    double x=idle?(stop?4500.:0.):t*3000;
    if(!idle && clip!=1) {
        auto delta=Walk->ExtractRootMotionFromRange(0.,phase,FAnimExtractContext(0.,true));
        x=std::floor(t/1.5)*Net+delta.GetLocation().Size()*10;
    }
    double turn=stop?std::clamp((t-2.)/1.,0.,1.)+std::clamp((t-3.5)/1.,0.,1.):0.;
    f.heading=Q::turn({0,0,1},turn*90);
    Body->SetPosition(float(idle?std::fmod(t,double(Idle->GetPlayLength())):phase),false);
    Body->TickAnimation(0.f,false);Body->RefreshBoneTransforms();
    const auto& cs=Body->GetComponentSpaceTransforms();
    const FTransform align(FRotator(0,-90,0));
    const auto root=align.TransformPosition(cs[Native.index[Root]].GetLocation());
    for(int j=0;j<Count;++j) {
        auto value=cs[Native.index[j]]*align;
        FQuat rot=value.GetRotation();
        Q q=reflect({rot.X,rot.Y,rot.Z,rot.W});
        auto& bone=f.pose[j];
        bone.p=core(value.GetLocation()-root);
        if(j!=Root)bone.p.z+=65-Native.ankleZ;
        bone.q=q*Native.rest[j].q.inverse()*Lab.Rig.rest[j].q;
        bone.p=f.heading.apply(bone.p)+V{x,0,0};
        bone.q=f.heading*bone.q;
    }
    for(int s=0;s<2;++s) {
        auto& signal=f.legs[s];
        signal.authored=metadata.curves;
        signal.curves=idle?Weights{1,1,0}:Curves[slot][s];
        Expected[s]=idle?3:Truth[slot][s];
        int a=hip(s)+2;
        // Transfer the ankle-to-ball segment to the Q65 rest orientation.
        f.pose[a+1].p=f.pose[a].point(Lab.Rig.rest[a].local(Lab.Rig.rest[a+1].p));
        if(stop) {
            double at=t<3.5?t-2.:t-3.5;
            double swing=(at*2.-s);
            if(swing>=0 && swing<1.) {
                signal.curves={};Expected[s]=0;
                double lift=80*std::sin(swing*std::numbers::pi);
                f.pose[a].p.z+=lift;f.pose[a+1].p.z+=lift;
            }
        }
    }
    if(clip==2) f.pose=dress(Lab.Rig,f.pose,Items[2]->fit.profile,Items[2]->fit.rise);
    if(stop && t<1.75) {
        // Continue the walk at its original phase while fading into the idle clip.
        // Root travel has already ended. Do not mix in a second trajectory.
        auto moving=Sample(t,1,id,dt);
        double alpha=(t-1.5)*4;
        alpha=alpha*alpha*(3-2*alpha);
        for(int j=Pelvis;j<Count;++j) {
            auto a=moving.pose[j],b=f.pose[j];
            a.p.x+=4500-moving.pose[Root].p.x;
            f.pose[j].p=a.p+(b.p-a.p)*alpha;
            auto q=FQuat::Slerp(FQuat(a.q.x,a.q.y,a.q.z,a.q.w),FQuat(b.q.x,b.q.y,b.q.z,b.q.w),alpha);
            f.pose[j].q={q.X,q.Y,q.Z,q.W};
        }
        Expected[0]=3;Expected[1]=t<1.70?0:3;
        if(t<1.70)f.legs[1].curves={};
        for(int s=0;s<2;++s) {
            int a=hip(s)+2;
            f.pose[a+1].p=f.pose[a].point(Lab.Rig.rest[a].local(Lab.Rig.rest[a+1].p));
        }
    }
    return f;
}

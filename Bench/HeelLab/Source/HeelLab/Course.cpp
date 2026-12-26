#include "Course.h"
#include "Variants.h"
#include "HHFloor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/HUD.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"

namespace course {
using namespace hh;
using namespace hh::motion;
enum Site { Up,Down,Across,Stairs,Edge,Deck,Jump,Use,Roof,Steps,Story };
struct Trial {Site site;int test,seconds;const TCHAR* title;};
constexpr Trial Trials[]={
    {Up,9,2,TEXT("up")},{Down,9,2,TEXT("down")},{Across,9,2,TEXT("cross")},
    {Stairs,9,3,TEXT("stairs")},{Edge,9,1,TEXT("edge")},{Deck,10,12,TEXT("deck")},
    {Jump,11,3,TEXT("jump")},{Use,12,8,TEXT("interact")},{Roof,13,3,TEXT("clearance")},
    {Steps,14,4,TEXT("materials")},{Story,0,7,TEXT("sequence")}};
constexpr int Runs=25;
int index(int run){return run<21?run/3:run-14;}
bool write(const FString& file,const FString& text) {
    return FFileHelper::SaveStringToFile(text,*file,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
FQuat rotation(Q q){auto v=reflect(q);return FQuat(v.x,v.y,v.z,v.w);}
bool equip(Player& player,Asset item) {
    auto& p=item->fit.profile;
    auto ticket=player.RequestEquip(p.id,p.revision);
    return ticket.state==State::AlreadyActive || player.Complete(ticket.id,item);
}
bool persist(const FString& path,Player& player,Asset item,bool missing,double& style) {
    auto data=player.Save();
    auto json=MakeShared<FJsonObject>();
    json->SetStringField(TEXT("profile"),UTF8_TO_TCHAR(data.profile.c_str()));
    json->SetNumberField(TEXT("revision"),data.revision);
    json->SetStringField(TEXT("rig"),UTF8_TO_TCHAR(data.rig.c_str()));
    json->SetNumberField(TEXT("style"),data.style);
    FString text;
    if(!FJsonSerializer::Serialize(json,TJsonWriterFactory<>::Create(&text)) || !write(path,text))return false;
    TSharedPtr<FJsonObject> loaded;
    if(!FFileHelper::LoadFileToString(text,*path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(text),loaded) ||
        loaded->Values.Num()!=4)return false;
    SaveData record{TCHAR_TO_UTF8(*loaded->GetStringField(TEXT("profile"))),
        TCHAR_TO_UTF8(*loaded->GetStringField(TEXT("rig"))),int(loaded->GetNumberField(TEXT("revision"))),
        loaded->GetNumberField(TEXT("style"))};
    TMap<FString,Asset> catalog;
    catalog.Add(UTF8_TO_TCHAR(item->fit.profile.id.c_str()),item);
    if(missing)catalog.Empty();
    style=player.Restore(record,catalog.FindRef(UTF8_TO_TCHAR(record.profile.c_str())));
    return !player.request() && !player.visible().foot[0].surface && style==(missing?0:.75);
}
}
using namespace course;

void FCourse::Pad::Move(hh::Transform at) {
    top=at;
    body->SetWorldLocationAndRotation(engine(at.point({0,0,-50})),rotation(at.q),false,nullptr,ETeleportType::TeleportPhysics);
}
bool FCourse::Pad::Contains(V v)const {
    auto d=top.local(v);
    return std::abs(d.x)<=x+.001 && std::abs(d.y)<=y+.001;
}
FCourse::Pad FCourse::Add(hh::Transform at,double x,double y,const TCHAR* name,bool mobile) {
    auto* actor=W.World->SpawnActor<AActor>();
    auto* box=NewObject<UBoxComponent>(actor);
    actor->SetRootComponent(box);
    box->SetMobility(mobile?EComponentMobility::Movable:EComponentMobility::Static);
    box->InitBoxExtent({x*.1,y*.1,5});
    box->SetCollisionProfileName(TEXT("BlockAll"));
    box->SetPhysMaterialOverride(NewObject<UPhysicalMaterial>(box,name));
    Pad pad{at,x,y,box,name};
    pad.Move(at);box->RegisterComponent();
    return pad;
}
bool FCourse::Configure() {
    variants::Reference ref;
    if(!ref.build(Base,Variant))return false;
    W.Lab.Rig=ref.rig;
    for(int i=0;i<4;++i) {
        auto item=std::make_shared<Shoe>();
        if(!variants::load(ref,i,item->fit,Failure))return false;
        for(int s=0;s<2;++s) {
            q65::Mesh mesh(item->fit,s,i);
            for(const auto& part:mesh.parts)if(part.sole)
                for(const auto& v:part.vertices)item->sole[s].push_back({v.m0,v.m1,v.blend});
        }
        W.Items[i]=item;
    }
    Data=MatrixHeader;Events.Reset();
    return true;
}
bool FCourse::Start(USkeletalMesh& mesh) {
    Hz=W.Hz;
    auto& ref=mesh.GetRefSkeleton();
    auto bind=[&](const TCHAR* name) {
        int i=ref.FindBoneIndex(name);
        if(i<0){Failure=name;return V{};}
        auto t=ref.GetRefBonePose()[i];
        for(i=ref.GetParentIndex(i);i>=0;i=ref.GetParentIndex(i))t*=ref.GetRefBonePose()[i];
        return core((t*FTransform(FRotator(0,-90,0))).GetLocation());
    };
    V spine=bind(TEXT("spine_05")),shoulder=bind(TEXT("upperarm_r")),elbow=bind(TEXT("lowerarm_r")),hand=bind(TEXT("hand_r"));
    Arm={spine-bind(TEXT("pelvis")),shoulder-spine,(shoulder-elbow).size(),(elbow-hand).size()};
    Finger=(hand-bind(TEXT("index_03_r"))).size();
    if(!Failure.IsEmpty() || Finger<50 || Arm.upper<150 || Arm.lower<150)return false;
    // The top plane, material and finite extent form the independent measurement reference.
    Ground.Add(Add({{0,0,0},Q::turn({0,1,0},-15)},1500,800,TEXT("Ramp")));
    Ground.Add(Add({{0,3000,0},Q::turn({0,1,0},15)},1500,800,TEXT("Ramp")));
    Ground.Add(Add({{0,6000,0},Q::turn({1,0,0},15)},1500,800,TEXT("Ramp")));
    Ground.Add(Add({{-800,9000,0},{}},800,800,TEXT("Tile")));
    for(int i=0;i<3;++i)Ground.Add(Add({{150.+300*i,9000,180.+180*i},{}},150,800,TEXT("Stair")));
    Ground.Add(Add({{0,12000,0},{}},800,800,TEXT("Deck"),true));
    Ground.Add(Add({{0,15000,0},{}},3000,1000,TEXT("Tile")));
    Ground.Add(Add({{-1000,18000,0},{}},1000,800,TEXT("Tile")));
    Ground.Add(Add({{1000,18000,0},{}},1000,800,TEXT("Soil")));
    Button=Add({{680,14850,1350},{}},20,40,TEXT("Key"),true);
    Chair=Add({{-130,15000,450},{}},120,230,TEXT("Chair"),true);
    Pedal=Add({{530,14900,170},{}},70,60,TEXT("Pedal"),true);
    Cover=Add({{420,15000,1680},{}},40,300,TEXT("Cover"));
    Ceiling=Add({{0,15000,2000},{}},350,350,TEXT("Roof"),true);
    for(auto* obj:{&Button,&Chair,&Pedal,&Cover})obj->body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    auto* actor=W.Body->GetOwner();
    Capsule=NewObject<UCapsuleComponent>(actor);Capsule->InitCapsuleSize(34,90);
    Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);Capsule->RegisterComponent();
    Camera=NewObject<UCameraComponent>(actor);Camera->SetAutoActivate(false);Camera->RegisterComponent();
    for(auto& box:Bones) {
        box=NewObject<UBoxComponent>(actor);box->InitBoxExtent({10,10,12});
        box->SetCollisionEnabled(ECollisionEnabled::NoCollision);box->RegisterComponent();
    }
    Data=TEXT("test,hz,trial,start,frame,phase,shoe,request,mode,dt,rootX,rootY,rootZ,leftX,leftZ,rightX,rightZ,loadL,loadR,goalX,goalY,goalZ,weight,hipZ,lockL,lockR,localX,localY,probes,M1,M2,M3,M4,M6,M7,events,maskL,maskR,error,residual,applied,deferred,goalId,actualX,actualY,actualZ,limitZ,binding_mm\n");
    Events=TEXT("trial,hz,frame,characterId,frameId,cycleId,side,marker,profileId,surfaceMaterial,x,y,z,intensity,sound\n");
    if(W.Testing && FParse::Param(FCommandLine::Get(),TEXT("HeelMatrix"))) {
        MatrixHeader=Data;Base=W.Lab.Rig;Variant=0;
        for(const auto& pad:Ground)Supports.Add(pad.body);
        W.Path=FPaths::ProjectSavedDir()/TEXT("Stage4");
        IFileManager::Get().MakeDirectory(*W.Path,true);
        return Configure();
    }
    Volumes=TEXT("hz,frame,shoe,capsuleZ,radius,halfHeight,cameraZ,boxCount,boxErrorMm,speed,stamina,hearingRadius\n");
    return true;
}

bool FCourse::Sample() {
    const auto& trial=Trials[index(Run)];
    auto site=trial.site;
    const auto& r=W.Lab.Rig;
    if(!Frame)W.Hero=std::make_shared<Player>();
    Player& hero=*W.Hero;
    double t=double(Frame)/Hz;
    auto at=[&](double when){return Frame==FMath::RoundToInt(when*Hz);};
    int start=Run<21?1+Run%3:site==Story || site==Roof?0:2;
    int request=Frame?-1:start,expected=start;
    auto& deck=Ground[7];
    if(!Frame) {
        if(!hero.BindRig(r,W.Items[0]) || !W.Other.BindRig(r,W.Items[0]))return false;
        deck.body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        hero.config={};
        for(auto& row:Contact)for(auto& tr:row)tr={};
    }
    auto requireRule=[&](bool ok,const TCHAR* rule){if(!ok && Failure.IsEmpty())Failure=rule;};
    Input f;f.id=Frame+1;f.dt=1./Hz;f.style=.75;f.character=17;f.clothing={CalfHigh,CalfHigh};
    auto& ctx=f.scene;ctx.time=t;ctx.arm=Arm;
    hh::Transform root{{0,15000,0},{}};
    V feet[2]{};
    int load[2]={3,3}; // expected H,B,T bit masks from the authored schedule
    Phase=trial.title;
    auto walk=[&](double time,int count,double x0,double y,double rise,double grade) {
        double u=std::clamp(time,0.,double(count));
        int step=int(u);
        double k=u-step;
        root.p={x0+300*u,y,rise*u+grade*(x0+300*u)};
        for(int s=0;s<2;++s) {
            double q=std::clamp(2*k-s,0.,1.);
            double progress=std::clamp((q-.26)/.53,0.,1.);
            double x=x0+300*(step+progress);
            // Lift before crossing a riser. Keep the trailing leg on its tread until unload.
            double z=rise*(step+std::min(q*4,1.))+grade*x+85*std::sin(q*std::numbers::pi);
            feet[s]=V{x,y,z}-root.p;
            if(q>1.e-6 && q<1.-1.e-6)load[s]=0;
        }
    };
    auto button=[&](V target,Q axes=Q{}) {
        ctx.mode=Mode::Button;
        ctx.action={"key",Effector::HandR,{Finger,0,0},{target,axes},{},1,5};
    };
    auto sit=[&](V where,double weight) {
        ctx.mode=Mode::Seat;
        ctx.seat={"seat",Effector::PelvisPoint,{0,0,0},{where,{}},{0,0,100},weight,10};
    };
    bool pair=false,denied=false,missing=false,unreachable=false;
    if(site<=Across)walk(t,2,-300,3000.*int(site),0,site==Across?0:std::tan(15*Rad)*(site==Up?1:-1));
    if(site==Stairs)walk(t,3,-225,9000,180,0);
    if(site==Edge) {
        root.p={-45,9000,180};
        load[0]=load[1]=2;
    }
    if(site==Deck) {
        double elapsed=std::min(10.,t);
        root={{1000*elapsed,12000,0},Q::turn({0,0,1},30*elapsed)};
        deck.Move(root);
        root.p=root.point({18*std::sin(elapsed*3),0,0});
        if(at(5)) {
            auto paused=f;paused.dt=0;Plan noop;
            auto id=hero.visible().id;
            requireRule(!hero.PrepareFrame(paused,noop) && hero.visible().id==id,TEXT("pause"));
        }
        if(t>10 && t<10.5) {
            Phase=TEXT("removed");deck.body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            load[0]=load[1]=0;
        } else if(t>=10.5) {
            Phase=TEXT("teleport");root={{t<11?200.:500.,15000,0},{}};
            f.teleport=at(10.5);
            if(t>=11)Phase=TEXT("gap");
            if(at(11))f.dt=.101;
        }
    }
    if(site==Jump) {
        int next=start%3+1;
        if(t<1) {
            ctx.mode=Mode::Run;Phase=TEXT("run");
            int leg=t<.5?0:1;double q=t*2-leg;
            root.p.x=600*t-600;
            feet[leg].x=110-300*q;
            feet[1-leg].z=100;
            load[leg]=4;load[1-leg]=0;
        } else if(t<2) {
            ctx.mode=Mode::Air;Phase=TEXT("air");
            root.p={600*(t-1),15000,1250*(t-1)*(2-t)};
            load[0]=load[1]=0;
            if(at(1.5))request=next;
        } else {
            root.p.x=600;Phase=TEXT("land");
            if(t>=2.3) {
                ctx.mode=Mode::Crouch;Phase=TEXT("crouch");
                ctx.maxPelvisZ=r.rest[Pelvis].p.z-300*std::min(1.,(t-2.3)*2);
            }
        }
        if(t>=1.5)expected=next;
    }
    if(site==Use) {
        if(t<1) {
            button(Button.top.p);Phase=TEXT("key");
        } else if(t<3) {
            double weight=std::clamp(std::min(t-1.,3.-t)*2,0.,1.);
            sit(Chair.top.p,weight);Phase=t<2?TEXT("sit"):TEXT("stand");
        } else if(t<3.5) {
            sit({0,15000,1300},1);Phase=TEXT("dangle");load[0]=load[1]=0;
        } else if(t<4.5) {
            Phase=TEXT("pedal");sit(Chair.top.p,1);ctx.mode=Mode::Vehicle;
            ctx.action={"pedal",Effector::BallR,{},Pedal.top,{0,0,0},1,5};
            load[0]=load[1]=0;
        } else if(t<5)Phase=TEXT("exit");
        else if(t<6.5) {
            pair=true;Phase=TEXT("pair");button({470,15000,1400});
            ctx.mode=Mode::Pair;ctx.critical=true;ctx.action.id="shared";ctx.action.tolerance=10;
            ctx.action.start=5;ctx.action.end=6.5;
            if(at(5.2))request=1;
            if(at(6))request=3;
        } else {
            expected=3;Phase=TEXT("release");
            if(t>=7) {button({5000,15000,1600});unreachable=true;Phase=TEXT("far");}
        }
    }
    if(site==Roof) {
        // Cosmetic mode. Drive collision and gameplay markers exclusively from clean animation.
        root.p.x=0;ctx.mode=Mode::Cover;
        hero.config.minPelvis=-100;
        Ceiling.Move({{0,15000,t<1?2100.:1810.},{}});
        FHitResult roof;
        if(!W.World->LineTraceSingleByChannel(roof,engine(root.p+V{0,0,1400}),engine(root.p+V{0,0,2400}),ECC_Visibility))return false;
        ctx.maxPelvisZ=std::min(Cover.top.p.z,core(roof.ImpactPoint).z)-(1700-r.rest[Pelvis].p.z);
        if(at(.5))request=1;
        if(t>=.5)expected=1;
        if(at(1.5)){request=3;denied=true;}
        if(t>=2) {
            ctx.mode=Mode::Walk;ctx.maxPelvisZ=core(roof.ImpactPoint).z-(1700-r.rest[Pelvis].p.z);
            Phase=TEXT("low");
            if(at(2.5)){request=3;denied=true;}
        }
    }
    if(site==Steps) {
        walk(t,2,-525,18000,0,0);
        f.soundAvailable=false;
        if(t>2)Phase=TEXT("swap");
        if(at(2.2))request=1;
        if(t>=2.2)expected=1;
        if(t>=3) {
            root.p.x=-600;Phase=TEXT("restore");
            if(t>=3.5){root.p.x=500;Phase=TEXT("missing");expected=0;f.style=0;}
            if(at(3) || at(3.5)) {
                missing=at(3.5);
                requireRule(persist(W.Path/FString::Printf(TEXT("save-%d.json"),Hz),hero,W.Items[1],missing,f.style),TEXT("restore"));
            }
        }
    }
    if(site==Story) {
        if(t<1) {walk(t,1,-525,9000,0,0);Phase=TEXT("bare");}
        else {
            expected=2;
            if(at(1))request=2;
            walk(t-2,3,-225,9000,180,0);
            Phase=TEXT("climb");
            if(t<1.3)Phase=TEXT("equip");
            else if(t<2){button({455,8850,1350});Phase=TEXT("key");}
            if(t>=5){sit({545,9000,990},std::min(1.,(t-5)*2));Phase=TEXT("sit");}
        }
    }
    f.pose=r.rest;f.heading=root.q;
    for(auto& bone:f.pose){bone.p=root.point(bone.p);bone.q=root.q*bone.q;}
    for(int s=0;s<2;++s) {
        int a=hip(s)+2;
        if(!f.flying())for(int j=a;j<=a+1;++j)f.pose[j].p=f.pose[j].p+root.q.apply(feet[s]-V{r.rest[a].p.x,0,0});
        for(int j=0;j<3;++j)f.legs[s].curves[j]=(load[s]&(1<<j))?1.:0.;
    }
    const int bones[]={Pelvis,KneeL,KneeR};
    if(site==Roof && !Frame) {
        Capsule->SetWorldLocation(engine(root.p+V{0,0,900}));
        Camera->SetWorldLocation(engine(root.p+V{0,0,1600}));
        for(int i=0;i<3;++i) {
            auto b=f.pose[bones[i]];
            Bones[i]->SetWorldLocationAndRotation(engine(b.p),rotation(b.q));
        }
    }
    if(request>=0 && !equip(hero,W.Items[request]))return false;

    int probes=0;
    auto commit=[&](Player& who,const Input& input,Plan& plan,hh::motion::Ground& hits) {
        for(int pass=0;pass<2;++pass) {
            if(!who.PrepareFrame(input,plan))return false;
            probes=Probe(*W.World,W.Body->GetOwner(),plan,who.config,hits,Supports);
            if(who.CommitFrame(input,plan,hits))return true;
        }
        return false;
    };
    heeltest::Observation m;
    auto measureArm=[&](const Output& sample) {
        const auto& a=sample.interaction;
        m.segment(sample.pose[Pelvis].p,a.spine,Arm.spine.size());
        m.segment(a.spine,a.shoulder,Arm.shoulder.size());
        m.segment(a.shoulder,a.elbow,Arm.upper);
        m.segment(a.elbow,a.hand.p,Arm.lower);
    };
    if(pair) {
        Input other=f;other.character=18;other.heading=Q::turn({0,0,1},180);
        other.scene.action.frame.q=other.heading;
        other.pose=r.rest;
        for(auto& bone:other.pose){bone.p=other.heading.apply(bone.p)+V{940,15000,0};bone.q=other.heading*bone.q;}
        Plan preview;hh::motion::Ground hits;
        if(!commit(W.Other,other,preview,hits))return false;
        const auto& o=W.Other.visible();
        requireRule(heeltest::bindingError(r,o.pose)<=heeltest::MaxBindingMm,TEXT("partner binding"));
        requireRule(o.id==f.id && o.interaction.success && o.foot[0].pivot>=0 && o.foot[1].pivot>=0,TEXT("partner"));
        measureArm(o);m.target(o.interaction.hand.point(ctx.action.marker),ctx.action.target());
    }
    if(!commit(hero,f,W.Preview,W.Hits))return false;
    if(W.Testing && Variant<0)W.RecordFrame(f,W.Hits,request);
    const auto& o=hero.visible();
    auto& p=o.pose;
    const double binding=heeltest::bindingError(r,p);
    requireRule(binding<=heeltest::MaxBindingMm,TEXT("leg binding"));
    int model=W.Index(o);
    auto& fit=o.shoe->fit;
    requireRule(probes==(f.flying() || ctx.mode==Mode::Vehicle?0:fit.profile.leg[0].count*2) && probes<=10,TEXT("probe budget"));
    requireRule((p[Root].p-f.pose[Root].p).size()<1.e-6,TEXT("trajectory"));
    requireRule(!o.limited && o.reason==(denied?"ClearanceDenied":unreachable?"InteractionUnreachable":missing?"MissingProfile":""),TEXT("solver"));
    requireRule(o.deferred==(pair && t>=5.2),TEXT("defer"));
    requireRule((o.event==Event::EquipFailed)==(denied || missing),TEXT("atomic refusal"));
    requireRule((o.event==Event::EquipApplied)==((request>0 && !pair && !denied) || (site==Use && at(6.5))),TEXT("publication"));
    if(ctx.mode==Mode::Crouch || site==Roof)requireRule(p[Pelvis].p.z<=ctx.maxPelvisZ+.001,TEXT("headroom"));
    V local{},goal{},actual{};
    double weight=0;
    if(ctx.seated()) {
        goal=ctx.seat.target();actual=p[Pelvis].p;weight=ctx.seat.weight;
        if(weight==1)m.target(actual,goal);
        V base=f.pose[Pelvis].p+V{0,0,fit.rise};
        requireRule((actual-(base*(1-weight)+goal*weight)).size()<.01,TEXT("seat blend"));
    }
    if(ctx.action.active(t)) {
        goal=ctx.action.target();weight=ctx.action.weight;
        if(ctx.mode==Mode::Vehicle)actual=fit.markers[1][1].world(p);
        else {measureArm(o);actual=o.interaction.hand.point(ctx.action.marker);}
        if(!unreachable) {
            m.target(actual,goal);
            requireRule(o.interaction.success,TEXT("action"));
        } else requireRule(!o.interaction.success && o.interaction.failed=="key" &&
            std::abs((goal-actual).size()-o.residual)<.01 && o.residual>100,TEXT("unreachable"));
    }
    if(site==Roof) {
        requireRule(Capsule->GetScaledCapsuleRadius()==34 && Capsule->GetScaledCapsuleHalfHeight()==90 &&
            (core(Capsule->GetComponentLocation())-root.p-V{0,0,900}).size()<.01 &&
            (core(Camera->GetComponentLocation())-root.p-V{0,0,1600}).size()<.01,TEXT("camera capsule"));
        double error=0;
        for(int i=0;i<3;++i) {
            auto b=f.pose[bones[i]];
            error=std::max(error,(core(Bones[i]->GetComponentLocation())-b.p).size());
            requireRule(Bones[i]->GetComponentTransform().Equals(FTransform(rotation(b.q),engine(b.p)),1.e-5) &&
                Bones[i]->GetScaledBoxExtent().Equals({10,10,12}),TEXT("hitbox"));
        }
        const GameState defaults;
        requireRule(Game.speed==defaults.speed && Game.stamina==defaults.stamina &&
            Game.hearingRadius==defaults.hearingRadius,TEXT("cosmetic mode"));
        Volumes+=FString::Printf(TEXT("%d,%d,%d,%.3f,%.3f,%.3f,%.3f,3,%.8f,%.3f,%.3f,%.3f\n"),Hz,Frame,model,
            core(Capsule->GetComponentLocation()).z,Capsule->GetScaledCapsuleRadius()*10.,
            Capsule->GetScaledCapsuleHalfHeight()*10.,core(Camera->GetComponentLocation()).z,error,
            Game.speed,Game.stamina,Game.hearingRadius);
    }
    for(int s=0;s<2;++s) {
        const auto& c=o.foot[s];
        int h=hip(s),a=h+2;
        for(int j=h+1;j<=a+1;++j)m.segment(p[j-1].p,p[j].p,(r.rest[j-1].p-r.rest[j].p).size());
        auto bend=std::acos(std::clamp((p[h+1].p-p[h].p).unit().dot((p[a].p-p[h+1].p).unit()),-1.,1.))/Rad;
        requireRule(bend>=.999 && bend<=155.001,TEXT("knee limit"));
        if(model!=expected || fit.profile.id!=W.Items[expected]->fit.profile.id ||
           o.hidden[s]!=(CalfHigh|W.Items[expected]->fit.profile.hide) ||
           std::abs(((p[a+1].p-p[a].p).size()-(r.rest[a+1].p-r.rest[a].p).size()))>.001)m.m7=1;
        if(f.flying())requireRule(std::abs(p[a].p.z-f.pose[a].p.z-fit.rise)<.01,TEXT("air fit"));
        if(site==Edge)requireRule(c.phase==Partial && c.pivot==1 && !c.down[0] &&
            fit.markers[s][0].world(p).z>175,TEXT("edge partial"));
        int mask=int(c.down[0])+2*int(c.down[1])+4*int(c.down[2]);
        requireRule(mask==load[s] && bool(c.surface)==bool(mask),TEXT("load"));
        auto surface=[&](V point)->const Pad* {
            for(const auto& pad:Ground)if(pad.Contains(point) && (&pad!=&deck || !(site==Deck && t>10)))return &pad;
            return nullptr;
        };
        for(int j=0;j<2;++j) {
            V point=fit.markers[s][j].world(p);
            auto* pad=surface(point);
            bool on=(load[s]&(1<<j))!=0;
            if(on && !pad)return false;
            if(f.teleport || f.dt>.1 || (site==Steps && (at(3) || at(3.5))))Contact[s][j]={};
            Contact[s][j].sample(m,on,c.down[j],point,pad?pad->top:hh::Transform{},V{},{0,0,1},model);
            if(on) {
                requireRule(W.Hits.hit[s][j].material==TCHAR_TO_UTF8(*pad->material),TEXT("material"));
                if(s==0 && c.pivot==j)local=pad->top.local(point);
            }
        }
        if(site==Deck && t>=10.5)requireRule(std::abs(p[a].p.x-root.p.x)<.01,TEXT("old anchor"));
        for(const auto& v:o.shoe->sole[s]) {
            V point=v.at(p);
            if(auto* pad=surface(point))m.depth(point,pad->top.p,pad->top.q.apply({0,0,1}));
        }
    }
    for(auto& ev:o.events) {
        requireRule(ev.characterId==17 && ev.frameId==f.id && ev.profileId==fit.profile.id && ev.marker==o.foot[ev.side].pivot &&
            (!f.flying()) && (site!=Steps || (ev.surfaceMaterial==(ev.position.x<0?"Tile":"Soil") && ev.sound==ev.surfaceMaterial)),TEXT("event"));
        Events+=FString::Printf(TEXT("%s,%d,%d,%llu,%llu,%llu,%d,%d,%s,%s,%.4f,%.4f,%.4f,%.3f,%s\n"),
            trial.title,Hz,Frame,ev.characterId,ev.frameId,ev.cycleId,ev.side,ev.marker,UTF8_TO_TCHAR(ev.profileId.data()),
            UTF8_TO_TCHAR(ev.surfaceMaterial.c_str()),ev.position.x,ev.position.y,ev.position.z,ev.intensity,UTF8_TO_TCHAR(ev.sound.c_str()));
    }
    if(site==Jump)requireRule(o.events.size()==(at(0)||at(.5)?1:at(2)?2:0),TEXT("jump events"));
    if(site==Steps && t>2)requireRule(o.events.empty(),TEXT("swap or restore event"));
    requireRule(m.pass(trial.test==9 || site==Story,pair || ctx.mode==Mode::Seat?10:5),TEXT("metrics"));
    Data+=FString::Printf(TEXT("T%02d,%d,%s,%d,%d,%s,%d,%d,%d,%.8f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%d,")
        TEXT("%.4f,%.4f,%.4f,%.4f,%.4f,%d,%d,%.5f,%.5f,%d,%.8f,%.8f,%.8f,%.8f,%.8f,%d,%d,%u,%u,%s,%.5f,%d,%d,%s,%.4f,%.4f,%.4f,%.3f,%.8f\n"),
        trial.test,Hz,trial.title,start,Frame,*Phase,model,request,int(ctx.mode),f.dt,root.p.x,root.p.y,root.p.z,
        f.pose[AnkleL].p.x,f.pose[AnkleL].p.z,f.pose[AnkleR].p.x,f.pose[AnkleR].p.z,load[0],load[1],
        goal.x,goal.y,goal.z,weight,p[Pelvis].p.z,o.foot[0].pivot,o.foot[1].pivot,local.x,local.y,probes,
        m.m1,m.m2,m.m3,m.m4,m.m6,m.m7,int(o.events.size()),o.hidden[0],o.hidden[1],UTF8_TO_TCHAR(o.reason.c_str()),o.residual,
        int(o.event==Event::EquipApplied),int(o.deferred),UTF8_TO_TCHAR(o.interaction.failed.c_str()),actual.x,actual.y,actual.z,
        ctx.maxPelvisZ>1.e10?-1.:ctx.maxPelvisZ,binding);
    return Failure.IsEmpty();
}

bool FCourse::Save() {
    return write(W.Path/FString::Printf(TEXT("repeat-%d.txt"),Hz),
        FString::Printf(TEXT("25 runs replay max %.9f mm\n"),W.ReplayMax)) &&
        write(W.Path/FString::Printf(TEXT("frames-%d.csv"),Hz),Data) &&
        write(W.Path/FString::Printf(TEXT("events-%d.csv"),Hz),Events) &&
        write(W.Path/FString::Printf(TEXT("volumes-%d.csv"),Hz),Volumes);
}
void FCourse::Tick(float dt) {
    if(Frame<0){++Frame;return;}
    if(W.Testing && std::abs(dt-1./Hz)>1.e-6)return W.Lab.End(TEXT("Course frequency"));
    if(W.Film && !W.Testing) {
        if(FScreenshotRequest::IsScreenshotRequested())return;
        if(W.Lab.bDemo) {
            if(Run>=20)return W.Lab.End(TEXT(""));
            if(Run<10)Run=10; // Stairs, edge and jump, all starting in pumps.
            if(Run==11)Run=13;
            if(Run==14)Run=19;
            W.Lab.View=0;
        } else {
            if(Shots==3)return W.Lab.End(TEXT(""));
            Run=13;W.Lab.View=Shots;
        }
    }
    for(int i=0;i<(W.Testing?25:1);++i) {
        if(!Sample())return W.Lab.End(FString::Printf(TEXT("Course variant %d run %d frame %d %s %s"),Variant,Run,Frame,*Failure,*Data.Right(310)));
        if(!W.Testing) {
            W.Lab.Draw();
            if(W.Lab.bDemo)W.Lab.CaptureDemo(FString::Printf(TEXT("edge-%03d.png"),Shots++));
            else if(W.Film && Frame%20==15)
                FScreenshotRequest::RequestScreenshot(W.Path/FString::Printf(TEXT("edge-%d.png"),Shots++),false,false,false);
        }
        if(++Frame==Hz*Trials[index(Run)].seconds) {
            if(Variant>=0) {
                Frame=0;
                if(++Run==21) {
                    if(!write(W.Path/FString::Printf(TEXT("matrix-%d-%d.csv"),Variant,Hz),Data))
                        return W.Lab.End(TEXT("Matrix export"));
                    Run=0;
                    if(++Variant==9)return W.Lab.End(TEXT(""));
                    if(!Configure())return W.Lab.End(TEXT("Variant ")+Failure);
                }
                continue;
            }
            if(W.Testing) {
                FString trial=FString::Printf(TEXT("%s-%02d"),Trials[index(Run)].title,Run);
                if(!W.Replay(trial,Frame))return W.Lab.End(TEXT("Course replay ")+trial);
            }
            Frame=0;
            if(++Run==Runs) {
                if(W.Testing)return W.Lab.End(Save()?TEXT(""):TEXT("Course export"));
                Run=0;Data.Reset();Events.Reset();Volumes.Reset();
            }
        }
    }
}
void FCourse::Draw(AHUD& hud) {
    auto root=W.Visible().pose[Root].p;
    auto line=[&](V a,V b) {
        auto p=hud.Project(W.Project(a)),q=hud.Project(W.Project(b));
        hud.DrawLine(p.X,p.Y,q.X,q.Y,FLinearColor(.07f,.16f,.25f),2);
    };
    for(auto& pad:Ground) {
        V d=pad.top.local(root);
        if(std::abs(d.y)>pad.y+100 || std::abs(d.x)>pad.x+1200)continue;
        V a=pad.top.point({-pad.x,0,0}),b=pad.top.point({pad.x,0,0});
        if(W.Lab.View==1) {
            if(std::abs(d.x+(Phase==TEXT("edge")?130.:0.))>pad.x)continue;
            a=pad.top.point({d.x,-pad.y,0});b=pad.top.point({d.x,pad.y,0});
        }
        if(W.Lab.View==2) {
            for(double x:{-pad.x,pad.x})line(pad.top.point({x,-pad.y,0}),pad.top.point({x,pad.y,0}));
        } else {
            line(a,b);
            if(W.Lab.View==0)line(a,a-V{0,0,180});
        }
    }
    hud.DrawText(TEXT("HHDEV    /    ")+Phase+FString::Printf(TEXT("    /    %d Hz"),Hz),
        FLinearColor(.01f,.05f,.1f),36,658,GEngine->GetMediumFont(),1.4f);
}



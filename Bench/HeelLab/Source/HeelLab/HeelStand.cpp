#include "HeelStand.h"
#include "HeelPerf.h"
#include "WalkLab.h"
#include "InputCoreTypes.h"
#include "Dom/JsonObject.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"
#include "GameFramework/PlayerController.h"

namespace {
bool Write(const FString& Path,const FString& Data) {
    return FFileHelper::SaveStringToFile(Data,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
}

void FHeelStand::End(const FString& Reason) {
    bDone=true;
    if (!Reason.IsEmpty()) { UE_LOG(LogTemp,Error,TEXT("HeelStand failed: %s"),*Reason); }
    else { UE_LOG(LogTemp,Display,TEXT("HeelStand OK")); }
    if ((bTest || bCapture || FParse::Param(FCommandLine::Get(),TEXT("HeelMVP"))) && !GIsEditor)
        FPlatformMisc::RequestExitWithStatus(false,Reason.IsEmpty()?0:1);
}

bool FHeelStand::Prepare(FString& Error) {
    using namespace hh;
    auto* Quinn=LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    if(!Quinn) { Error=TEXT("Run the template setup in Run.ps1"); return false; }
    Rig = {};
    if(!ReadRig(*Quinn,TEXT("Quinn@58902052"),Rig,Error)) return false;
    if(FMath::Abs(Rig.ankleZ-81.2863)>.01 ||
       FMath::Abs((Rig.rest[HipL].p-Rig.rest[KneeL].p).size()-457.52037)>.01)
        { Error=TEXT("Unexpected Quinn calibration"); return false; }
    Rig=q65::reference(Rig);
    auto Why=Subject.BindRig(Rig,"test.human@1");
    if(!Why.empty()) { Error=UTF8_TO_TCHAR(Why.c_str());return false; }
    Rig=Subject.skeleton();
    if(!calibrate(Rig,q65::bare(),Fits[0]).empty()) { Error=TEXT("Invalid Q65"); return false; }
    for(int i=1;i<4;i++) Models.Add(UTF8_TO_TCHAR(q65::Models[i]));
    const TCHAR* Profiles[]={TEXT("bare"),TEXT("flat"),TEXT("pump"),TEXT("platform")};
    const TCHAR* Ids[]={TEXT("barefoot"),TEXT("hhdev.flat.20"),TEXT("hhdev.pump.100"),TEXT("hhdev.platform.150")};
    for(int i=0;i<4;++i) {
        if(i) {
            FString File=FPaths::Combine(FPaths::ProjectDir(),TEXT("Profiles"),FString(Profiles[i])+TEXT(".json"));
            FString Json;
            if(!FFileHelper::LoadFileToString(Json,*File)) { Error=File; return false; }
            if(i==2) PumpJson=Json;
            if(!Catalog.Install(Json,File,Rig,Models,Error)) return false;
            const auto* Found=Catalog.Find(Ids[i]);
            if(!Found || Found->profile.model!=q65::Models[i]) { Error=TEXT("Fixture mismatch: ")+File; return false; }
            Fits[i]=*Found;
        }
        for(int s=0;s<2;++s) {
            auto& Mesh=Shapes.Emplace_GetRef(Fits[i],s,i);
            if(Fits[i].profile.leg[s].count!=(i==1?5:3) || Fits[i].profile.flexible!=(i<2)) {
                Error=TEXT("Q65 marker set or sole incompatible with model"); return false;
            }
            for(int j=0;j<Fits[i].profile.leg[s].count;++j) {
                if(Mesh.pins[j].part<0 || (Mesh.marker(j,Fits[i].calibrated)-Fits[i].markers[s][j].world(Fits[i].calibrated)).size()>.001) {
                    Error=FString::Printf(TEXT("Marker mismatch %d/%d/%d"),i,s,j);
                    return false;
                }
            }
        }
    }
    if(bTest) {
        FString Rest=TEXT("shoe,bone,ue_index,ue_parent,x_mm,y_mm,z_mm,qx,qy,qz,qw\n");
        for(int i=0;i<4;++i) for(int j=0;j<Count;++j) {
            const auto& T=Fits[i].calibrated[j];
            Rest+=FString::Printf(TEXT("%d,%d,%d,%d,%.10f,%.10f,%.10f,%.12f,%.12f,%.12f,%.12f\n"),
                i,j,Rig.index[j],Rig.parent[j],T.p.x,T.p.y,T.p.z,T.q.x,T.q.y,T.q.z,T.q.w);
        }
        if(!Write(Output/TEXT("calibration.csv"),Rest)) { Error=TEXT("Cannot save calibration");return false; }
    }
    return true;
}

bool FHeelStand::VerifyInvalid() {
    using namespace hh;
    const auto& Active=Subject.current();
    const auto OldId=Active.id;
    const FString Id=TEXT("hhdev.pump.100");
    const TCHAR* Paths[]={TEXT("schemaVersion"),TEXT("frontStackMm"),TEXT("model"),TEXT("left.markers.B"),
        TEXT("rig"),TEXT("left.footPitchDeg"),TEXT("hide[0]"),TEXT("symmetric"),TEXT("right"),
        TEXT("postureWeight"),TEXT("horizontalRunMm"),TEXT("revision"),TEXT("left.markers.H")};
    Errors=TEXT("case\tmessage\tactive\tframe\tbefore_rev\tafter_rev\tmodel\n");
    for(int i=0;i<UE_ARRAY_COUNT(Paths);++i) {
        TSharedPtr<FJsonObject> O;
        if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PumpJson),O)) return false;
        const auto Left=O->GetObjectField(TEXT("left"));
        const auto Mark=Left->GetObjectField(TEXT("markers"));
        switch(i) {
            case 0: O->SetNumberField(TEXT("schemaVersion"),2); break;
            case 1: O->SetNumberField(TEXT("frontStackMm"),-1); break;
            case 2: O->SetStringField(TEXT("model"),TEXT("missing@0")); break;
            case 3: Mark->RemoveField(TEXT("B")); break;
            case 4: O->SetStringField(TEXT("rig"),TEXT("test.human@2")); break;
            case 5: Left->SetNumberField(TEXT("footPitchDeg"),90); break;
            case 6: O->SetArrayField(TEXT("hide"),{MakeShared<FJsonValueString>(TEXT("unknown"))}); break;
            case 7: O->SetStringField(TEXT("symmetric"),TEXT("false")); break;
            case 8: O->SetBoolField(TEXT("symmetric"),false); break;
            case 9: O->SetNumberField(TEXT("postureWeight"),1.1); break;
            case 10: O->SetNumberField(TEXT("horizontalRunMm"),0); break;
            case 11: O->SetNumberField(TEXT("revision"),2.5); break;
            case 12: Mark->SetArrayField(TEXT("H"),{}); break;
        }
        FString Mutated,Error;
        FJsonSerializer::Serialize(O.ToSharedRef(),TJsonWriterFactory<>::Create(&Mutated));
        if(!Write(Output/FString::Printf(TEXT("invalid-%02d.json"),i+1),Mutated)) return false;
        if(Catalog.Install(Mutated,Id,Rig,Models,Error) || !Error.Contains(Paths[i]) || !Error.Contains(Id) ||
           !Catalog.Find(Id) || Catalog.Find(Id)->profile.model!="shoe.pump@2" ||
           Catalog.Find(Id)->profile.revision!=3 || Subject.current().revision!=3 ||
           Subject.current().id!=OldId || Subject.current().profile!="hhdev.pump.100") return false;
        Errors+=FString::Printf(TEXT("%d\t%s\t%s\t%llu\t%d\t%d\t%s\n"),i+1,*Error,*Id,OldId,
            Fits[2].profile.revision,Subject.current().revision,UTF8_TO_TCHAR(Subject.current().model.c_str()));
    }
    TSharedPtr<FJsonObject> Test;
    if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PumpJson),Test)) return false;
    Test->SetArrayField(TEXT("hide"),{MakeShared<FJsonValueString>(TEXT("toes")),MakeShared<FJsonValueString>(TEXT("forefoot"))});
    FString Example,Reason;
    FJsonSerializer::Serialize(Test.ToSharedRef(),TJsonWriterFactory<>::Create(&Example));
    hh::Catalog ExampleCatalog;
    if(!ExampleCatalog.Install(Example,Id,Rig,Models,Reason) || !ExampleCatalog.Find(Id) ||
       ExampleCatalog.Find(Id)->profile.hide!=(Toes|Forefoot) || ExampleCatalog.Find(Id)->rise!=Fits[2].rise) return false;
    Test->SetBoolField(TEXT("symmetric"),false);
    const auto Copy=Test->GetObjectField(TEXT("left"));
    Test->SetObjectField(TEXT("right"),Copy);
    Test->RemoveField(TEXT("sound")); Test->RemoveField(TEXT("postureWeight"));
    FString Text,Error;
    FJsonSerializer::Serialize(Test.ToSharedRef(),TJsonWriterFactory<>::Create(&Text));
    Profile P;
    return Parse(Text,Id,P,Error) && P.style==0 && P.sound.empty() && P.leg[1].pitch==31 &&
        Fits[1].profile.leg[1].markers[3].y==32 && Fits[1].markers[0][2].bone==ToeL &&
        Fits[2].markers[1][2].bone==AnkleR && !Parse(TEXT("{"),TEXT("broken.json"),P,Error) && Error.Contains(TEXT("broken.json"));
}

bool FHeelStand::Measure(int Index,double Amount,bool Stance,double Dt) {
    using namespace hh;
    const Fit& FitData=Fits[Index];
    const Pose Base=q65::control(Rig,Amount);
    const Mask Clothing={CalfHigh,CalfLow|Heel};
    const Frame Input=Subject.PrepareFrame(++Sequence,Base,Clothing);
    Result Solved;
    if(!Subject.SolveFrame(Input,{Input.id},&FitData,Solved) || !Subject.CommitFrame(Input,std::move(Solved))) return false;
    const Result& Seen=Subject.current();
    if(Seen.model!=q65::Models[Index] || (Seen.pose[Root].p-Base[Root].p).size()>.0001 ||
       std::abs((Seen.pose[Root].q*Base[Root].q.inverse()).w-1)>.00001) return false;
    if(!Index) for(int j=0;j<Count;++j) {
        if((Seen.pose[j].p-Base[j].p).size()>.0001 ||
            std::abs((Seen.pose[j].q*Base[j].q.inverse()).w-1)>.00001) return false;
    }
    for(int s=0;s<2;++s) {
        const int h=hip(s),a=h+2;
        const auto& P=Seen.pose;
        const auto& M=Shapes[2*Index+s];
        heeltest::Observation O;
        uint32 Expected=Clothing[s] | (Index ? uint32(Toes|Forefoot|Heel) : 0u);
        O.revisions(Seen.model==q65::Models[Index]?Index:-1,
            Seen.profile==FitData.profile.id && Seen.revision==FitData.profile.revision?Index:-2,
            Seen.hidden[s]==Expected?Index:-3);
        for(int j=h;j<a+1;++j)
            O.segment(P[j].p,P[j+1].p,(Rig.rest[j+1].p-Rig.rest[j].p).size());
        V A=P[a].p;
        double PinError=0;
        for(int j=0;j<FitData.profile.leg[s].count;++j) {
            const V X=M.marker(j,P);
            PinError=FMath::Max(PinError,(X-FitData.markers[s][j].world(P)).size());
            if(j!=2 || !FitData.profile.flexible) for(int k=0;k<j;++k) {
                if(k==2 && FitData.profile.flexible) continue;
                O.rigid(X,M.marker(k,P),(M.marker(j,FitData.calibrated)-M.marker(k,FitData.calibrated)).size());
            }
            if(j<2) Anchors[s][j].sample(O,Stance,Stance && FMath::Abs(X.z)<=3,X,{},{},{0,0,1},Index);
        }
        for(const auto& Part:M.parts) {
            if(Part.region & Seen.hidden[s]) continue;
            const auto& Vert=Part.vertices;
            for(size_t j=0;j<Vert.size();++j) {
                V Y=Vert[j].pos(P);
                if(Part.sole) O.depth(Y,{},{0,0,1});
                if(Part.rigid) {
                    const auto& Other=Vert[(j+Vert.size()/2)%Vert.size()];
                    O.rigid(Y,Other.pos(P),(Vert[j].pos(FitData.calibrated)-Other.pos(FitData.calibrated)).size());
                }
            }
        }
        const V Forward=P[a].q.apply(Base[a].q.inverse().apply({1,0,0}));
        const double Pitch=std::atan2(-Forward.z,Forward.x)/Rad;
        const double ToeGap=M.marker(2,P).z;
        const double Pivot=(A-(Base[a].p+V{0,0,q65::Heights[Index]-65})).size();
        const bool Ok=O.pass() && Pivot<.001 && PinError<.001 &&
            (!Stance || (FMath::Abs(A.z-q65::Heights[Index])<=1 && FMath::Abs(ToeGap-7)<.001 &&
            FMath::Abs(Pitch-(Index>=2?31:0))<.1));
        Rows+=FString::Printf(TEXT("%s,%d,%llu,%.9f,%d,%d,%.8f,%.6f,%.6f,%.6f,%.7f,%.7f,%.7f,%.7f,%.7f,%s,%.7f,%.7f,%d,%s,"),
            Stance?TEXT("T01"):TEXT("T02"),Hz,Sequence,Dt,Index,s,Amount,A.z,Pitch,ToeGap,Pivot,PinError,O.m1,O.m2,O.m3,
            O.interaction?TEXT("active"):TEXT("NA"),O.m5,O.m6,O.m7,Ok?TEXT("PASS"):TEXT("FAIL"));
        Rows+=FString::Printf(TEXT("%.9f,%s,%s,%s,%d,%u,%u,%d,%d,%d"),double(Step)/Hz,
            Dt==0?TEXT("remove"):Stance?TEXT("stand"):TEXT("flex"),UTF8_TO_TCHAR(Seen.model.c_str()),
            UTF8_TO_TCHAR(Seen.profile.c_str()),Seen.revision,Seen.hidden[s],Clothing[s],int(Stance),int(O.contact),int(O.missed));
        for(int j=0;j<3;++j) {
            V X=M.marker(j,P);
            Rows+=FString::Printf(TEXT(",%.7f,%.7f,%.7f"),X.x,X.y,X.z);
        }
        Rows+=TEXT("\n");
        if(!Ok) return false;
    }
    return true;
}

void FHeelStand::CaptureDemo(const FString& Name) {
    auto dir=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Demo"));
    IFileManager::Get().MakeDirectory(*dir,true);
    FScreenshotRequest::RequestScreenshot(dir/Name,false,false,false);
}
void FHeelStand::Start(UWorld* InWorld) {
    World=InWorld;
    bTest=FParse::Param(FCommandLine::Get(),TEXT("HeelVerify"));
    bDemo=FParse::Param(FCommandLine::Get(),TEXT("HeelDemo"));
    bCapture=bDemo || FParse::Param(FCommandLine::Get(),TEXT("HeelCapture"));
    Output=FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("Stage1")));
    IFileManager::Get().MakeDirectory(*Output,true);
    FString Error;
    if(!Prepare(Error)) return End(Error);
    Original=Rig;
    if(FParse::Param(FCommandLine::Get(),TEXT("HeelPerf"))) {
        bTest=true;
        Output=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Stage4"));
        IFileManager::Get().MakeDirectory(*Output,true);
        Perf=MakeShared<FHeelPerf>();
        if(!Perf->Start(*World,Rig,Fits[1],Fits[0],Shapes,Output))End(TEXT("Perf init"));
        return;
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("HeelRange"))) {
        bRange=true;
        Output=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Stage4"));
        IFileManager::Get().MakeDirectory(*Output,true);
        if(bCapture) {
            if(!SetGallery())return End(TEXT("Gallery"));
            Display();return;
        }
        bTest=true;
        return End(RangeCheck(Error)?FString():TEXT("T15 ")+Error);
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("HeelMVP")) || FParse::Param(FCommandLine::Get(),TEXT("HeelMotion"))) {
        Motion=MakeShared<FWalkLab>(*this);
        Motion->Start();
        return;
    }
    if(!bTest) { Display();return; }
    if(!FParse::Value(FCommandLine::Get(),TEXT("FPS="),Hz) || (Hz!=30 && Hz!=60 && Hz!=120))
        return End(TEXT("Invalid FPS"));
    Rows=TEXT("test,hz,frame_id,dt_s,shoe,side,flex,ankle_mm,pitch_deg,toe_gap_mm,pivot_error_mm,pin_error_mm,M1_mm,M2_mm,M3_pct,M4_mm,M5_mm,M6_mm,M7_frames,status,")
         TEXT("time_s,event,model,profile,revision,mask,clothing,expected,contact,missed,H_x_mm,H_y_mm,H_z_mm,B_x_mm,B_y_mm,B_z_mm,T_x_mm,T_y_mm,T_z_mm\n");
    Step=-Hz;
}

void FHeelStand::Tick(float Dt) {
    if(bDone) return;
    if(Perf) {
        FString error;
        if(Perf->Tick(Dt,error))End(error);
        return;
    }
    if(Motion) return Motion->Tick(Dt);
    if(!bTest) {
        if(bCapture) {
            ++Step;
            if(bDemo && bRange) {
                if(Step<=0)return;
                const int k=Step-1;
                if(k>=450)return End(TEXT(""));
                if(k%150==0) {
                    View=(k/150)*3;
                    if(!SetGallery())return End(TEXT("Gallery"));
                }
                const double u=double(k%150)/150;
                Flex=k>=300?.64*FMath::Square(FMath::Sin(2*PI*u)):0.;
                Draw();
                CaptureDemo(FString::Printf(TEXT("gallery-%03d.png"),k));
                return;
            }
            if(Step==12) {
                FString Name=bRange?FString::Printf(TEXT("range-%d.png"),View):FString::Printf(TEXT("view-%d.png"),View);
                FScreenshotRequest::RequestScreenshot(FPaths::Combine(Output,Name),false,false,false);
            }
            if(Step>=16 && !FScreenshotRequest::IsScreenshotRequested()) {
                if(++View==(bRange?12:9)) return End(TEXT(""));
                if(bRange) {
                    Step=0;
                    if(!SetGallery())return End(TEXT("Gallery"));
                    Draw();return;
                }
                Step=0; Flex=View>=6?.5:View>=3?1.:0.; Draw();
            }
        } else if(auto* PC=World->GetFirstPlayerController()) {
            bool Dirty=false;
            const FKey Keys[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four};
            for(int i=0;i<4;++i) if(PC->WasInputKeyJustPressed(Keys[i])) {Focus=i; Dirty=true;}
            if(PC->WasInputKeyJustPressed(EKeys::Zero)) {Focus=-1;Dirty=true;}
            if(PC->WasInputKeyJustPressed(EKeys::V)) {View=(View+1)%3;Dirty=true;}
            if(PC->WasInputKeyJustPressed(EKeys::SpaceBar)) {Flex=Flex>0?0:1; Dirty=true;}
            if(PC->WasInputKeyJustPressed(EKeys::Right)) {Flex=FMath::Min(1.,Flex+.05);Dirty=true;}
            if(PC->WasInputKeyJustPressed(EKeys::Left)) {Flex=FMath::Max(0.,Flex-.05);Dirty=true;}
            if(Dirty) Draw();
        }
        return;
    }
    if(++Step<0) return;
    if(FMath::Abs(Dt-1./Hz)>1e-6) return End(TEXT("Delta time"));
    // Four 1s blocks. First half is planted, second half flexes out and back.
    int Index=Step/Hz;
    double T=double(Step%Hz)/Hz;
    double Bend=T<.5?0.:std::pow(std::sin((T-.5)*2*std::numbers::pi),2);
    FString Name=FPaths::Combine(Output,FString::Printf(TEXT("samples-%d.csv"),Hz));
    if(!Measure(Index,Bend,T<.5,Dt)) { Write(Name,Rows);return End(TEXT("Measurement failure")); }
    if(Step==2*Hz && !VerifyInvalid()) return End(TEXT("Catalog failure"));
    if(Step%Hz==Hz-1) {
        if(!Measure(0,0,false,0) || Subject.current().hidden!=hh::Mask{hh::CalfHigh,hh::CalfLow|hh::Heel})
            return End(TEXT("Unequip failed"));
    }
    if(Step+1==4*Hz) {
        if(!Write(Name,Rows) || !Write(FPaths::Combine(Output,FString::Printf(TEXT("reject-%d.tsv"),Hz)),Errors))
            return End(TEXT("Could not save measurements"));
        End(TEXT(""));
    }
}

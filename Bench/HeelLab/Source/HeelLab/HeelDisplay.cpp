#include "HeelStand.h"
#include "WalkLab.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#endif

void FHeelStand::Display() {
    auto* PC=World->GetFirstPlayerController();
    auto* Mat=LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Engine/EngineDebugMaterials/VertexColorViewMode_ColorOnly.VertexColorViewMode_ColorOnly"));
    if(!PC || !Mat) return End(TEXT("Missing viewport or material"));
    auto* Camera=World->SpawnActor<ACameraActor>(FVector(0,240,0),FRotator(0,-90,0));
    auto* Lens=Camera->GetCameraComponent();
    Lens->SetProjectionMode(ECameraProjectionMode::Orthographic);
    Lens->SetOrthoWidth(Motion?204.f:148.f);
    Lens->SetAutoCalculateOrthoPlanes(false);
    Lens->SetOrthoNearClipPlane(1); Lens->SetOrthoFarClipPlane(800);
    Lens->SetAspectRatio(2.f);
    Lens->SetConstraintAspectRatio(true);
    auto& PP=Lens->PostProcessSettings;
    PP.bOverride_AutoExposureMethod=true; PP.AutoExposureMethod=AEM_Manual;
    PP.bOverride_AutoExposureApplyPhysicalCameraExposure=true; PP.AutoExposureApplyPhysicalCameraExposure=false;
    PP.bOverride_AutoExposureBias=true; PP.AutoExposureBias=0;
    PC->bAutoManageActiveCameraTarget=false;
    PC->SetViewTarget(Camera);
    AActor* Owner=World->SpawnActor<AActor>();
    auto* Component=NewObject<UProceduralMeshComponent>(Owner);
    Owner->SetRootComponent(Component);
    Component->RegisterComponent();
    Component->SetMaterial(0,Mat);
    Surfaces.Add(Component);
    Draw();
#if WITH_EDITOR
    if(bCapture) FAssetCompilingManager::Get().FinishAllCompilation();
#endif
}

void FHeelStand::Draw() {
    using namespace hh;
    TArray<FVector> Points,Normals;
    TArray<FLinearColor> Colors;
    TArray<int32> Faces;
    const int Mode=View%3;
    auto quad=[&](double l,double r,double b,double t,uint32 Color,double Depth) {
        const int Start=Points.Num();
        for(auto Vtx:{FVector(l,Depth,b),FVector(r,Depth,b),FVector(r,Depth,t),FVector(l,Depth,t)}) {
            Points.Add(Vtx); Normals.Add({0,1,0});
            Colors.Add(FLinearColor::FromSRGBColor(FColor(Color>>16,Color>>8,Color)));
        }
        for(int i:{0,1,2,2,3,0,2,1,0,0,3,2}) Faces.Add(Start+i);
    };
    quad(-300,300,-180,180,0xb6c4cf,-150);
    const double Zoom=Focus<0?1:1.75;
    if(Mode!=2 && Flex==0 && !(Motion && Motion->OnCourse())) {
        const double Ground=Motion?-33.:Focus<0?-29.5:-13.6*Zoom;
        quad(-300,300,-180,Ground,0x899cae,-140);
        quad(-300,300,Ground-.12,Ground,0x52667c,-130);
    }
    for(int i=0;i<4;++i) {
        if(Focus>=0 && Focus!=i) continue;
        const double X=Focus<0?(i-1.5)*33:0;
        Result State;
        if(Motion) {
            const auto& shown=Motion->Visible();
            if(Motion->Index(shown)!=i)continue;
            State.pose=shown.pose;State.hidden=shown.hidden;
        } else {
                const auto FrameData=Subject.PrepareFrame(++Sequence,q65::control(Rig,Flex),{});
            Result R;
            if(!Subject.SolveFrame(FrameData,{FrameData.id},&Fits[i],R) ||
               !Subject.CommitFrame(FrameData,std::move(R))) return End(TEXT("Preview solve"));
            State=Subject.current();
        }
        for(int s=0;s<((Mode || Motion)?2:1);++s) {
            const V A=State.pose[hip(s)+2].p;
            auto Project=[&](V v) {
                if(Motion)return Motion->Project(v);
                v=v-A;
                v.z+=bRange?Fits[i].profile.leg[s].ankleZ:q65::Heights[i];
                const double Z=v.z-(Focus<0?295:136)+Flex*25;
                const double Pair=(s?1:-1)*65.;
                FVector D;
                if(Mode==0) D={v.x-65-30*Flex,-v.y,Z};
                else if(Mode==1) D={v.y+Pair,v.x,Z};
                else D={v.y+Pair,-v.z,v.x-65};
                if(bDemo && bRange && Step>0) {
                    const double u=double((Step-1)%150)/150;
                    const double yaw=(Step<=150?-1:1)*(.5-.5*FMath::Cos(2*PI*u))*63.;
                    D=D.RotateAngleAxis(yaw,FVector::UpVector);
                }
                return D*(Zoom*.1)+FVector(X,0,0);
            };
            int Seam=-1;
            auto EmitParts=[&](const q65::Mesh& Mesh,bool FootOnly) {
              for(const auto& Part:Mesh.parts) {
                if(FootOnly && !(Part.region & (Heel|Forefoot|Toes))) continue;
                if(Part.region & State.hidden[s]) continue;
                const int Start=Points.Num();
                for(const auto& P:Part.vertices) {
                    Points.Add(Project(P.pos(State.pose)));
                    Normals.Add(FVector::ZeroVector);
                }
                for(size_t j=0;j<Part.faces.size();j+=3) {
                    const int a=Start+Part.faces[j],b=Start+Part.faces[j+1],c=Start+Part.faces[j+2];
                    FVector N=FVector::CrossProduct(Points[c]-Points[a],Points[b]-Points[a]).GetSafeNormal();
                    for(int t:{a,b,c}) Normals[t]+=N;
                    for(int t:{a,b,c,c,b,a}) Faces.Add(t);
                }
                // Skin rings at the section boundaries share normals when both regions are visible.
                const int LastRing=Points.Num()-q65::Mesh::N-2;
                const bool Join=Seam>=0 && Part.region && Points[Start].Equals(Points[Seam],1.e-5);
                if(Join) for(int j=0;j<q65::Mesh::N;++j) Normals[Start+j]+=Normals[Seam+j];
                auto RGB=Part.color;
                auto BaseColor=FLinearColor::FromSRGBColor(FColor(RGB>>16,RGB>>8,RGB));
                for(int j=Start;j<Points.Num();++j) {
                    auto& N=Normals[j];
                    if(j<LastRing || j>=LastRing+q65::Mesh::N || !Part.region) N.Normalize();
                    const auto L=N.GetSafeNormal();
                    float Light=.38f+.83f*FMath::Max(0.,L.Dot(FVector(-.42,.58,.7)))+
                        .5f*FMath::Max(0.,L.Dot(FVector(.94,-.1,.35)));
                    auto C=BaseColor*Light;
                    C.A=1;
                    Colors.Add(C);
                    if(Join && j<Start+q65::Mesh::N) Colors[Seam+j-Start]=C;
                }
                Seam=Part.region?LastRing:-1;
              }
            };
            EmitParts(Shapes[2*i+s],false);
            if(i && !bRange) EmitParts(Shapes[s],true);
        }
    }
    for(auto& N:Normals) N.Normalize();
    Surfaces[0]->CreateMeshSection_LinearColor(0,Points,Faces,Normals,TArray<FVector2D>{},Colors,
        TArray<FProcMeshTangent>{},false);
}

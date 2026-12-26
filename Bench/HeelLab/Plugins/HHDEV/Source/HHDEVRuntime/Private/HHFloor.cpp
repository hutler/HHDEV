#include "HHFloor.h"
#include "HHAdapter.h"
#include "Engine/World.h"
#include "Components/PrimitiveComponent.h"
#include "Components/BoxComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

int hh::motion::Probe(UWorld& world,const AActor* owner,const Plan& plan,const Config& config,Ground& ground,Candidates candidates) {
    ground={};ground.id=plan.id;
    if(plan.skipGround)return 0;
    FCollisionQueryParams params(SCENE_QUERY_STAT(HHFloor),false,owner);
    params.bReturnPhysicalMaterial=true;
    int count=0;
    for(int s=0;s<2;++s) for(int j=0;j<plan.probes(s);++j) {
        V predicted=plan.marker(s,j);
        FHitResult result;
        ++count;
        // A ray has zero radius, including for the narrow stiletto tip.
        FVector start=engine(predicted+V{0,0,config.up}),end=engine(predicted-V{0,0,config.down});
        if(candidates.IsEmpty()) {
            if(!world.LineTraceSingleByChannel(result,start,end,ECC_Visibility,params))continue;
        } else {
            for(const auto& weak:candidates) {
                auto* shape=weak.Get();
                if(!shape || shape->GetOwner()==owner || !shape->IsQueryCollisionEnabled() ||
                    shape->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block)continue;
                FHitResult local;
                if(shape->LineTraceComponent(local,start,end,params) && local.Time<=result.Time)result=local;
            }
        }
        auto* component=result.GetComponent();
        if(!component || result.bStartPenetrating) continue;
        auto& hit=ground.hit[s][j];
        hit.surface=uint64(component->GetUniqueID())+1;
        hit.allowed=!component->ComponentHasTag(TEXT("HHNoSupport"));
        hit.moving=component->Mobility==EComponentMobility::Movable;
        if(auto* box=Cast<UBoxComponent>(component)) {
            FVector size=box->GetScaledBoxExtent()*10.;
            hit.halfBox={size.X,size.Y,size.Z};
        }
        hit.point=core(result.ImpactPoint);
        hit.normal=core(result.ImpactNormal).unit();
        hit.transform.p=core(component->GetComponentLocation());
        auto rot=component->GetComponentQuat();
        hit.transform.q=reflect({rot.X,rot.Y,rot.Z,rot.W});
        TCHAR material[FName::StringBufferSize];
        GetFNameSafe(result.PhysMaterial.Get()).ToString(material);
        hit.material=TCHAR_TO_UTF8(material);
    }
    return count;
}

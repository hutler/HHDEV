#pragma once
#include "CoreMinimal.h"
#include "HHFit.h"

class USkeletalMesh;

namespace hh {
inline FVector engine(V mm) { V v=toUE(mm); return FVector(v.x,v.y,v.z); }
inline V core(FVector v) { return fromUE({v.X,v.Y,v.Z}); }
HHDEVRUNTIME_API bool ReadRig(const USkeletalMesh& Mesh,const FString& Revision,Rig& Out,FString& Error);
HHDEVRUNTIME_API bool Parse(const FString& Text,const FString& File,Profile& Out,FString& Error);
class HHDEVRUNTIME_API Catalog {
    TMap<FString,Fit> Entries;
public:
    bool Install(const FString& Text,const FString& File,const Rig& RigData,
        const TSet<FString>& AvailableModels,FString& Error);
    const Fit* Find(const FString& Id) const { return Entries.Find(Id); }
};
}

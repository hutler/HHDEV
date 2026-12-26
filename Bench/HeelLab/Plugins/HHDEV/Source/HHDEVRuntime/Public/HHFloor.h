#pragma once
#include "HHMotion.h"
#include "CoreMinimal.h"

namespace hh::motion {
// Pass the complete local candidate set when the controller already has it.
// An empty set falls back to the world's broad phase.
using Candidates=TConstArrayView<TWeakObjectPtr<UPrimitiveComponent>>;
HHDEVRUNTIME_API int Probe(UWorld& world,const AActor* owner,const Plan& plan,const Config& config,Ground& ground,
                           Candidates candidates={});
}

#pragma once
#include "Commandlets/Commandlet.h"
#include "HeelCatalogCommandlet.generated.h"

UCLASS()
class UHeelCatalogCommandlet : public UCommandlet {
    GENERATED_BODY()
public:
    UHeelCatalogCommandlet();
    virtual int32 Main(const FString& Params) override;
};

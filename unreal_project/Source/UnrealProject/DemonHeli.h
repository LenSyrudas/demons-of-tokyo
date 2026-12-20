#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DemonHeli.generated.h"

class UStaticMeshComponent;
class USpotLightComponent;

/** Wanted 4+ police helicopter: orbits the target with a spinning main rotor
 *  and a tracking searchlight. Visual/audio pressure unit (no weapons). */
UCLASS()
class UNREALPROJECT_API ADemonHeli : public AActor
{
    GENERATED_BODY()

public:
    ADemonHeli();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    void Configure(AActor* InTarget, UStaticMesh* InMesh);
    void SetTarget(AActor* InTarget) { Target = InTarget; }

    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UStaticMeshComponent> Body;

    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UStaticMeshComponent> Rotor;

    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<USpotLightComponent> Searchlight;

    TWeakObjectPtr<AActor> Target;
    float OrbitRadius = 2300.0f;
    float OrbitHeight = 2400.0f;
    float OrbitSpeed = 0.55f;
    float Age = 0.0f;
};

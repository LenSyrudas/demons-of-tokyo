#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DemonGrenade.generated.h"

class UStaticMeshComponent;

/** Player-thrown fragmentation grenade: simple ballistic arc with ground
 *  bounces, a 2.2 s fuse, explosion FX/audio and radius damage to characters,
 *  NPCs and vehicles (adds +1 wanted level). */
UCLASS()
class UNREALPROJECT_API ADemonGrenade : public AActor
{
    GENERATED_BODY()

public:
    ADemonGrenade();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    void Launch(const FVector& InVelocity) { Velocity = InVelocity; }

    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UStaticMeshComponent> Mesh;

    FVector Velocity = FVector::ZeroVector;
    float Fuse = 2.2f;
    float ExplosionRadius = 750.0f;
    float BaseDamage = 90.0f;
    float NpcDamage = 150.0f;
    float CarDamage = 85.0f;
    bool bExploded = false;

private:
    void Explode();
};

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DemonEffects.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UTexture;

/** Camera-facing quad driven entirely in C++ for real particle-sprite effects
 *  (Kenney CC0 fire / smoke / spark / muzzle / scorch sprites). Materials are
 *  unlit sprite materials created by build_unreal.py (M_FireSprite additive,
 *  M_SmokeSprite translucent) with MID params SpriteTex / Opacity / Tint / Boost. */
UCLASS()
class UNREALPROJECT_API ADemonSpriteFX : public AActor
{
    GENERATED_BODY()

public:
    ADemonSpriteFX();
    virtual void Tick(float DeltaSeconds) override;

    void InitSprite(UMaterialInterface* InMat, UTexture* InTex, const FVector& InVelocity,
                    float InLife, float InSize0, float InSize1, float InRoll, float InRollRate,
                    float InOpacity0, float InOpacity1, float InBoost, const FLinearColor& InTint,
                    bool bInGround, float InGravity);

    /** Full car-explosion burst: flash, fireballs, smoke, sparks, sparks trail
     *  and a persistent ground scorch decal. */
    static void SpawnExplosion(UWorld* World, const FVector& Loc, float Scale = 1.0f);

    /** Wreck smoke column for a damaged player car. */
    static void SpawnWreckSmoke(UWorld* World, const FVector& Loc);

    /** Short-lived additive muzzle flash sprite in front of the gun. */
    static void SpawnMuzzleFlash(UWorld* World, const FVector& Loc, const FVector& Dir);

    /** Impact sparks/dust burst at a bullet hit point. */
    static void SpawnImpactSparks(UWorld* World, const FVector& Loc, const FVector& Normal);

    /** Wet-road tyre spray puff behind a moving car in rain. */
    static void SpawnRainSpray(UWorld* World, const FVector& Loc, const FVector& CarVelocity);

private:
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Quad;

    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> MID;

    FVector Vel = FVector::ZeroVector;
    float Life = 1.0f;
    float Age = 0.0f;
    float Size0 = 1.0f;
    float Size1 = 1.0f;
    float Roll = 0.0f;
    float RollRate = 0.0f;
    float Opacity0 = 1.0f;
    float Opacity1 = 0.0f;
    float Gravity = 0.0f;
    bool bGround = false;

    void UpdateVisual(const FVector& CamLoc);
};

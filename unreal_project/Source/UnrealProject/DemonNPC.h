#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DemonTypes.h"
#include "DemonProceduralPose.h"
#include "DemonNPC.generated.h"

class UStaticMeshComponent;
class USkeletalMeshComponent;
class UPoseableMeshComponent;

/** Runtime pedestrian / enemy driven by the EDemonBehavior state machine,
 *  with A* path following (via ADemonGameMode's nav grid), melee attack and
 *  ranged attacks for armed archetypes. */
UCLASS()
class UNREALPROJECT_API ADemonNPC : public AActor
{
    GENERATED_BODY()

public:
    ADemonNPC();

    virtual void Tick(float DeltaSeconds) override;

    void InitFromMarker(int32 InChapterId, const FString& InArchetype, const FVector& Location);

    /** Copy the imported mesh from the NPC_ marker onto this actor. */
    void SetBodyMesh(UStaticMesh* Mesh);

    /** Override the real-avatar idle clip with a bespoke pipeline clip
     *  (e.g. Bespoke_Shopkeeper_Loop / Bespoke_Dance_Loop). */
    void SetBespokeIdle(const FString& ClipName);

    /** Nightlife-only pedestrian: hidden + non-ticking outside district hours. */
    void SetNightlifeActive(bool bActive);
    bool IsNightlife() const { return bNightlife; }
    bool IsNightlifeActive() const { return bNightlifeActive; }

    /** Player attack: damages the NPC; kills notify the game mode. */
    void TakeHit(float Damage);

    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UStaticMeshComponent> Body;

    /** Rigged humanoid mesh (bound to the player skeleton + anims). */
    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<USkeletalMeshComponent> SkelMesh;

    /** Real GLB human avatar rendered with the procedural Bip01 pose. */
    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UPoseableMeshComponent> RealMesh;

    /** Weather-reactive umbrella canopy shown on some passive pedestrians in rain. */
    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UStaticMeshComponent> Umbrella;
    bool bHasUmbrella = false;

    UPROPERTY(BlueprintReadOnly, Category = "Demons")
    float Health = 100.0f;

    float MaxHealth = 100.0f;
    bool bEnraged = false;
    bool bIsBoss = false;
    float LastDamageTime = -100.0f;
    float GetHealthFraction() const { return MaxHealth > 0.0f ? FMath::Clamp(Health / MaxHealth, 0.0f, 1.0f) : 0.0f; }

    bool bDead = false;
    bool bRanged = false;
    EDemonBehavior Behavior = EDemonBehavior::Idle;
    int32 ChapterId = 1;
    FString Archetype;
    FVector2D HomePos = FVector2D(0.0f, 0.0f);
    FVector2D WanderTarget = FVector2D(0.0f, 0.0f);
    float IdleTimer = 0.0f;

private:
    float AttackTimer = 0.0f;
    float PathTimer = 0.0f;
    float StrafeTimer = 0.0f;
    float StrafeDir = 1.0f;
    float AppliedTickInterval = -1.0f;
    float AnimAccum = 0.0f;
    FVector2D LastAnimPos = FVector2D(0.0f, 0.0f);
    TArray<FVector2D> PathPoints;

    UPROPERTY()
    TObjectPtr<class UAnimSequence> IdleAnim;

    UPROPERTY()
    TObjectPtr<class UAnimSequence> WalkAnim;

    UPROPERTY()
    TObjectPtr<class UAnimSequence> RunAnim;

    UPROPERTY()
    TObjectPtr<class UAnimSequence> CurrentAnim;

    bool bUsingSkeletal = false;
    bool bUsingReal = false;
    bool bNightlife = false;
    bool bNightlifeActive = false;
    float DeathTimer = 0.0f;
    FRealAvatarPose RealPose;

    void SetupSkeletalMesh();
    void UpdateSkeletalAnim(const FVector2D& PrevPos, const FVector2D& NewPos, float Dt);
};

#include "DemonNPC.h"
#include "DemonCharacter.h"
#include "DemonGameMode.h"
#include "DemonAudio.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    /** Swap each skeletal material slot's imported FBX material for the
     *  matching /Game/Materials kit material (same asset name, e.g. M_ClothA). */
    int32 ApplyNpcKitMaterials(USkeletalMeshComponent* Comp)
    {
        if (!Comp)
        {
            return 0;
        }
        int32 Applied = 0;
        for (int32 i = 0; i < Comp->GetNumMaterials(); ++i)
        {
            UMaterialInterface* Cur = Comp->GetMaterial(i);
            if (!Cur)
            {
                continue;
            }
            const FString Name = Cur->GetName();
            if (!Name.StartsWith(TEXT("M_")))
            {
                continue;
            }
            const FString MatPath = FString::Printf(TEXT("/Game/Materials/%s.%s"), *Name, *Name);
            if (UMaterialInterface* KitMat = LoadObject<UMaterialInterface>(nullptr, *MatPath))
            {
                if (KitMat != Cur)
                {
                    Comp->SetMaterial(i, KitMat);
                    ++Applied;
                }
            }
        }
        return Applied;
    }

    UAnimSequence* FindNpcAnim(const TCHAR* Suffix)
    {
        const FString Name = FString(TEXT("player_characterHumanoidRig")) + Suffix;
        const FString Path = FString::Printf(TEXT("/Game/Characters/%s.%s"), *Name, *Name);
        if (UAnimSequence* Seq = LoadObject<UAnimSequence>(nullptr, *Path))
        {
            return Seq;
        }
        FAssetRegistryModule& Reg = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        TArray<FAssetData> Assets;
        Reg.Get().GetAssetsByPath(FName(TEXT("/Game/Characters")), Assets, false);
        for (const FAssetData& Data : Assets)
        {
            if (!Data.AssetName.ToString().EndsWith(Suffix))
            {
                continue;
            }
            if (UAnimSequence* Seq = Cast<UAnimSequence>(Data.GetAsset()))
            {
                return Seq;
            }
        }
        return nullptr;
    }
}

ADemonNPC::ADemonNPC()
{
    PrimaryActorTick.bCanEverTick = true;

    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
    RootComponent = Body;

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    if (CylinderMesh.Succeeded())
    {
        Body->SetStaticMesh(CylinderMesh.Object);
    }
    Body->SetRelativeScale3D(FVector(0.8f, 0.8f, 1.8f));

    SkelMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("SkelMesh"));
    SkelMesh->SetupAttachment(RootComponent);
    SkelMesh->SetAbsolute(false, false, true);   // ignore the root's static-mesh scale
    SkelMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 0.0f));
    SkelMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
    SkelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SkelMesh->SetVisibility(false);

    RealMesh = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("RealMesh"));
    RealMesh->SetupAttachment(RootComponent);
    RealMesh->SetAbsolute(false, false, true);
    RealMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 0.0f));
    RealMesh->SetRelativeRotation(FRotator(0.0f, 0.0f, 0.0f));
    RealMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RealMesh->SetVisibility(false);
}

void ADemonNPC::SetBodyMesh(UStaticMesh* Mesh)
{
    if (Mesh && Body)
    {
        Body->SetStaticMesh(Mesh);
        Body->SetRelativeScale3D(FVector(1.0f, 1.0f, 1.0f));
    }
}

void ADemonNPC::InitFromMarker(int32 InChapterId, const FString& InArchetype, const FVector& Location)
{
    ChapterId = InChapterId;
    Archetype = InArchetype;
    HomePos = FVector2D(Location.X, Location.Y);
    WanderTarget = HomePos;
    IdleTimer = FMath::FRandRange(1.0f, 3.0f);
    Health = (Archetype == TEXT("final_boss")) ? 200.0f : 100.0f;
    bDead = false;
    bRanged = Archetype == TEXT("yakuza") || Archetype == TEXT("corporate_spy") ||
              Archetype == TEXT("cyber_punk") || Archetype == TEXT("final_boss");
    AttackTimer = 0.0f;
    PathTimer = 0.0f;
    PathPoints.Reset();

    if (Archetype == TEXT("yakuza"))
    {
        Behavior = EDemonBehavior::YakuzaCombat;
    }
    else if (Archetype == TEXT("racer"))
    {
        Behavior = EDemonBehavior::RacingRival;
    }
    else if (Archetype == TEXT("corporate_spy"))
    {
        Behavior = EDemonBehavior::CorporateSpy;
    }
    else if (Archetype == TEXT("final_boss"))
    {
        Behavior = EDemonBehavior::Combat;
    }
    else
    {
        Behavior = EDemonBehavior::Idle;
    }
    SetupSkeletalMesh();
}

void ADemonNPC::SetupSkeletalMesh()
{
    // Real Rocketbox GLB avatar per archetype (procedural Bip01 pose). Falls
    // back to the legacy Blender rig when the real mesh has not been imported.
    if (RealMesh)
    {
        FString RealStub = TEXT("avatar_civilian");
        if (Archetype == TEXT("yakuza") || Archetype == TEXT("corporate_spy") || Archetype == TEXT("cyber_punk"))
        {
            RealStub = TEXT("avatar_yakuza");
        }
        else if (Archetype == TEXT("racer"))
        {
            RealStub = TEXT("avatar_racer");
        }
        else if (Archetype == TEXT("final_boss") || Archetype == TEXT("boss"))
        {
            RealStub = TEXT("avatar_boss");
        }
        const FString RealPath = FString::Printf(
            TEXT("/Game/Models/Avatars/%s/%s/SkeletalMeshes/%s.%s"), *RealStub, *RealStub, *RealStub, *RealStub);
        if (USkeletalMesh* RealSkel = LoadObject<USkeletalMesh>(nullptr, *RealPath))
        {
            RealPose.Reset();
            const TCHAR* IdleChoice = TEXT("Idle_Loop");
            if (Archetype == TEXT("yakuza") || Archetype == TEXT("boss") || Archetype == TEXT("final_boss"))
            {
                IdleChoice = TEXT("Idle_FoldArms_Loop");
            }
            else if (Archetype == TEXT("civilian") || Archetype == TEXT("monk") ||
                     Archetype == TEXT("dock_worker") || Archetype == TEXT("cyber_punk"))
            {
                switch (FMath::RandRange(0, 3))
                {
                case 0: IdleChoice = TEXT("Idle_Loop"); break;
                case 1: IdleChoice = TEXT("Idle_Talking_Loop"); break;
                case 2: IdleChoice = TEXT("Idle_TalkingPhone_Loop"); break;
                default: IdleChoice = TEXT("Idle_FoldArms_Loop"); break;
                }
            }
            else if (Archetype == TEXT("racer"))
            {
                IdleChoice = TEXT("Idle_No_Loop");
            }
            RealPose.SetIdleClip(IdleChoice);
            RealMesh->SetSkinnedAssetAndUpdate(RealSkel, true);
            RealMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 0.0f));
            RealMesh->SetRelativeRotation(FRotator(0.0f, 0.0f, 0.0f));
            RealMesh->SetRelativeScale3D(FVector(1.0f, 1.0f, 1.0f));
            RealMesh->SetVisibility(true);
            RealMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            if (Body)
            {
                Body->SetVisibility(false);
            }
            if (SkelMesh)
            {
                SkelMesh->SetVisibility(false);
            }
            bUsingReal = true;
            bUsingSkeletal = true;
            static bool bLoggedRealOnce = false;
            if (!bLoggedRealOnce)
            {
                bLoggedRealOnce = true;
                UE_LOG(LogTemp, Display, TEXT("DEMON NPC real avatar mesh=%s archetype=%s pose=mocap/UAL idle=%s"),
                       *RealSkel->GetName(), *Archetype, IdleChoice);
            }
            return;
        }
    }
    if (!SkelMesh)
    {
        return;
    }
    FString Stub = TEXT("npc_civilian");
    if (Archetype == TEXT("yakuza") || Archetype == TEXT("corporate_spy") || Archetype == TEXT("cyber_punk"))
    {
        Stub = TEXT("npc_yakuza");
    }
    else if (Archetype == TEXT("racer"))
    {
        Stub = TEXT("npc_racer");
    }
    else if (Archetype == TEXT("final_boss") || Archetype == TEXT("boss"))
    {
        Stub = TEXT("npc_boss");
    }
    const FString Path = FString::Printf(TEXT("/Game/NPCs/Rig/%s.%s"), *Stub, *Stub);
    USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Path);
    if (!Mesh)
    {
        return;   // static humanoid from the marker stays visible
    }
    // Bind the NPC's own skeleton to the player's skeleton so the player's
    // Idle/Walk/Run sequences (same bone names) animate the NPC too.
    if (USkeleton* PlayerSkel = LoadObject<USkeleton>(
            nullptr, TEXT("/Game/Characters/player_character_Skeleton.player_character_Skeleton")))
    {
        Mesh->SetSkeleton(PlayerSkel);
    }
    IdleAnim = FindNpcAnim(TEXT("_Idle"));
    WalkAnim = FindNpcAnim(TEXT("_Walk"));
    RunAnim = FindNpcAnim(TEXT("_Run"));
    SkelMesh->SetSkeletalMesh(Mesh);
    SkelMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
    if (IdleAnim)
    {
        CurrentAnim = IdleAnim;
        SkelMesh->PlayAnimation(IdleAnim, true);
    }
    SkelMesh->SetVisibility(true);
    const int32 KitSlots = ApplyNpcKitMaterials(SkelMesh);
    if (Body)
    {
        Body->SetVisibility(false);
    }
    bUsingSkeletal = true;
    static bool bLoggedOnce = false;
    if (!bLoggedOnce)
    {
        bLoggedOnce = true;
        UE_LOG(LogTemp, Display, TEXT("DEMON NPC skeletal mesh=%s archetype=%s anims idle=%d walk=%d run=%d kit_mats=%d"),
               *Mesh->GetName(), *Archetype, IdleAnim ? 1 : 0, WalkAnim ? 1 : 0, RunAnim ? 1 : 0, KitSlots);
    }
}

void ADemonNPC::UpdateSkeletalAnim(const FVector2D& PrevPos, const FVector2D& NewPos, float Dt)
{
    if (!bUsingSkeletal || !SkelMesh || Dt <= 0.0001f)
    {
        return;
    }
    const float Speed = FVector2D::Distance(PrevPos, NewPos) / Dt;
    if (bUsingReal)
    {
        RealPose.Apply(RealMesh, this, Dt, Speed, false);
        return;
    }
    UAnimSequence* Want = nullptr;
    if (Speed > 260.0f)
    {
        Want = RunAnim ? RunAnim.Get() : (WalkAnim ? WalkAnim.Get() : IdleAnim.Get());
    }
    else if (Speed > 5.0f)
    {
        Want = WalkAnim ? WalkAnim.Get() : IdleAnim.Get();
    }
    else
    {
        Want = IdleAnim.Get();
    }
    if (Want && Want != CurrentAnim)
    {
        CurrentAnim = Want;
        SkelMesh->PlayAnimation(Want, true);
    }
}

void ADemonNPC::TakeHit(float Damage)
{
    if (bDead)
    {
        return;
    }
    Health -= Damage;
    DemonAudio::PlayAt(this, TEXT("SW_HitFlesh"), GetActorLocation(), 0.6f, FMath::FRandRange(0.9f, 1.05f), 4500.0f);
    if (Health <= 0.0f)
    {
        bDead = true;
        if (bUsingReal && RealMesh)
        {
            DeathTimer = 2.7f;
            RealPose.PlayOneShot(TEXT("Death01"), DeathTimer);
        }
        else
        {
            SetActorHiddenInGame(true);
            SetActorTickEnabled(false);
        }
        if (GetWorld())
        {
            if (ADemonGameMode* GM = GetWorld()->GetAuthGameMode<ADemonGameMode>())
            {
                GM->NotifyNPCKilled(ChapterId, Archetype, HomePos);
            }
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON NPC killed: chapter=%d archetype=%s"), ChapterId, *Archetype);
    }
    else
    {
        if (bUsingReal)
        {
            RealPose.PlayOneShot(TEXT("Hit_Knockback"), 0.45f);
        }
        // GTA-style crowd: ordinary citizens panic and run when hit, hostile
        // archetypes turn on the player.
        const bool bPassive = Archetype == TEXT("civilian") || Archetype == TEXT("monk") ||
                              Archetype == TEXT("dock_worker") || Archetype == TEXT("cyber_punk");
        Behavior = bPassive ? EDemonBehavior::Flee : EDemonBehavior::Combat;
    }
}

void ADemonNPC::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bDead)
    {
        if (bUsingReal && RealMesh)
        {
            RealPose.Apply(RealMesh, this, DeltaSeconds, 0.0f, false);
            DeathTimer -= DeltaSeconds;
            if (DeathTimer <= 0.0f)
            {
                SetActorHiddenInGame(true);
                SetActorTickEnabled(false);
            }
        }
        return;
    }

    APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
    if (!Player)
    {
        return;
    }

    const FVector MyLoc = GetActorLocation();
    const FVector PlayerLoc = Player->GetActorLocation();
    const FVector2D MyPos(MyLoc.X, MyLoc.Y);
    const FVector2D PlayerPos(PlayerLoc.X, PlayerLoc.Y);

    // GTA-style crowd: passive pedestrians keep wandering/fleeing and never
    // aggro just because the player walked up; hostile archetypes use the
    // perception-driven transitions.
    const bool bPassive = Archetype == TEXT("civilian") || Archetype == TEXT("monk") ||
                          Archetype == TEXT("dock_worker") || Archetype == TEXT("cyber_punk");
    // Passive pedestrians never aggro: they wander/idle and only switch to Flee
    // (via TakeHit or nearby gunfire) which must stick instead of being run
    // through ChooseNPCBehavior (that would turn a nearby Flee into Chase).
    const EDemonBehavior NewBehavior = bPassive ? Behavior : ChooseNPCBehavior(MyPos, PlayerPos, Behavior);
    if (NewBehavior != Behavior)
    {
        Behavior = NewBehavior;
        IdleTimer = 0.0f;
        PathTimer = 0.0f;
    }

    // Attack: melee up close; armed archetypes also shoot at medium range.
    AttackTimer = FMath::Max(0.0f, AttackTimer - DeltaSeconds);
    if (Behavior == EDemonBehavior::Combat && AttackTimer <= 0.0f)
    {
        const float Dist = FVector::Dist(MyLoc, PlayerLoc);
        if (Dist < 220.0f)
        {
            AttackTimer = 1.0f;
            RealPose.PlayOneShot(TEXT("Punch_Jab"), 0.5f);
            if (ADemonCharacter* Character = Cast<ADemonCharacter>(Player))
            {
                Character->TakeHit(8.0f);
            }
        }
        else if (bRanged && Dist < 1800.0f && GetWorld())
        {
            RealPose.PlayOneShot(TEXT("Pistol_Shoot"), 0.32f);
            FHitResult Hit;
            FCollisionQueryParams Params(FName(TEXT("DemonNpcShot")), false, this);
            const FVector Muzzle = MyLoc + FVector(0.0f, 0.0f, 60.0f);
            if (!GetWorld()->LineTraceSingleByChannel(Hit, Muzzle, PlayerLoc, ECC_Visibility, Params) ||
                Hit.GetActor() == Player)
            {
                AttackTimer = 1.5f;
                if (ADemonCharacter* Character = Cast<ADemonCharacter>(Player))
                {
                    Character->TakeHit(6.0f);
                }
            }
        }
    }

    FVector2D Target = PlayerPos;
    if (Behavior == EDemonBehavior::Flee)
    {
        const FVector2D Away = (MyPos - PlayerPos).GetSafeNormal();
        Target = MyPos + Away * 5000.0f;
    }
    else if (Behavior == EDemonBehavior::Wander || Behavior == EDemonBehavior::Idle)
    {
        IdleTimer -= DeltaSeconds;
        if (IdleTimer <= 0.0f)
        {
            WanderTarget = HomePos + FVector2D(FMath::FRandRange(-2000.0f, 2000.0f), FMath::FRandRange(-2000.0f, 2000.0f));
            IdleTimer = 3.0f;
        }
        Target = WanderTarget;
    }

    // Pathfinding: route around blocked nav cells, recomputed about once a second.
    FVector2D MoveTarget = Target;
    ADemonGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ADemonGameMode>() : nullptr;
    if (GM && GM->IsNavReady())
    {
        PathTimer -= DeltaSeconds;
        if (PathTimer <= 0.0f)
        {
            PathTimer = FMath::FRandRange(0.8f, 1.4f);
            if (!GM->FindNavPath(MyPos, Target, PathPoints))
            {
                PathPoints.Reset();
            }
        }
        while (PathPoints.Num() > 0 && FVector2D::Distance(MyPos, PathPoints[0]) < 250.0f)
        {
            PathPoints.RemoveAt(0);
        }
        if (PathPoints.Num() > 0)
        {
            MoveTarget = PathPoints[0];
        }
    }

    const FVector2D NewPos = StepNPCMove(MyPos, MoveTarget, DemonBehaviorSpeed(Behavior), DeltaSeconds);
    SetActorLocation(FVector(NewPos.X, NewPos.Y, MyLoc.Z));
    UpdateSkeletalAnim(MyPos, NewPos, DeltaSeconds);
}

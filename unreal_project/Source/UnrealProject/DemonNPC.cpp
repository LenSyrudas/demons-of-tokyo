#include "DemonNPC.h"
#include "DemonCharacter.h"
#include "DemonGameMode.h"
#include "DemonGameState.h"
#include "DemonCar.h"
#include "DemonAudio.h"
#include "DemonEffects.h"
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

    Umbrella = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Umbrella"));
    Umbrella->SetupAttachment(RootComponent);
    Umbrella->SetAbsolute(false, false, true);
    Umbrella->SetRelativeLocation(FVector(0.0f, 0.0f, 202.0f));
    Umbrella->SetRelativeScale3D(FVector(0.62f, 0.62f, 0.18f));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeMesh(TEXT("/Engine/BasicShapes/Cone.Cone"));
    if (ConeMesh.Succeeded())
    {
        Umbrella->SetStaticMesh(ConeMesh.Object);
    }
    Umbrella->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Umbrella->SetCastShadow(false);
    Umbrella->SetVisibility(false);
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
    const FDemonEnemySpec Spec = GetDemonEnemySpec(Archetype);
    MaxHealth = Spec.MaxHealth;
    Health = MaxHealth;
    bEnraged = false;
    bIsBoss = (Archetype == TEXT("final_boss") || Archetype == TEXT("boss"));
    LastDamageTime = -100.0f;
    bDead = false;
    bRanged = Spec.bRanged;
    AttackTimer = FMath::FRandRange(0.3f, 1.0f);
    PathTimer = 0.0f;
    StrafeTimer = FMath::FRandRange(1.0f, 2.5f);
    StrafeDir = FMath::RandBool() ? 1.0f : -1.0f;
    AppliedTickInterval = -1.0f;
    AnimAccum = 0.0f;
    LastAnimPos = HomePos;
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
    bHasUmbrella = DemonArchetypeIsPassive(Archetype) && FMath::FRand() < 0.65f;
    if (Umbrella)
    {
        Umbrella->SetVisibility(false);
        if (bHasUmbrella)
        {
            static const TCHAR* UmbrellaMats[] = {
                TEXT("/Game/Materials/M_ClothA.M_ClothA"),
                TEXT("/Game/Materials/M_ClothB.M_ClothB"),
                TEXT("/Game/Materials/M_ClothC.M_ClothC"),
                TEXT("/Game/Materials/M_ClothD.M_ClothD"),
                TEXT("/Game/Materials/M_AccentBlue.M_AccentBlue")};
            if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(
                    nullptr, UmbrellaMats[FMath::RandRange(0, 4)]))
            {
                Umbrella->SetMaterial(0, Mat);
            }
        }
    }
    SetupSkeletalMesh();
}

void ADemonNPC::SetBespokeIdle(const FString& ClipName)
{
    if (bUsingReal && !ClipName.IsEmpty())
    {
        RealPose.SetIdleClip(ClipName);
        RealPose.StopOneShot();
        UE_LOG(LogTemp, Display, TEXT("DEMON ANIM: npc bespoke idle=%s arch=%s"), *ClipName, *Archetype);
    }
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
            if (Archetype == TEXT("boss") || Archetype == TEXT("final_boss"))
            {
                IdleChoice = TEXT("Bespoke_Boss_Loop");
            }
            else if (Archetype == TEXT("yakuza"))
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
            const float BodyScale = (Archetype == TEXT("final_boss") || Archetype == TEXT("boss"))
                                        ? 1.06f
                                        : FMath::FRandRange(0.95f, 1.04f);
            RealMesh->SetRelativeScale3D(FVector(BodyScale, BodyScale, BodyScale));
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

void ADemonNPC::SetNightlifeActive(bool bActive)
{
    bNightlife = true;
    if (bDead)
    {
        bNightlifeActive = false;
        return;
    }
    if (bNightlifeActive == bActive && IsActorTickEnabled() == bActive && IsHidden() == !bActive)
    {
        return;
    }
    bNightlifeActive = bActive;
    SetActorHiddenInGame(!bActive);
    SetActorTickEnabled(bActive);
    SetActorEnableCollision(bActive);
}

void ADemonNPC::TakeHit(float Damage)
{
    if (bDead)
    {
        return;
    }
    const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
    LastDamageTime = Now;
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
        // Boss enrage phase at 50% health: faster, more accurate, summons guards.
        if (!bEnraged && bIsBoss && Health <= MaxHealth * 0.5f)
        {
            bEnraged = true;
            AttackTimer = 0.0f;
            if (ADemonGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ADemonGameMode>() : nullptr)
            {
                Mode->NotifyBossEnraged(this);
            }
            if (ADemonGameState* BossGS = GetWorld() ? GetWorld()->GetGameState<ADemonGameState>() : nullptr)
            {
                BossGS->ShowBanner(Archetype == TEXT("final_boss") ? TEXT("ENFORCER ENRAGED!") : TEXT("BOSS ENRAGED!"), 1, 2.0f);
            }
            UE_LOG(LogTemp, Display, TEXT("DEMON BOSS: %s enraged at health=%.0f/%.0f"),
                   *Archetype, Health, MaxHealth);
        }
        // GTA-style crowd: ordinary citizens panic and run when hit, hostile
        // archetypes turn on the player.
        Behavior = DemonArchetypeIsPassive(Archetype) ? EDemonBehavior::Flee : EDemonBehavior::Combat;
    }
}

void ADemonNPC::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bDead)
    {
        if (Umbrella && Umbrella->IsVisible())
        {
            Umbrella->SetVisibility(false);
        }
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
    if (Umbrella)
    {
        bool bRaining = false;
        if (ADemonGameState* WeatherGS = GetWorld() ? GetWorld()->GetGameState<ADemonGameState>() : nullptr)
        {
            bRaining = WeatherGS->Campaign.WeatherMode == 1;
        }
        Umbrella->SetVisibility(bHasUmbrella && bRaining);
    }

    const FVector MyLoc = GetActorLocation();
    const FVector PlayerLoc = Player->GetActorLocation();
    const FVector2D MyPos(MyLoc.X, MyLoc.Y);
    const FVector2D PlayerPos(PlayerLoc.X, PlayerLoc.Y);

    // GTA-style crowd: passive pedestrians keep wandering/fleeing and never
    // aggro just because the player walked up; hostile archetypes use the
    // perception-driven transitions.
    const bool bPassive = DemonArchetypeIsPassive(Archetype);
    const FDemonEnemySpec Spec = GetDemonEnemySpec(Archetype);

    // Crowd LOD: passive pedestrians far from the player tick at 20-30 Hz
    // (cheaper AI + 80-bone pose updates) and snap back to full rate nearby.
    const float LodDist = FVector2D::Distance(MyPos, PlayerPos);
    float WantInterval = 0.0f;
    if (bPassive && (Behavior == EDemonBehavior::Idle || Behavior == EDemonBehavior::Wander ||
                     Behavior == EDemonBehavior::Flee))
    {
        WantInterval = LodDist > 2600.0f ? 0.05f : (LodDist > 1200.0f ? 0.0333f : 0.0f);
    }
    if (FMath::Abs(WantInterval - AppliedTickInterval) > 0.001f)
    {
        AppliedTickInterval = WantInterval;
        SetActorTickInterval(WantInterval);
    }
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

    auto HasLOS = [&]() -> bool
    {
        if (!GetWorld())
        {
            return false;
        }
        FHitResult LOSHit;
        FCollisionQueryParams LOSParams(FName(TEXT("DemonNpcLOS")), false, this);
        const FVector Eye = MyLoc + FVector(0.0f, 0.0f, 60.0f);
        if (!GetWorld()->LineTraceSingleByChannel(LOSHit, Eye, PlayerLoc, ECC_Visibility, LOSParams))
        {
            return true;
        }
        return LOSHit.GetActor() == Player;
    };

    const bool bEngaged = Behavior == EDemonBehavior::Chase || Behavior == EDemonBehavior::Combat ||
                          Behavior == EDemonBehavior::YakuzaCombat || Behavior == EDemonBehavior::CorporateSpy ||
                          Behavior == EDemonBehavior::RacingRival;
    const bool bHasLOS = (bRanged && !bPassive && bEngaged) ? HasLOS() : false;

    // Attack: melee when close; ranged archetypes fire from their standoff ring.
    // Ranged accuracy depends on target distance/speed (see DemonNpcHitChance).
    AttackTimer = FMath::Max(0.0f, AttackTimer - DeltaSeconds);
    const float DistToPlayer = FVector2D::Distance(MyPos, PlayerPos);
    if (!bPassive && bEngaged && AttackTimer <= 0.0f)
    {
        if (DistToPlayer <= Spec.MeleeRange)
        {
            AttackTimer = 0.9f;
            RealPose.PlayOneShot(TEXT("Punch_Jab"), 0.5f);
            DemonAudio::PlayAt(this, TEXT("SW_Punch"), MyLoc, 0.42f, FMath::FRandRange(0.92f, 1.06f), 3500.0f);
            const float Dmg = Spec.MeleeDamage * (bEnraged ? 1.2f : 1.0f);
            if (ADemonCharacter* HitChar = Cast<ADemonCharacter>(Player))
            {
                HitChar->TakeHit(Dmg);
            }
            else if (ADemonCar* HitCar = Cast<ADemonCar>(Player))
            {
                HitCar->TakeHit(Dmg);
            }
            UE_LOG(LogTemp, Display, TEXT("DEMON NPC melee arch=%s dmg=%.0f dist=%.0f enraged=%d"),
                   *Archetype, Dmg, DistToPlayer, bEnraged ? 1 : 0);
        }
        else if (bRanged && DistToPlayer <= Spec.RangedRange && bHasLOS)
        {
            RealPose.PlayOneShot(TEXT("Pistol_Shoot"), 0.32f);
            const FVector Muzzle = MyLoc + FVector(0.0f, 0.0f, 62.0f);
            const FVector AimDir = (PlayerLoc + FVector(0.0f, 0.0f, 35.0f) - Muzzle).GetSafeNormal();
            ADemonSpriteFX::SpawnMuzzleFlash(GetWorld(), Muzzle, AimDir);
            DemonAudio::PlayAt(this, Archetype == TEXT("corporate_spy") ? TEXT("SW_ShotSmg") : TEXT("SW_ShotPistol"),
                               Muzzle, 0.38f, FMath::FRandRange(0.88f, 1.06f), 5200.0f);
            const float PlayerSpeed = Player->GetVelocity().Size2D();
            float DiffAcc = 1.0f;
            if (ADemonGameState* DiffGS = GetWorld()->GetGameState<ADemonGameState>())
            {
                DiffAcc = DemonDifficultyAccuracyScale(DiffGS->Campaign.Difficulty);
            }
            const float Chance = FMath::Clamp(
                DemonNpcHitChance(Spec.Accuracy, DistToPlayer, Spec.RangedRange, PlayerSpeed, bEnraged) * DiffAcc,
                0.05f, 0.95f);
            const bool bHit = FMath::FRand() <= Chance;
            bool bHitApplied = false;
            const float Dmg = Spec.RangedDamage * (bEnraged ? 1.15f : 1.0f);
            if (bHit)
            {
                if (ADemonCharacter* HitChar = Cast<ADemonCharacter>(Player))
                {
                    HitChar->TakeHit(Dmg);
                    bHitApplied = true;
                }
                else if (ADemonCar* HitCar = Cast<ADemonCar>(Player))
                {
                    HitCar->TakeHit(Dmg * 0.5f);
                    bHitApplied = true;
                }
            }
            if (ADemonGameMode* ShotMode = GetWorld()->GetAuthGameMode<ADemonGameMode>())
            {
                ShotMode->NotifyNpcShot(bHitApplied);
            }
            UE_LOG(LogTemp, Display, TEXT("DEMON NPC shot arch=%s dist=%.0f chance=%.2f hit=%d dmg=%.0f enraged=%d"),
                   *Archetype, DistToPlayer, Chance, bHitApplied ? 1 : 0, Dmg, bEnraged ? 1 : 0);
            AttackTimer = Spec.RangedInterval * (bEnraged ? 0.72f : 1.0f) * FMath::FRandRange(0.85f, 1.15f);
        }
        else if (bRanged && DistToPlayer <= Spec.RangedRange)
        {
            AttackTimer = 0.35f;   // no line of sight yet: retry shortly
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
    else if (bRanged && !bPassive && bEngaged)
    {
        // Ranged archetypes hold a standoff ring, strafing laterally instead
        // of clumping into melee range; if LOS is blocked they push in.
        FVector2D Away = (MyPos - PlayerPos).GetSafeNormal();
        if (Away.IsNearlyZero())
        {
            Away = FVector2D(1.0f, 0.0f);
        }
        const FVector2D Tangent(-Away.Y, Away.X);
        StrafeTimer -= DeltaSeconds;
        if (StrafeTimer <= 0.0f)
        {
            StrafeTimer = FMath::FRandRange(1.4f, 2.8f);
            StrafeDir = -StrafeDir;
        }
        if (!bHasLOS)
        {
            Target = PlayerPos;
        }
        else if (DistToPlayer > Spec.Standoff + 220.0f)
        {
            Target = MyPos - Away * 300.0f;
        }
        else if (DistToPlayer < Spec.Standoff - 220.0f)
        {
            Target = MyPos + Away * 300.0f;
        }
        else
        {
            Target = MyPos + Tangent * (StrafeDir * 300.0f) - Away * ((DistToPlayer - Spec.Standoff) * 0.5f);
        }
    }

    float NPCSpeed = Spec.MoveSpeed;
    if (Behavior == EDemonBehavior::Flee)
    {
        NPCSpeed = FMath::Max(Spec.MoveSpeed, 300.0f);
    }
    else if (Behavior == EDemonBehavior::Wander || Behavior == EDemonBehavior::Idle)
    {
        NPCSpeed = 150.0f;
    }
    else if (bEngaged)
    {
        NPCSpeed = Spec.MoveSpeed * (bEnraged ? 1.3f : 1.0f);
    }

    // Pathfinding: route around blocked nav cells, recomputed about once a second.
    FVector2D MoveTarget = Target;
    ADemonGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ADemonGameMode>() : nullptr;
    if (GM && GM->IsNavReady())
    {
        PathTimer -= DeltaSeconds;
        if (PathTimer <= 0.0f)
        {
            // Passive wanderers re-path less often; hostile pursuit reacts quickly.
            PathTimer = bPassive ? FMath::FRandRange(2.6f, 4.2f) : FMath::FRandRange(0.8f, 1.4f);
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

    const FVector2D NewPos = StepNPCMove(MyPos, MoveTarget, NPCSpeed, DeltaSeconds);
    SetActorLocation(FVector(NewPos.X, NewPos.Y, MyLoc.Z));
    // Pose LOD: far avatars refresh at 10-20 Hz instead of rewriting 80 bones
    // every frame; animation time still advances by the accumulated delta.
    float PoseInterval = 0.0f;
    if (bUsingReal)
    {
        const float PoseDist = FVector2D::Distance(MyPos, PlayerPos);
        if (PoseDist > 4200.0f)
        {
            PoseInterval = 0.1f;
        }
        else if (PoseDist > 1800.0f)
        {
            PoseInterval = 0.05f;
        }
    }
    AnimAccum += DeltaSeconds;
    if (PoseInterval <= 0.0f || AnimAccum >= PoseInterval)
    {
        const FVector2D PrevPos = LastAnimPos;
        LastAnimPos = NewPos;
        const float StepDt = FMath::Max(DeltaSeconds, AnimAccum);
        AnimAccum = 0.0f;
        UpdateSkeletalAnim(PrevPos, NewPos, StepDt);
    }
}

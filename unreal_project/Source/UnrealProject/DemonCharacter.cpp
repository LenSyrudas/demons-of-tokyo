#include "DemonCharacter.h"
#include "DemonAudio.h"
#include "DemonEffects.h"
#include "DemonCar.h"
#include "DemonGameMode.h"
#include "DemonGameState.h"
#include "DemonNPC.h"
#include "DemonTypes.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "UObject/ConstructorHelpers.h"

ADemonCharacter::ADemonCharacter()
{
    PrimaryActorTick.bCanEverTick = true;

    CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
    CameraBoom->SetupAttachment(RootComponent);
    CameraBoom->TargetArmLength = 600.0f;
    CameraBoom->SetRelativeRotation(FRotator(-20.0f, 0.0f, 0.0f));
    CameraBoom->bUsePawnControlRotation = true;

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(CameraBoom);
    Camera->bUsePawnControlRotation = false;

    GetCapsuleComponent()->InitCapsuleSize(34.0f, 88.0f);
    // Cars are physics bodies; block them so the character cannot walk through
    // a parked or moving car (walks around it like GTA).
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Block);

    BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
    BodyMesh->SetupAttachment(GetCapsuleComponent());
    BodyMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -88.0f));
    BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BodyMesh->SetGenerateOverlapEvents(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> FallbackMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    if (FallbackMesh.Succeeded())
    {
        BodyMesh->SetStaticMesh(FallbackMesh.Object);
        BodyMesh->SetRelativeScale3D(FVector(0.8f, 0.8f, 1.76f));
        BodyMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 0.0f));
    }

    RealMesh = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("RealMesh"));
    RealMesh->SetupAttachment(GetCapsuleComponent());
    RealMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -90.0f));
    RealMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RealMesh->SetGenerateOverlapEvents(false);
    RealMesh->SetVisibility(false);

    if (UCharacterMovementComponent* Move = GetCharacterMovement())
    {
        Move->MaxWalkSpeed = 500.0f;
        Move->bOrientRotationToMovement = true;
    }

    // Weapon slots: 0 = pistol (semi-auto), 1 = SMG (auto, high capacity).
    WeaponSlots[0] = Weapon;
    WeaponSlots[1] = Weapon;
    WeaponSlots[1].Ammo = 30;
    WeaponSlots[1].MagSize = 30;
    WeaponSlots[1].Reserve = 120;
    WeaponSlots[1].FireInterval = 0.075f;
    WeaponSlots[1].ReloadTime = 1.5f;

    // Handheld pistol prop (a slim dark box shown on the right hand).
    PistolMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PistolMesh"));
    PistolMesh->SetupAttachment(GetMesh());
    PistolMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PistolMesh->SetGenerateOverlapEvents(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PistolCube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (PistolCube.Succeeded())
    {
        PistolMesh->SetStaticMesh(PistolCube.Object);
        PistolMesh->SetRelativeScale3D(FVector(0.24f, 0.07f, 0.12f));
        PistolMesh->SetVisibility(false);
    }
}

namespace
{
    /** Swap each skeletal material slot's imported FBX material for the
     *  matching /Game/Materials kit material (same asset name, e.g. M_ClothC). */
    int32 ApplyDemonKitMaterials(USkeletalMeshComponent* Comp)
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

    UAnimSequence* FindDemonAnim(const TCHAR* Suffix)
    {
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
        // Direct path fallback (AssetRegistry may still be scanning at BeginPlay).
        const FString AssetName = FString(TEXT("player_characterHumanoidRig")) + Suffix;
        const FString ObjectPath = FString::Printf(TEXT("/Game/Characters/%s.%s"), *AssetName, *AssetName);
        return LoadObject<UAnimSequence>(nullptr, *ObjectPath);
    }
}

void ADemonCharacter::BeginPlay()
{
    Super::BeginPlay();
    SetupSkeletalMesh();
}

void ADemonCharacter::SetupSkeletalMesh()
{
    // Prefer the real Rocketbox GLB avatar when it has been imported; the
    // legacy Blender rig + AnimSequences remain the fallback.
    if (USkeletalMesh* RealSkel = LoadObject<USkeletalMesh>(
            nullptr, TEXT("/Game/Models/Avatars/avatar_player/avatar_player/SkeletalMeshes/avatar_player.avatar_player")))
    {
        SetupRealAvatar(RealSkel);
        return;
    }
    USkeletalMeshComponent* SkelComp = GetMesh();
    if (!SkelComp)
    {
        return;
    }
    FAssetRegistryModule& Reg = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
    TArray<FAssetData> Assets;
    Reg.Get().GetAssetsByPath(FName(TEXT("/Game/Characters")), Assets, false);
    USkeletalMesh* SkelMesh = nullptr;
    for (const FAssetData& Data : Assets)
    {
        if (!Data.AssetName.ToString().Contains(TEXT("player")))
        {
            continue;
        }
        if (USkeletalMesh* M = Cast<USkeletalMesh>(Data.GetAsset()))
        {
            SkelMesh = M;
            break;
        }
    }
    if (!SkelMesh)
    {
        // Direct path fallback (AssetRegistry may still be scanning at BeginPlay).
        SkelMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/player_character.player_character"));
    }
    if (!SkelMesh)
    {
        UE_LOG(LogTemp, Display, TEXT("DEMON PLAYER skeletal mesh not found; static body kept"));
        return;
    }
    IdleAnim = FindDemonAnim(TEXT("_Idle"));
    WalkAnim = FindDemonAnim(TEXT("_Walk"));
    RunAnim = FindDemonAnim(TEXT("_Run"));
    AimAnim = FindDemonAnim(TEXT("_Aim"));
    SkelComp->SetSkeletalMesh(SkelMesh);
    SkelComp->SetRelativeLocation(FVector(0.0f, 0.0f, -90.0f));
    // The Blender humanoid faces -Y, which lands 90 degrees off the capsule's
    // +X forward after FBX import; yaw -90 turns the mesh to face forward.
    SkelComp->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
    SkelComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SkelComp->SetAnimationMode(EAnimationMode::AnimationSingleNode);
    if (IdleAnim)
    {
        CurrentAnim = IdleAnim;
        SkelComp->PlayAnimation(IdleAnim, true);
    }
    if (BodyMesh)
    {
        BodyMesh->SetVisibility(false);
    }
    const int32 KitSlots = ApplyDemonKitMaterials(SkelComp);
    bUsingSkeletal = true;
    FString MatNames;
    for (int32 i = 0; i < SkelComp->GetNumMaterials(); ++i)
    {
        if (UMaterialInterface* M = SkelComp->GetMaterial(i))
        {
            MatNames += M->GetPathName();
            MatNames += TEXT(" ");
        }
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON PLAYER skeletal mesh=%s anims idle=%d walk=%d run=%d aim=%d kit_mats=%d mats=%s"),
           *SkelMesh->GetName(), IdleAnim ? 1 : 0, WalkAnim ? 1 : 0, RunAnim ? 1 : 0, AimAnim ? 1 : 0, KitSlots, *MatNames);

    // Attach the pistol to the right-hand bone so it follows animations.
    if (PistolMesh)
    {
        const bool bAttached = PistolMesh->AttachToComponent(
            SkelComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, FName(TEXT("hand_R")));
        if (UMaterialInterface* DarkMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Shoes.M_Shoes")))
        {
            PistolMesh->SetMaterial(0, DarkMat);
        }
        // The imported rig's bones carry a 100x scale (Blender metres -> UE cm),
        // so a relative scale would become a 24-metre cube that swallows the
        // camera when the arm swings. Set the world scale explicitly instead.
        PistolMesh->SetWorldScale3D(FVector(0.24f, 0.07f, 0.12f));
        PistolMesh->SetVisibility(true);
        UE_LOG(LogTemp, Display, TEXT("DEMON PLAYER pistol attached=%d bone=hand_R scale=(%.2f, %.2f, %.2f)"),
               bAttached ? 1 : 0,
               PistolMesh->GetComponentScale().X, PistolMesh->GetComponentScale().Y, PistolMesh->GetComponentScale().Z);
    }
}

void ADemonCharacter::SetupRealAvatar(USkeletalMesh* InMesh)
{
    if (!RealMesh || !InMesh)
    {
        return;
    }
    RealPose.Reset();
    RealMesh->SetSkinnedAssetAndUpdate(InMesh, true);
    RealMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -90.0f));
    RealMesh->SetRelativeRotation(FRotator(0.0f, 0.0f, 0.0f));
    RealMesh->SetVisibility(true);
    RealMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    if (BodyMesh)
    {
        BodyMesh->SetVisibility(false);
    }
    if (GetMesh())
    {
        GetMesh()->SetVisibility(false);
    }
    IdleAnim = nullptr;
    WalkAnim = nullptr;
    RunAnim = nullptr;
    AimAnim = nullptr;
    CurrentAnim = nullptr;
    bool bAttached = false;
    if (PistolMesh)
    {
        bAttached = PistolMesh->AttachToComponent(
            RealMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale,
            FName(TEXT("Bip01-R-Hand")));
        if (UMaterialInterface* DarkMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Shoes.M_Shoes")))
        {
            PistolMesh->SetMaterial(0, DarkMat);
        }
        PistolMesh->SetWorldScale3D(FVector(0.24f, 0.07f, 0.12f));
        PistolMesh->SetVisibility(true);
    }
    FString MatNames;
    for (int32 i = 0; i < RealMesh->GetNumMaterials(); ++i)
    {
        if (UMaterialInterface* M = RealMesh->GetMaterial(i))
        {
            MatNames += M->GetName();
            MatNames += TEXT(" ");
        }
    }
    bUsingSkeletal = true;
    bRealAvatar = true;
    UE_LOG(LogTemp, Display, TEXT("DEMON PLAYER real avatar mesh=%s pose=mocap/UAL pistol_bone=%d mats=%s"),
           *InMesh->GetName(), bAttached ? 1 : 0, *MatNames);
}

void ADemonCharacter::UpdateRealAvatarPose(float Dt)
{
    if (!RealMesh || !bRealAvatar)
    {
        return;
    }
    RealPose.Apply(RealMesh, this, Dt, GetVelocity().Size2D(), bAimingState && !bDown,
                   GetCharacterMovement() && GetCharacterMovement()->IsFalling());
}

void ADemonCharacter::UpdateLocomotionAnim()
{
    if (bRealAvatar)
    {
        UpdateRealAvatarPose(GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.016f);
        return;
    }
    if (!bUsingSkeletal || !GetMesh())
    {
        return;
    }
    const float Speed = GetVelocity().Size2D();
    UAnimSequence* Want = nullptr;
    if (Speed > 380.0f)
    {
        Want = RunAnim ? RunAnim.Get() : (WalkAnim ? WalkAnim.Get() : IdleAnim.Get());
    }
    else if (Speed > 20.0f)
    {
        Want = WalkAnim ? WalkAnim.Get() : IdleAnim.Get();
    }
    else
    {
        Want = IdleAnim.Get();
    }
    // Standing still while aiming holds the aim pose (arm raised toward camera).
    if (bAimingState && Speed < 60.0f && AimAnim)
    {
        Want = AimAnim.Get();
    }
    if (Want && Want != CurrentAnim)
    {
        CurrentAnim = Want;
        GetMesh()->PlayAnimation(Want, true);
    }
    if (Want && GetMesh()->GetAnimInstance())
    {
        // Sprint plays the run cycle faster; jog/aim at normal rate.
        const bool bRun = (Want == RunAnim.Get());
        const float Rate = bRun ? FMath::Clamp(Speed / 480.0f, 0.85f, 1.45f) : 1.0f;
        if (GetMesh()->GetPlayRate() != Rate)
        {
            GetMesh()->SetPlayRate(Rate);
        }
    }
}

void ADemonCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    // Jump / landing transitions: one-shot takeoff & landing, looping air pose
    // handled by FRealAvatarPose while CharacterMovement reports falling.
    if (UCharacterMovementComponent* AirMove = GetCharacterMovement())
    {
        const bool bInAirNow = AirMove->IsFalling();
        if (!bDown && bInAirNow != bWasInAir)
        {
            RealPose.PlayOneShot(bInAirNow ? TEXT("Jump_Start") : TEXT("Jump_Land"), bInAirNow ? 0.28f : 0.36f);
        }
        bWasInAir = bInAirNow;
    }
    UpdateLocomotionAnim();

    // WASTED / BUSTED: input is frozen while the banner plays, then respawn.
    if (bDown)
    {
        DownTimer -= DeltaSeconds;
        if (DownTimer <= 0.0f)
        {
            bDown = false;
            bDownBusted = false;
            Respawn();
        }
        return;
    }

    // Footsteps while moving on foot.
    if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
    {
        FootstepTimer -= DeltaSeconds;
        const float Spd = MoveComp->Velocity.Size2D();
        if (MoveComp->IsMovingOnGround() && Spd > 120.0f && FootstepTimer <= 0.0f)
        {
            DemonAudio::Play(this, TEXT("SW_Footstep"), 0.30f, FMath::FRandRange(0.85f, 1.12f));
            FootstepTimer = Spd > 480.0f ? 0.26f : 0.38f;
        }
    }

    APlayerController* PC = Cast<APlayerController>(GetController());
    if (!PC)
    {
        return;
    }
    UCharacterMovementComponent* Move = GetCharacterMovement();

    if (!bInputReady)
    {
        bInputReady = true;
        PC->SetControlRotation(FRotator(-18.0f, 0.0f, 0.0f));
        FInputModeGameOnly InputMode;
        PC->SetInputMode(InputMode);
        PC->bShowMouseCursor = false;
        LastMoveLogPos = GetActorLocation();
    }
    if (PC->bShowMouseCursor)
    {
        PC->bShowMouseCursor = false;
    }

    // ---- Mouse look: GTA-style orbit camera (spring arm follows control rotation) ----
    const float MouseX = PC->GetInputAnalogKeyState(EKeys::MouseX);
    const float MouseY = PC->GetInputAnalogKeyState(EKeys::MouseY);
    // Mouse capture recentres the cursor on the first click and can report a
    // huge one-frame delta; ignore warp spikes so the camera never spins.
    const bool bWarpSpike = FMath::Abs(MouseX) > 35.0f || FMath::Abs(MouseY) > 35.0f;
    if (bWarpSpike && !bLoggedLook)
    {
        bLoggedLook = true;
        UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: ignored mouse warp spike x=%.1f y=%.1f"), MouseX, MouseY);
    }
    if (bWarpSpike)
    {
        LookIdleTime = 0.0f;
    }
    else if (!FMath::IsNearlyZero(MouseX) || !FMath::IsNearlyZero(MouseY))
    {
        FRotator CR = PC->GetControlRotation();
        CR.Yaw += MouseX * 1.6f;
        CR.Pitch = FMath::Clamp(CR.Pitch + MouseY * 1.6f, -68.0f, 28.0f);
        CR.Roll = 0.0f;
        PC->SetControlRotation(CR);
        LookIdleTime = 0.0f;
        if (!bLoggedLook)
        {
            bLoggedLook = true;
            UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: mouse look delta x=%.2f y=%.2f -> yaw=%.1f pitch=%.1f"),
                   MouseX, MouseY, CR.Yaw, CR.Pitch);
        }
    }
    else
    {
        LookIdleTime += DeltaSeconds;
    }

    // Mouse wheel zooms the third-person camera in/out.
    const float Wheel = PC->GetInputAnalogKeyState(EKeys::MouseWheelAxis);
    if (FMath::Abs(Wheel) > 0.01f)
    {
        CamArm = FMath::Clamp(CamArm - Wheel * 65.0f, 260.0f, 1100.0f);
        UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: camera zoom arm=%.0f"), CamArm);
    }

    // RMB = aim: shoulder-camera zoom, character turns to face the camera and
    // strafes. Shift = sprint, Space = jump.
    const bool bAiming = PC->IsInputKeyDown(EKeys::RightMouseButton);
    bAimingState = bAiming;
    if (bAiming != bWasAiming)
    {
        bWasAiming = bAiming;
        UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: aim=%d"), bAiming ? 1 : 0);
    }
    const bool bSprinting = PC->IsInputKeyDown(EKeys::LeftShift) && !bAiming;
    if (bSprinting != bWasSprinting)
    {
        bWasSprinting = bSprinting;
        UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: sprint=%d"), bSprinting ? 1 : 0);
    }

    if (CameraBoom && Camera)
    {
        const float WantArm = bAiming ? 380.0f : CamArm;
        CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, WantArm, DeltaSeconds, 10.0f);
        const FVector WantOffset = bAiming ? FVector(0.0f, 78.0f, 32.0f) : FVector::ZeroVector;
        CameraBoom->SocketOffset = FMath::VInterpTo(CameraBoom->SocketOffset, WantOffset, DeltaSeconds, 10.0f);
        Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, bAiming ? 78.0f : 90.0f, DeltaSeconds, 8.0f));
    }
    if (Move)
    {
        Move->MaxWalkSpeed = bAiming ? 240.0f : (bSprinting ? 780.0f : 430.0f);
        Move->bOrientRotationToMovement = !bAiming;
    }

    // ---- Movement: camera-relative WASD; character turns to travel (or faces camera while aiming) ----
    const float Forward = (PC->IsInputKeyDown(EKeys::W) ? 1.0f : 0.0f) - (PC->IsInputKeyDown(EKeys::S) ? 1.0f : 0.0f);
    const float Right = (PC->IsInputKeyDown(EKeys::D) ? 1.0f : 0.0f) - (PC->IsInputKeyDown(EKeys::A) ? 1.0f : 0.0f);
    if (FMath::Abs(Forward) > 0.0f || FMath::Abs(Right) > 0.0f)
    {
        const FRotator ControlYaw(0.0f, PC->GetControlRotation().Yaw, 0.0f);
        const FRotationMatrix YawMat(ControlYaw);
        if (FMath::Abs(Forward) > 0.0f)
        {
            AddMovementInput(YawMat.GetUnitAxis(EAxis::X), Forward);
        }
        if (FMath::Abs(Right) > 0.0f)
        {
            AddMovementInput(YawMat.GetUnitAxis(EAxis::Y), Right);
        }
        if (!bLoggedMoveKey)
        {
            bLoggedMoveKey = true;
            UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: WASD f=%.1f r=%.1f cam_yaw=%.1f"),
                   Forward, Right, PC->GetControlRotation().Yaw);
        }
    }
    if (bAiming)
    {
        const FRotator Target(0.0f, PC->GetControlRotation().Yaw, 0.0f);
        SetActorRotation(FMath::RInterpTo(GetActorRotation(), Target, DeltaSeconds, 14.0f));
    }

    // Jump on Space (hold for higher arc, release to cut).
    if (PC->WasInputKeyJustPressed(EKeys::SpaceBar))
    {
        Jump();
        UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: jump"));
    }
    if (!PC->IsInputKeyDown(EKeys::SpaceBar))
    {
        StopJumping();
    }

    // GTA-style soft camera follow: after a moment without mouse input the
    // camera eases in behind the direction of travel (never while aiming).
    const float Speed2D = GetVelocity().Size2D();
    if (!bAiming && LookIdleTime > 1.0f && Speed2D > 120.0f)
    {
        FRotator CR = PC->GetControlRotation();
        CR.Yaw = FMath::FixedTurn(CR.Yaw, GetVelocity().Rotation().Yaw, 55.0f * DeltaSeconds);
        CR.Roll = 0.0f;
        PC->SetControlRotation(CR);
    }

    // Throttled movement log so headless input checks can be read from the log.
    MoveLogTimer += DeltaSeconds;
    if (MoveLogTimer >= 2.0f)
    {
        MoveLogTimer = 0.0f;
        const FVector Now = GetActorLocation();
        const float Moved = FVector::Dist2D(Now, LastMoveLogPos);
        if (Moved > 1.0f)
        {
            UE_LOG(LogTemp, Display, TEXT("DEMON PLAYER move: moved_2s=%.0f cm/s=%.0f yaw=%.0f pos=(%.0f, %.0f)"),
                   Moved, GetVelocity().Size2D(), GetActorRotation().Yaw, Now.X, Now.Y);
        }
        LastMoveLogPos = Now;
    }

    AttackCooldown = FMath::Max(0.0f, AttackCooldown - DeltaSeconds);
    EnterCooldown = FMath::Max(0.0f, EnterCooldown - DeltaSeconds);
    Weapon.Tick(DeltaSeconds);
    if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
    {
        // GTA-style: LMB punches on foot; RMB aim + LMB fires the pistol.
        if (bAiming)
        {
            TryShoot();
        }
        else
        {
            TryAttack();
        }
    }
    else if (bAiming && WeaponIndex == 1 && PC->IsInputKeyDown(EKeys::LeftMouseButton))
    {
        TryShoot();   // SMG is automatic while aimed
    }
    if (PC->WasInputKeyJustPressed(EKeys::Q))
    {
        TryAttack();
    }
    if (PC->WasInputKeyJustPressed(EKeys::R))
    {
        if (Weapon.StartReload())
        {
            DemonAudio::Play(this, TEXT("SW_Reload"), 0.65f);
            RealPose.PlayOneShot(TEXT("Pistol_Reload"), 1.35f);
        }
    }
    // Weapon slots: 1 = pistol, 2 = SMG, Tab cycles.
    if (PC->WasInputKeyJustPressed(EKeys::One))
    {
        SwitchWeapon(0);
    }
    if (PC->WasInputKeyJustPressed(EKeys::Two))
    {
        SwitchWeapon(1);
    }
    if (PC->WasInputKeyJustPressed(EKeys::Tab))
    {
        SwitchWeapon(1 - WeaponIndex);
    }
    // F enters a car only when standing right beside it (GTA-style context
    // key; short radius so it does not hijack mission F-interactions).
    if (PC->WasInputKeyJustPressed(EKeys::F) && EnterCooldown <= 0.0f)
    {
        TryEnterVehicle(330.0f);
    }
    if (PC->WasInputKeyJustPressed(EKeys::E) && EnterCooldown <= 0.0f)
    {
        TryEnterVehicle(380.0f);
    }
}

void ADemonCharacter::TryAttack()
{
    if (AttackCooldown > 0.0f || !GetWorld())
    {
        return;
    }
    AttackCooldown = 0.35f;
    DemonAudio::Play(this, TEXT("SW_Punch"), 0.65f, FMath::FRandRange(0.92f, 1.06f));
    RealPose.PlayOneShot(TEXT("Punch_Jab"), 0.55f);

    ADemonNPC* Best = nullptr;
    float BestDistSq = 260.0f * 260.0f;
    for (TActorIterator<ADemonNPC> It(GetWorld()); It; ++It)
    {
        ADemonNPC* Npc = *It;
        if (!Npc || Npc->bDead)
        {
            continue;
        }
        const float DistSq = FVector::DistSquared(Npc->GetActorLocation(), GetActorLocation());
        if (DistSq < BestDistSq)
        {
            BestDistSq = DistSq;
            Best = Npc;
        }
    }
    if (Best)
    {
        UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON melee hit %s for 50"), *Best->Archetype);
        Best->TakeHit(50.0f);
        DemonAudio::Play(this, TEXT("SW_HitFlesh"), 0.75f, FMath::FRandRange(0.95f, 1.08f));
    }
}

void ADemonCharacter::TryShoot()
{
    if (!Weapon.Fire())
    {
        if (Weapon.Ammo == 0 && !Weapon.bReloading)
        {
            if (Weapon.StartReload())
            {
                DemonAudio::Play(this, TEXT("SW_Reload"), 0.65f);
                RealPose.PlayOneShot(TEXT("Pistol_Reload"), 1.35f);
            }
        }
        return;
    }
    DemonAudio::Play(this, WeaponIndex == 1 ? TEXT("SW_ShotSmg") : TEXT("SW_ShotPistol"),
                     0.9f, FMath::FRandRange(0.94f, 1.05f));
    UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON shot ammo=%d/%d"), Weapon.Ammo, Weapon.Reserve);
    RealPose.PlayOneShot(TEXT("Pistol_Shoot"), 0.32f);
    if (Camera && GetWorld())
    {
        const FVector AimDir = Camera->GetForwardVector();
        const FVector Muzzle = Camera->GetComponentLocation() + AimDir * 150.0f
                               + Camera->GetRightVector() * 16.0f - FVector(0.0f, 0.0f, 14.0f);
        ADemonSpriteFX::SpawnMuzzleFlash(GetWorld(), Muzzle, AimDir);
    }
    // Gunfire makes nearby ordinary pedestrians panic and run (GTA crowd).
    if (UWorld* ShotWorld = GetWorld())
    {
        int32 Fled = 0;
        for (TActorIterator<ADemonNPC> It(ShotWorld); It; ++It)
        {
            ADemonNPC* Npc = *It;
            if (!Npc || Npc->bDead)
            {
                continue;
            }
            if (FVector::DistSquared(Npc->GetActorLocation(), GetActorLocation()) > 3000.0f * 3000.0f)
            {
                continue;
            }
            const FString& A = Npc->Archetype;
            if (A == TEXT("civilian") || A == TEXT("monk") || A == TEXT("dock_worker") || A == TEXT("cyber_punk"))
            {
                if (Npc->Behavior == EDemonBehavior::Flee)
                {
                    continue;   // already panicking
                }
                Npc->Behavior = EDemonBehavior::Flee;
                Npc->IdleTimer = 0.0f;
                ++Fled;
            }
        }
        if (Fled > 0)
        {
            UE_LOG(LogTemp, Display, TEXT("DEMON PANIC: %d pedestrians fled from gunfire"), Fled);
        }
    }
    if (!GetWorld() || !Camera)
    {
        return;
    }
    const FVector Start = Camera->GetComponentLocation() + Camera->GetForwardVector() * 120.0f;
    const FVector End = Start + Camera->GetForwardVector() * 8000.0f;
    FHitResult Hit;
    FCollisionQueryParams Params(FName(TEXT("DemonShot")), true, this);
    if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
    {
        if (ADemonNPC* Npc = Cast<ADemonNPC>(Hit.GetActor()))
        {
            const float Dmg = GetWeaponDamage();
            Npc->TakeHit(Dmg);
            DemonAudio::Play(this, TEXT("SW_HitFlesh"), 0.7f, FMath::FRandRange(0.95f, 1.08f));
            UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON hit %s for %.0f (ammo %d/%d)"),
                   *Npc->Archetype, Dmg, Weapon.Ammo, Weapon.Reserve);
        }
        else if (ADemonCar* HitCar = Cast<ADemonCar>(Hit.GetActor()))
        {
            HitCar->TakeHit(GetWeaponDamage());
            DemonAudio::PlayAt(this, TEXT("SW_HitFlesh"), Hit.ImpactPoint, 0.6f, 0.7f, 4000.0f);
            UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON car hit %s"), *HitCar->GetName());
        }
    }
}

void ADemonCharacter::TakeHit(float Damage)
{
    if (Health <= 0.0f || bDown)
    {
        return;
    }
    const float BeforeTotal = Health + Armor;
    ApplyDemonDamage(Health, Armor, Damage);
    if (Health + Armor < BeforeTotal - 0.01f)
    {
        DemonAudio::Play(this, TEXT("SW_HitFlesh"), 0.55f, FMath::FRandRange(0.85f, 0.95f));
    }
    if (Health <= 0.0f)
    {
        Health = 0.0f;
        bDown = true;
        bDownBusted = false;
        DownTimer = 3.0f;
        RealPose.PlayOneShot(TEXT("Death01"), 2.75f);
        DemonAudio::Play(this, TEXT("SW_Wasted"), 0.9f);
        if (UCharacterMovementComponent* Move = GetCharacterMovement())
        {
            Move->StopMovementImmediately();
        }
        if (UWorld* DownWorld = GetWorld())
        {
            if (ADemonGameState* GS = DownWorld->GetGameState<ADemonGameState>())
            {
                GS->ShowBanner(TEXT("WASTED"), 1, 3.0f);
            }
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON PLAYER died — WASTED, respawning at PlayerStart"));
    }
}

void ADemonCharacter::TriggerBusted()
{
    if (bDown)
    {
        return;
    }
    bDown = true;
    bDownBusted = true;
    DownTimer = 2.8f;
    Health = 100.0f;
    Armor = 50.0f;
    DemonAudio::Play(this, TEXT("SW_Wasted"), 0.8f);
    if (UCharacterMovementComponent* Move = GetCharacterMovement())
    {
        Move->StopMovementImmediately();
    }
    if (UWorld* BustWorld = GetWorld())
    {
        if (ADemonGameState* GS = BustWorld->GetGameState<ADemonGameState>())
        {
            GS->ShowBanner(TEXT("BUSTED"), 2, 2.8f);
        }
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON POLICE: BUSTED — respawning at PlayerStart"));
}

void ADemonCharacter::SwitchWeapon(int32 NewIndex)
{
    if (bDown || NewIndex == WeaponIndex || NewIndex < 0 || NewIndex > 1)
    {
        return;
    }
    WeaponSlots[WeaponIndex] = Weapon;
    WeaponIndex = NewIndex;
    Weapon = WeaponSlots[NewIndex];
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.6f, WeaponIndex == 1 ? 1.15f : 0.9f);
    UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON switch=%s ammo=%d/%d"),
           WeaponIndex == 1 ? TEXT("SMG") : TEXT("PISTOL"), Weapon.Ammo, Weapon.Reserve);
}

void ADemonCharacter::Respawn()
{
    FVector StartLoc(0.0f, 0.0f, 200.0f);
    if (GetWorld())
    {
        for (TActorIterator<AActor> It(GetWorld()); It; ++It)
        {
            AActor* A = *It;
            if (!A)
            {
                continue;
            }
            const FString Label = ADemonGameMode::ActorLabel(A);
            if (Label.StartsWith(TEXT("PlayerStart")))
            {
                StartLoc = A->GetActorLocation();
                break;
            }
        }
    }
    SetActorLocation(StartLoc);
    Health = 100.0f;
    Armor = 50.0f;
    bWasInAir = false;
    RealPose.StopOneShot();
    if (GetWorld())
    {
        if (ADemonGameMode* GM = GetWorld()->GetAuthGameMode<ADemonGameMode>())
        {
            GM->NotifyPlayerDied();
        }
    }
}

void ADemonCharacter::TryEnterVehicle(float MaxDistCm)
{
    APlayerController* PC = Cast<APlayerController>(GetController());
    if (!PC || !GetWorld())
    {
        return;
    }

    ADemonCar* Best = nullptr;
    float BestDistSq = MaxDistCm * MaxDistCm;
    float NearestSq = 1.0e12f;
    FString NearestName;
    ADemonCar* NearestCar = nullptr;
    for (TActorIterator<ADemonCar> It(GetWorld()); It; ++It)
    {
        ADemonCar* Car = *It;
        if (!Car || Car->Driver != nullptr)
        {
            continue;
        }
        const float DistSq = FVector::DistSquared(Car->GetActorLocation(), GetActorLocation());
        if (DistSq < NearestSq)
        {
            NearestSq = DistSq;
            NearestName = Car->GetName();
            NearestCar = Car;
        }
        if (DistSq < BestDistSq)
        {
            BestDistSq = DistSq;
            Best = Car;
        }
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: enter attempt radius=%.0f nearest=%s dist=%.0f at (%.0f, %.0f, %.0f) player=(%.0f, %.0f, %.0f)"),
           MaxDistCm, *NearestName, FMath::Sqrt(NearestSq),
           NearestCar ? NearestCar->GetActorLocation().X : 0.0f,
           NearestCar ? NearestCar->GetActorLocation().Y : 0.0f,
           NearestCar ? NearestCar->GetActorLocation().Z : 0.0f,
           GetActorLocation().X, GetActorLocation().Y, GetActorLocation().Z);
    if (Best && Best->EnterVehicle(this))
    {
        PersonalCar = Best;
        PC->Possess(Best);
        UE_LOG(LogTemp, Display, TEXT("DEMON PLAYER entered vehicle %s"), *Best->GetName());
    }
    else if (Best)
    {
        UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: EnterVehicle refused %s"), *Best->GetName());
    }
}

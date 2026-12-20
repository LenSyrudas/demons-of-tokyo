#include "DemonCharacter.h"
#include "DemonAudio.h"
#include "DemonEffects.h"
#include "DemonGrenade.h"
#include "DemonCar.h"
#include "DemonGameMode.h"
#include "DemonGameState.h"
#include "DemonNPC.h"
#include "DemonTypes.h"
#include "DemonInput.h"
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

    // Weapon slots: 0 pistol, 1 SMG, 2 shotgun, 3 rifle (stats in DemonTypes.h).
    for (int32 i = 0; i < DemonWeaponCount(); ++i)
    {
        InitDemonWeaponState(WeaponSlots[i], GetDemonWeaponSpec(i));
    }
    WeaponIndex = 0;
    Weapon = WeaponSlots[0];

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
        ApplyWeaponVisual();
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
        ApplyWeaponVisual();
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

void ADemonCharacter::PlayBespokePose(const FString& ClipName, float Duration)
{
    if (bRealAvatar && !ClipName.IsEmpty() && Duration > 0.0f)
    {
        RealPose.PlayOneShot(ClipName, Duration);
        UE_LOG(LogTemp, Display, TEXT("DEMON ANIM: player bespoke pose=%s dur=%.2f"), *ClipName, Duration);
    }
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

    // Out-of-combat health regeneration up to 50% max HP (GTA-style sustain).
    TimeSinceDamage += DeltaSeconds;
    const float RegenCap = MaxHealth * 0.5f;
    if (!bDown && Health > 0.0f && Health < RegenCap && TimeSinceDamage > 5.0f)
    {
        Health = FMath::Min(RegenCap, Health + 4.0f * DeltaSeconds);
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
    const FDemonCampaign* InputOpt = nullptr;
    ADemonGameState* InputGS = GetWorld() ? GetWorld()->GetGameState<ADemonGameState>() : nullptr;
    if (InputGS)
    {
        InputOpt = &InputGS->Campaign;
    }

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
        float LookSens = 1.0f;
        float InvertY = 1.0f;
        if (ADemonGameState* LookGS = GetWorld() ? GetWorld()->GetGameState<ADemonGameState>() : nullptr)
        {
            LookSens = LookGS->Campaign.MouseSensitivity;
            InvertY = LookGS->Campaign.bInvertY ? -1.0f : 1.0f;
        }
        FRotator CR = PC->GetControlRotation();
        CR.Yaw += MouseX * 1.6f * LookSens;
        CR.Pitch = FMath::Clamp(CR.Pitch + MouseY * 1.6f * LookSens * InvertY, -68.0f, 28.0f);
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
    // Weapon recoil kick: smoothly add the queued pitch to the camera.
    if (RecoilPitch > 0.001f)
    {
        const float Step = FMath::Min(RecoilPitch, 26.0f * DeltaSeconds + 0.08f);
        FRotator CR = PC->GetControlRotation();
        CR.Pitch = FMath::Clamp(CR.Pitch + Step, -68.0f, 28.0f);
        CR.Roll = 0.0f;
        PC->SetControlRotation(CR);
        RecoilPitch = FMath::Max(0.0f, RecoilPitch - Step);
    }

    // Gamepad right stick camera look (with radial deadzone).
    {
        const float PadRX = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX);
        const float PadRY = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY);
        const float PadMag = FMath::Sqrt(PadRX * PadRX + PadRY * PadRY);
        if (PadMag > 0.22f)
        {
            const float Norm = FMath::Clamp((PadMag - 0.22f) / 0.78f, 0.0f, 1.0f) / PadMag;
            const float LX = PadRX * Norm;
            const float LY = PadRY * Norm;
            float LookSens = InputOpt ? InputOpt->MouseSensitivity : 1.0f;
            const float InvertY = (InputOpt && InputOpt->bInvertY) ? -1.0f : 1.0f;
            FRotator CR = PC->GetControlRotation();
            CR.Yaw += LX * 150.0f * DeltaSeconds * LookSens;
            CR.Pitch = FMath::Clamp(CR.Pitch + LY * 110.0f * DeltaSeconds * LookSens * InvertY, -68.0f, 28.0f);
            CR.Roll = 0.0f;
            PC->SetControlRotation(CR);
            LookIdleTime = 0.0f;
            if (InputGS)
            {
                InputGS->bUsingGamepad = true;
            }
        }
    }

    // Mouse wheel zooms the third-person camera in/out.
    const float Wheel = PC->GetInputAnalogKeyState(EKeys::MouseWheelAxis);
    if (FMath::Abs(Wheel) > 0.01f)
    {
        CamArm = FMath::Clamp(CamArm - Wheel * 65.0f, 260.0f, 1100.0f);
        UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: camera zoom arm=%.0f"), CamArm);
    }

    // Aim: shoulder-camera zoom, character turns to face the camera and
    // strafes. Toggle-aim option latches on press instead of hold.
    bool bAiming = false;
    if (InputOpt && InputOpt->bToggleAim)
    {
        if (DemonActionPressed(PC, InputOpt, DemonInput::Aim))
        {
            bToggleAiming = !bToggleAiming;
        }
        bAiming = bToggleAiming;
    }
    else
    {
        bToggleAiming = false;
        bAiming = DemonActionDown(PC, InputOpt, DemonInput::Aim);
    }
    bAimingState = bAiming;
    if (bAiming != bWasAiming)
    {
        bWasAiming = bAiming;
        UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: aim=%d"), bAiming ? 1 : 0);
    }
    const bool bSprinting = DemonActionDown(PC, InputOpt, DemonInput::Sprint) && !bAiming;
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
        const float BaseFOV = InputOpt ? InputOpt->FieldOfView : 90.0f;
        const float AimFOV = FMath::Max(55.0f, BaseFOV - 12.0f);
        Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, bAiming ? AimFOV : BaseFOV, DeltaSeconds, 8.0f));
        const float Brightness = InputOpt ? InputOpt->Brightness : 1.0f;
        if (!FMath::IsNearlyEqual(Brightness, 1.0f, 0.001f))
        {
            Camera->PostProcessSettings.bOverride_AutoExposureBias = true;
            Camera->PostProcessSettings.AutoExposureBias =
                DemonDisplay::BaseExposureBias + (Brightness - 1.0f) * 2.5f;
        }
        else
        {
            Camera->PostProcessSettings.bOverride_AutoExposureBias = false;
        }
        Camera->PostProcessBlendWeight = 1.0f;
    }
    if (Move)
    {
        Move->MaxWalkSpeed = bAiming ? 240.0f : (bSprinting ? 780.0f : 430.0f);
        Move->bOrientRotationToMovement = !bAiming;
    }

    // ---- Movement: camera-relative move keys + gamepad left stick ----
    auto Dead = [](float V)
    {
        const float D = 0.22f;
        return FMath::Abs(V) < D ? 0.0f : FMath::Clamp((V - FMath::Sign(V) * D) / (1.0f - D), -1.0f, 1.0f);
    };
    const float PadMoveX = Dead(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX));
    const float PadMoveY = Dead(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY));
    const float Forward = FMath::Clamp((DemonActionDown(PC, InputOpt, DemonInput::Forward) ? 1.0f : 0.0f) -
                                       (DemonActionDown(PC, InputOpt, DemonInput::Back) ? 1.0f : 0.0f) + PadMoveY, -1.0f, 1.0f);
    const float Right = FMath::Clamp((DemonActionDown(PC, InputOpt, DemonInput::Right) ? 1.0f : 0.0f) -
                                     (DemonActionDown(PC, InputOpt, DemonInput::Left) ? 1.0f : 0.0f) + PadMoveX, -1.0f, 1.0f);
    if (InputGS)
    {
        if (!FMath::IsNearlyZero(PadMoveX) || !FMath::IsNearlyZero(PadMoveY))
        {
            InputGS->bUsingGamepad = true;
        }
        else if (!FMath::IsNearlyZero(MouseX) || !FMath::IsNearlyZero(MouseY) ||
                 PC->IsInputKeyDown(DemonActionKey(InputOpt, DemonInput::Forward)) ||
                 PC->IsInputKeyDown(DemonActionKey(InputOpt, DemonInput::Back)) ||
                 PC->IsInputKeyDown(DemonActionKey(InputOpt, DemonInput::Left)) ||
                 PC->IsInputKeyDown(DemonActionKey(InputOpt, DemonInput::Right)))
        {
            InputGS->bUsingGamepad = false;
        }
    }
    if (!bInCover && (FMath::Abs(Forward) > 0.0f || FMath::Abs(Right) > 0.0f))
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

    // Jump / exit cover / dodge roll (sprint + jump while moving).
    if (DemonActionPressed(PC, InputOpt, DemonInput::Jump))
    {
        if (bInCover)
        {
            ExitCover();
        }
        else if (bSprinting && !bAiming && DodgeCooldown <= 0.0f && (FMath::Abs(Forward) > 0.0f || FMath::Abs(Right) > 0.0f))
        {
            const FRotator ControlYaw(0.0f, PC->GetControlRotation().Yaw, 0.0f);
            const FRotationMatrix DodgeMat(ControlYaw);
            const FVector Dir = (DodgeMat.GetUnitAxis(EAxis::X) * Forward + DodgeMat.GetUnitAxis(EAxis::Y) * Right).GetSafeNormal2D();
            TryDodgeRoll(Dir);
        }
        else
        {
            Jump();
            UE_LOG(LogTemp, Display, TEXT("DEMON INPUT: jump"));
        }
    }
    if (!DemonActionDown(PC, InputOpt, DemonInput::Jump))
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
    GrenadeCooldown = FMath::Max(0.0f, GrenadeCooldown - DeltaSeconds);
    if (MeleeComboTimer > 0.0f)
    {
        MeleeComboTimer = FMath::Max(0.0f, MeleeComboTimer - DeltaSeconds);
        if (MeleeComboTimer <= 0.0f)
        {
            MeleeComboIndex = 0;
        }
    }
    DodgeCooldown = FMath::Max(0.0f, DodgeCooldown - DeltaSeconds);
    DodgeTimer = FMath::Max(0.0f, DodgeTimer - DeltaSeconds);
    if (DemonActionPressed(PC, InputOpt, DemonInput::Cover))
    {
        ToggleCover();
    }
    if (bInCover)
    {
        CoverCheckTimer -= DeltaSeconds;
        if (CoverCheckTimer <= 0.0f && GetWorld())
        {
            CoverCheckTimer = 0.25f;
            FHitResult WallHit;
            FCollisionQueryParams CoverParams(FName(TEXT("DemonCoverCheck")), false, this);
            const FVector From = GetActorLocation() + FVector(0.0f, 0.0f, 40.0f);
            if (!GetWorld()->LineTraceSingleByChannel(WallHit, From, From - CoverNormal * 230.0f, ECC_Visibility, CoverParams))
            {
                ExitCover();
            }
        }
    }
    Weapon.Tick(DeltaSeconds);
    if (DemonActionPressed(PC, InputOpt, DemonInput::Fire))
    {
        // GTA-style: fire key punches on foot; aim or cover + fire shoots.
        if (bAiming || bInCover)
        {
            TryShoot();
        }
        else
        {
            TryAttack();
        }
    }
    else if ((bAiming || bInCover) && DemonActionDown(PC, InputOpt, DemonInput::Fire) &&
             GetDemonWeaponSpec(WeaponIndex).bAuto)
    {
        TryShoot();   // automatic weapons fire while the fire key is held
    }
    if (DemonActionPressed(PC, InputOpt, DemonInput::Melee))
    {
        TryAttack();
    }
    if (DemonActionPressed(PC, InputOpt, DemonInput::ThrowGrenade))
    {
        TryThrowGrenade();
    }
    if (DemonActionPressed(PC, InputOpt, DemonInput::Reload))
    {
        if (Weapon.StartReload())
        {
            DemonAudio::Play(this, TEXT("SW_Reload"), 0.65f);
            RealPose.PlayOneShot(TEXT("Pistol_Reload"), 1.35f);
        }
    }
    // Weapon slots: 1 pistol, 2 SMG, 3 shotgun, 4 rifle, next-weapon cycles.
    if (DemonActionPressed(PC, InputOpt, DemonInput::Weapon1))
    {
        SwitchWeapon(0);
    }
    if (DemonActionPressed(PC, InputOpt, DemonInput::Weapon2))
    {
        SwitchWeapon(1);
    }
    if (DemonActionPressed(PC, InputOpt, DemonInput::Weapon3))
    {
        SwitchWeapon(2);
    }
    if (DemonActionPressed(PC, InputOpt, DemonInput::Weapon4))
    {
        SwitchWeapon(3);
    }
    if (DemonActionPressed(PC, InputOpt, DemonInput::NextWeapon))
    {
        CycleWeapon();
    }
    // Interact enters a car only when standing right beside it (GTA-style
    // context key; short radius so it does not hijack mission interactions).
    if (DemonActionPressed(PC, InputOpt, DemonInput::Interact) && EnterCooldown <= 0.0f)
    {
        TryEnterVehicle(330.0f);
    }
    if (DemonActionPressed(PC, InputOpt, DemonInput::ExitVehicle) && EnterCooldown <= 0.0f)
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
    // Three-hit combo: Jab -> Cross -> Bespoke_Finisher. Hits chained within
    // 1.25 s escalate damage, reach and cooldown; the finisher staggers harder.
    const int32 Combo = MeleeComboTimer > 0.0f ? (MeleeComboIndex % 3) : 0;
    MeleeComboIndex = Combo + 1;
    MeleeComboTimer = 1.25f;
    AttackCooldown = Combo == 2 ? 0.55f : 0.32f;
    const float Damage = Combo == 0 ? 50.0f : (Combo == 1 ? 62.0f : 95.0f);
    const float Range = Combo == 2 ? 310.0f : 260.0f;
    static const TCHAR* ComboClips[] = {TEXT("Punch_Jab"), TEXT("Punch_Cross"), TEXT("Bespoke_Finisher")};
    DemonAudio::Play(this, TEXT("SW_Punch"), 0.65f, FMath::FRandRange(0.92f, 1.06f) * (Combo == 2 ? 0.82f : 1.0f));
    RealPose.PlayOneShot(ComboClips[Combo], Combo == 2 ? 0.70f : 0.52f);

    ADemonNPC* Best = nullptr;
    float BestDistSq = Range * Range;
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
        UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON melee combo=%d hit %s for %.0f"), Combo + 1, *Best->Archetype, Damage);
        Best->TakeHit(Damage);
        DemonAudio::Play(this, TEXT("SW_HitFlesh"), Combo == 2 ? 0.9f : 0.75f,
                         FMath::FRandRange(0.95f, 1.08f) * (Combo == 2 ? 0.8f : 1.0f));
        if (Combo == 2)
        {
            ADemonSpriteFX::SpawnImpactSparks(GetWorld(), Best->GetActorLocation() + FVector(0.0f, 0.0f, 60.0f),
                                              FVector::UpVector);
        }
    }
}

bool ADemonCharacter::TryThrowGrenade()
{
    if (bDown || GrenadeCooldown > 0.0f || !GetWorld())
    {
        return false;
    }
    if (Grenades <= 0)
    {
        DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.55f);
        UE_LOG(LogTemp, Display, TEXT("DEMON GRENADE: empty"));
        return false;
    }
    --Grenades;
    GrenadeCooldown = 0.9f;
    const FRotator AimRot = Camera ? Camera->GetComponentRotation() : GetActorRotation();
    const FVector Dir = AimRot.Vector();
    const FVector Fwd = GetActorForwardVector();
    const FVector Origin = GetActorLocation() + Fwd * 55.0f + FVector(0.0f, 0.0f, 70.0f);
    const FVector InVelocity = Dir * 1900.0f + FVector(0.0f, 0.0f, 380.0f);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ADemonGrenade* Grenade = GetWorld()->SpawnActor<ADemonGrenade>(
        ADemonGrenade::StaticClass(), Origin, AimRot, Params);
    if (Grenade)
    {
        Grenade->Launch(InVelocity);
    }
    DemonAudio::Play(this, TEXT("SW_Throw"), 0.7f, FMath::FRandRange(0.95f, 1.05f));
    RealPose.PlayOneShot(TEXT("Punch_Cross"), 0.42f);
    UE_LOG(LogTemp, Display, TEXT("DEMON GRENADE: throw remaining=%d vel=(%.0f, %.0f, %.0f)"),
           Grenades, InVelocity.X, InVelocity.Y, InVelocity.Z);
    return true;
}

bool ADemonCharacter::ReloadCurrentWeapon()
{
    if (bDown)
    {
        return false;
    }
    if (!Weapon.StartReload())
    {
        return false;
    }
    DemonAudio::Play(this, TEXT("SW_Reload"), 0.65f);
    RealPose.PlayOneShot(TEXT("Pistol_Reload"), 1.35f);
    UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON reload weapon=%s ammo=%d/%d"), *GetWeaponName(), Weapon.Ammo, Weapon.Reserve);
    return true;
}

bool ADemonCharacter::FireCurrentWeapon(const FVector& OriginBase, float ForwardOffset, const FVector& BaseDirection,
                                        AActor* IgnoreActor, bool bVehicle, const FVector& NoiseLocation)
{
    const FDemonWeaponSpec Spec = GetDemonWeaponSpec(WeaponIndex);
    if (!Weapon.Fire())
    {
        if (Weapon.Ammo == 0 && !Weapon.bReloading)
        {
            ReloadCurrentWeapon();
        }
        return false;
    }
    const TCHAR* ShotSound = TEXT("SW_ShotPistol");
    float ShotPitch = FMath::FRandRange(0.95f, 1.05f);
    if (WeaponIndex == 1)
    {
        ShotSound = TEXT("SW_ShotSmg");
        ShotPitch = FMath::FRandRange(0.94f, 1.05f);
    }
    else if (WeaponIndex == 2)
    {
        ShotPitch = FMath::FRandRange(0.76f, 0.86f);
    }
    else if (WeaponIndex == 3)
    {
        ShotPitch = FMath::FRandRange(0.86f, 0.96f);
    }
    if (!bVehicle)
    {
        const float Kick = WeaponIndex == 2 ? 2.8f : (WeaponIndex == 3 ? 2.0f : (WeaponIndex == 1 ? 0.8f : 1.2f));
        RecoilPitch = FMath::Min(RecoilPitch + Kick, 9.0f);
    }
    DemonAudio::Play(this, ShotSound, 0.9f, ShotPitch);
    UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON shot weapon=%s ammo=%d/%d vehicle=%d"),
           Spec.Name, Weapon.Ammo, Weapon.Reserve, bVehicle ? 1 : 0);
    if (!bVehicle)
    {
        RealPose.PlayOneShot(TEXT("Pistol_Shoot"), 0.32f);
    }
    if (UWorld* FXWorld = GetWorld())
    {
        FVector Muzzle = OriginBase;
        if (!bVehicle && Camera)
        {
            Muzzle = Camera->GetComponentLocation() + BaseDirection * 150.0f
                     + Camera->GetRightVector() * 16.0f - FVector(0.0f, 0.0f, 14.0f);
        }
        ADemonSpriteFX::SpawnMuzzleFlash(FXWorld, Muzzle, BaseDirection);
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
            if (FVector::DistSquared(Npc->GetActorLocation(), NoiseLocation) > 3000.0f * 3000.0f)
            {
                continue;
            }
            if (DemonArchetypeIsPassive(Npc->Archetype))
            {
                if (Npc->Behavior == EDemonBehavior::Flee)
                {
                    continue;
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
    if (!GetWorld())
    {
        return true;
    }
    int32 Hits = 0;
    float TotalDamage = 0.0f;
    bool bKill = false;
    for (int32 p = 0; p < Spec.Pellets; ++p)
    {
        FRotator AimRot = BaseDirection.Rotation();
        if (Spec.SpreadDeg > 0.0f)
        {
            AimRot.Yaw += FMath::FRandRange(-1.0f, 1.0f) * Spec.SpreadDeg;
            AimRot.Pitch += FMath::FRandRange(-1.0f, 1.0f) * Spec.SpreadDeg * 0.65f;
        }
        const FVector Dir = AimRot.Vector();
        const FVector Start = OriginBase + Dir * ForwardOffset;
        const FVector End = Start + Dir * Spec.MaxRange;
        FHitResult Hit;
        FCollisionQueryParams Params(FName(TEXT("DemonShot")), true, this);
        if (IgnoreActor)
        {
            Params.AddIgnoredActor(IgnoreActor);
        }
        if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
        {
            continue;
        }
        if (p == 0)
        {
            ADemonSpriteFX::SpawnImpactSparks(GetWorld(), Hit.ImpactPoint, Hit.ImpactNormal);
        }
        if (ADemonNPC* Npc = Cast<ADemonNPC>(Hit.GetActor()))
        {
            if (!Npc->bDead)
            {
                Npc->TakeHit(Spec.Damage);
                TotalDamage += Spec.Damage;
                ++Hits;
                if (Npc->bDead)
                {
                    bKill = true;
                }
            }
        }
        else if (ADemonCar* HitCar = Cast<ADemonCar>(Hit.GetActor()))
        {
            if (HitCar != IgnoreActor)
            {
                HitCar->TakeHit(Spec.Damage);
                if (p == 0)
                {
                    DemonAudio::PlayAt(this, TEXT("SW_HitFlesh"), Hit.ImpactPoint, 0.6f, 0.7f, 4000.0f);
                    UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON car hit %s"), *HitCar->GetName());
                }
            }
        }
    }
    if (Hits > 0)
    {
        DemonAudio::Play(this, TEXT("SW_HitFlesh"), 0.7f, FMath::FRandRange(0.95f, 1.08f));
        if (ADemonGameState* GS = GetWorld()->GetGameState<ADemonGameState>())
        {
            GS->ShowHitMarker(bKill);
        }
        UE_LOG(LogTemp, Display,
               TEXT("DEMON WEAPON hit weapon=%s pellets=%d hits=%d dmg=%.0f kill=%d ammo=%d/%d vehicle=%d"),
               Spec.Name, Spec.Pellets, Hits, TotalDamage, bKill ? 1 : 0, Weapon.Ammo, Weapon.Reserve, bVehicle ? 1 : 0);
    }
    return true;
}

void ADemonCharacter::TryShoot()
{
    if (!Camera || !GetWorld())
    {
        return;
    }
    const FVector CamLoc = Camera->GetComponentLocation();
    FVector CamFwd = Camera->GetForwardVector();
    if (bInCover && !bAimingState)
    {
        // Blind fire from cover: wider cone.
        CamFwd = FMath::VRandCone(CamFwd, FMath::DegreesToRadians(6.5f));
    }
    FireCurrentWeapon(CamLoc, 120.0f, CamFwd, nullptr, false, GetActorLocation());
}

bool ADemonCharacter::ToggleCover()
{
    if (bInCover)
    {
        ExitCover();
        return false;
    }
    return TryEnterCover();
}

bool ADemonCharacter::TryEnterCover()
{
    UWorld* World = GetWorld();
    if (!World || bDown)
    {
        return false;
    }
    const FVector Origin = GetActorLocation() + FVector(0.0f, 0.0f, 40.0f);
    const FVector Fwd = GetActorForwardVector();
    const FVector Right = GetActorRightVector();
    const FVector Dirs[] = {
        Fwd, -Fwd, Right, -Right,
        (Fwd + Right).GetSafeNormal(), (Fwd - Right).GetSafeNormal(),
        (-Fwd + Right).GetSafeNormal(), (-Fwd - Right).GetSafeNormal()};
    FCollisionQueryParams Params(FName(TEXT("DemonCover")), false, this);
    float BestDist = 175.0f;
    FHitResult BestHit;
    bool bFound = false;
    for (const FVector& Dir : Dirs)
    {
        FHitResult Hit;
        if (!World->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 175.0f, ECC_Visibility, Params))
        {
            continue;
        }
        AActor* HitActor = Hit.GetActor();
        if (!HitActor || HitActor == this || HitActor->IsA(ADemonNPC::StaticClass()) ||
            HitActor->IsA(ADemonCharacter::StaticClass()))
        {
            continue;
        }
        if (FMath::Abs(Hit.ImpactNormal.Z) > 0.6f)
        {
            continue;   // floor/ceiling, not a wall
        }
        if (Hit.Distance < BestDist)
        {
            BestDist = Hit.Distance;
            BestHit = Hit;
            bFound = true;
        }
    }
    if (!bFound)
    {
        DemonAudio::Play(this, TEXT("SW_Interact"), 0.3f, 0.55f);
        UE_LOG(LogTemp, Display, TEXT("DEMON COVER: no cover nearby"));
        return false;
    }
    FVector N = BestHit.ImpactNormal;
    N.Z = 0.0f;
    if (!N.Normalize())
    {
        return false;
    }
    CoverNormal = N;
    bInCover = true;
    CoverCheckTimer = 0.25f;
    FVector Target = BestHit.ImpactPoint + N * 55.0f;
    Target.Z = GetActorLocation().Z;
    SetActorLocation(Target, false, nullptr, ETeleportType::TeleportPhysics);
    if (UCharacterMovementComponent* Move = GetCharacterMovement())
    {
        Move->StopMovementImmediately();
    }
    SetActorRotation(FRotator(0.0f, N.Rotation().Yaw, 0.0f));
    RealPose.SetIdleClip(TEXT("Crouch_Idle_Loop"));
    RealPose.StopOneShot();
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.85f);
    UE_LOG(LogTemp, Display, TEXT("DEMON COVER: enter normal=(%.2f, %.2f) dist=%.0f pos=(%.0f, %.0f)"),
           N.X, N.Y, BestDist, Target.X, Target.Y);
    return true;
}

void ADemonCharacter::ExitCover()
{
    if (!bInCover)
    {
        return;
    }
    bInCover = false;
    CoverNormal = FVector::ZeroVector;
    RealPose.SetIdleClip(TEXT("Idle_Loop"));
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.3f, 0.7f);
    UE_LOG(LogTemp, Display, TEXT("DEMON COVER: exit"));
}

bool ADemonCharacter::TryDodgeRoll(const FVector& Dir)
{
    if (DodgeCooldown > 0.0f || bDown || bInCover)
    {
        return false;
    }
    FVector Flat = Dir;
    Flat.Z = 0.0f;
    if (!Flat.Normalize())
    {
        Flat = GetActorForwardVector();
    }
    DodgeDir = Flat;
    DodgeCooldown = 1.0f;
    DodgeTimer = 0.45f;
    LaunchCharacter(Flat * 1100.0f + FVector(0.0f, 0.0f, 160.0f), true, true);
    RealPose.PlayOneShot(TEXT("Crouch_Idle_Loop"), 0.45f);
    DemonAudio::Play(this, TEXT("SW_Punch"), 0.45f, 1.35f);
    UE_LOG(LogTemp, Display, TEXT("DEMON COVER: dodge_roll dir=(%.2f, %.2f)"), Flat.X, Flat.Y);
    return true;
}

bool ADemonCharacter::TryVehicleShoot(const FVector& MuzzleLocation, const FVector& AimDirection, AActor* IgnoreActor)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return false;
    }
    FVector AimFlat(AimDirection.X, AimDirection.Y, 0.0f);
    if (!AimFlat.Normalize())
    {
        return false;
    }
    // Soft auto-aim: pick the hostile closest to the camera's forward cone
    // (55 degrees, 50 m) with clear line of sight from the car window.
    ADemonNPC* Best = nullptr;
    float BestScore = 1.0e9f;
    float BestAngleDeg = 0.0f;
    float BestDist = 0.0f;
    for (TActorIterator<ADemonNPC> It(World); It; ++It)
    {
        ADemonNPC* Npc = *It;
        if (!Npc || Npc->bDead || !DemonArchetypeIsHostile(Npc->Archetype))
        {
            continue;
        }
        const FVector TargetPoint = Npc->GetActorLocation() + FVector(0.0f, 0.0f, 45.0f);
        const FVector To = TargetPoint - MuzzleLocation;
        const float Dist = To.Size();
        if (Dist < 60.0f || Dist > 5000.0f)
        {
            continue;
        }
        FVector ToFlat(To.X, To.Y, 0.0f);
        if (!ToFlat.Normalize())
        {
            continue;
        }
        const float Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(AimFlat, ToFlat), -1.0f, 1.0f));
        const float AngleDeg = FMath::RadiansToDegrees(Angle);
        if (AngleDeg > 55.0f)
        {
            continue;
        }
        FHitResult LOSHit;
        FCollisionQueryParams Params(FName(TEXT("DemonDriveByLOS")), true, this);
        if (IgnoreActor)
        {
            Params.AddIgnoredActor(IgnoreActor);
        }
        if (World->LineTraceSingleByChannel(LOSHit, MuzzleLocation, TargetPoint, ECC_Visibility, Params) &&
            LOSHit.GetActor() != Npc)
        {
            continue;
        }
        const float Score = Angle * 4500.0f + Dist * 0.4f;
        if (Score < BestScore)
        {
            BestScore = Score;
            Best = Npc;
            BestAngleDeg = AngleDeg;
            BestDist = Dist;
        }
    }
    FVector ShotDir = AimFlat;
    if (Best)
    {
        ShotDir = (Best->GetActorLocation() + FVector(0.0f, 0.0f, 45.0f) - MuzzleLocation).GetSafeNormal();
        if (LastDriveByTarget.Get() != Best)
        {
            LastDriveByTarget = Best;
            UE_LOG(LogTemp, Display, TEXT("DEMON DRIVEBY auto-aim target=%s archetype=%s angle=%.0f dist=%.0f"),
                   *Best->GetName(), *Best->Archetype, BestAngleDeg, BestDist);
        }
    }
    else
    {
        LastDriveByTarget = nullptr;
    }
    return FireCurrentWeapon(MuzzleLocation, 0.0f, ShotDir, IgnoreActor, true, MuzzleLocation);
}

void ADemonCharacter::VehicleSwitchWeapon(int32 NewIndex)
{
    SwitchWeapon(NewIndex);
}

void ADemonCharacter::VehicleCycleWeapon()
{
    CycleWeapon();
}

void ADemonCharacter::TakeHit(float Damage)
{
    if (Health <= 0.0f || bDown || DodgeTimer > 0.0f)
    {
        return;
    }
    if (bInCover)
    {
        Damage *= 0.55f;   // wall cover absorbs 45% of incoming damage
    }
    const float BeforeTotal = Health + Armor;
    const ADemonGameState* DiffGS = GetWorld() ? GetWorld()->GetGameState<ADemonGameState>() : nullptr;
    const float DiffScale = DemonDifficultyDamageScale(DiffGS ? DiffGS->Campaign.Difficulty : 1);
    ApplyDemonDamage(Health, Armor, Damage * DiffScale);
    TimeSinceDamage = 0.0f;
    if (Health + Armor < BeforeTotal - 0.01f)
    {
        DemonAudio::Play(this, TEXT("SW_HitFlesh"), 0.55f, FMath::FRandRange(0.85f, 0.95f));
        if (UWorld* HurtWorld = GetWorld())
        {
            if (ADemonGameState* HurtGS = HurtWorld->GetGameState<ADemonGameState>())
            {
                HurtGS->HurtFlashTimer = FMath::Min(1.0f, HurtGS->HurtFlashTimer + 0.6f);
            }
        }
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

void ADemonCharacter::ApplyWeaponVisual()
{
    if (!PistolMesh)
    {
        return;
    }
    const FDemonWeaponSpec Spec = GetDemonWeaponSpec(WeaponIndex);
    const FString MatPath = FString::Printf(TEXT("/Game/Materials/%s.%s"), Spec.MaterialName, Spec.MaterialName);
    if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, *MatPath))
    {
        PistolMesh->SetMaterial(0, Mat);
    }
    // Bones on the imported rigs carry a 100x scale (m -> cm); set the prop's
    // world scale explicitly so every weapon stays hand-sized.
    PistolMesh->SetWorldScale3D(FVector(Spec.VisualScaleX, Spec.VisualScaleY, Spec.VisualScaleZ));
}

void ADemonCharacter::SwitchWeapon(int32 NewIndex)
{
    if (bDown || NewIndex == WeaponIndex || NewIndex < 0 || NewIndex >= DemonWeaponCount())
    {
        return;
    }
    if (!OwnsWeapon(NewIndex))
    {
        UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON locked index=%d owned_mask=%d (buy it at the Black Market)"),
               NewIndex, OwnedWeaponMask);
        return;
    }
    WeaponSlots[WeaponIndex] = Weapon;
    WeaponIndex = NewIndex;
    Weapon = WeaponSlots[NewIndex];
    ApplyWeaponVisual();
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.6f, WeaponIndex == 1 ? 1.15f : 0.9f);
    RealPose.PlayOneShot(TEXT("Pistol_Reload"), 0.55f);
    UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON switch=%s index=%d ammo=%d/%d"),
           *GetWeaponName(), WeaponIndex, Weapon.Ammo, Weapon.Reserve);
}

void ADemonCharacter::CycleWeapon()
{
    if (bDown)
    {
        return;
    }
    for (int32 Step = 1; Step <= DemonWeaponCount(); ++Step)
    {
        const int32 Next = (WeaponIndex + Step) % DemonWeaponCount();
        if (OwnsWeapon(Next))
        {
            SwitchWeapon(Next);
            return;
        }
    }
}

bool ADemonCharacter::GrantWeapon(int32 Index)
{
    if (Index < 0 || Index >= DemonWeaponCount() || OwnsWeapon(Index))
    {
        return false;
    }
    const FDemonWeaponSpec Spec = GetDemonWeaponSpec(Index);
    OwnedWeaponMask |= (1 << Index);
    InitDemonWeaponState(WeaponSlots[Index], Spec);
    if (!bDown)
    {
        WeaponSlots[WeaponIndex] = Weapon;
        WeaponIndex = Index;
        Weapon = WeaponSlots[Index];
        ApplyWeaponVisual();
        RealPose.PlayOneShot(TEXT("Pistol_Reload"), 0.55f);
    }
    DemonAudio::Play(this, TEXT("SW_Pickup"), 0.7f, 0.95f);
    UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON unlocked=%s index=%d ammo=%d/%d owned_mask=%d"),
           Spec.Name, Index, WeaponSlots[Index].Ammo, WeaponSlots[Index].Reserve, OwnedWeaponMask);
    return true;
}

int32 ADemonCharacter::RefillAllAmmo()
{
    WeaponSlots[WeaponIndex] = Weapon;
    int32 Added = 0;
    for (int32 i = 0; i < DemonWeaponCount(); ++i)
    {
        if (!OwnsWeapon(i))
        {
            continue;
        }
        const FDemonWeaponSpec Spec = GetDemonWeaponSpec(i);
        Added += FMath::Max(0, Spec.MagSize - WeaponSlots[i].Ammo);
        Added += FMath::Max(0, Spec.MaxReserve - WeaponSlots[i].Reserve);
        WeaponSlots[i].Ammo = Spec.MagSize;
        WeaponSlots[i].Reserve = Spec.MaxReserve;
        WeaponSlots[i].bReloading = false;
        WeaponSlots[i].ReloadTimer = 0.0f;
        WeaponSlots[i].Cooldown = 0.0f;
    }
    Grenades = MaxGrenades;
    Weapon = WeaponSlots[WeaponIndex];
    UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON ammo_refill added=%d (pistol %d/%d smg %d/%d shotgun %d/%d rifle %d/%d)"),
           Added, WeaponSlots[0].Ammo, WeaponSlots[0].Reserve, WeaponSlots[1].Ammo, WeaponSlots[1].Reserve,
           WeaponSlots[2].Ammo, WeaponSlots[2].Reserve, WeaponSlots[3].Ammo, WeaponSlots[3].Reserve);
    return Added;
}

bool ADemonCharacter::IsAmmoFull() const
{
    if (Grenades < MaxGrenades)
    {
        return false;
    }
    for (int32 i = 0; i < DemonWeaponCount(); ++i)
    {
        if (!OwnsWeapon(i))
        {
            continue;
        }
        const FDemonWeaponSpec Spec = GetDemonWeaponSpec(i);
        if (GetSlotAmmo(i) < Spec.MagSize || GetSlotReserve(i) < Spec.MaxReserve)
        {
            return false;
        }
    }
    return true;
}

void ADemonCharacter::RefillHealth()
{
    Health = MaxHealth;
    TimeSinceDamage = 0.0f;
    UE_LOG(LogTemp, Display, TEXT("DEMON VITALS health refilled=%.0f/%.0f"), Health, MaxHealth);
}

void ADemonCharacter::RefillArmor()
{
    Armor = MaxArmor;
    UE_LOG(LogTemp, Display, TEXT("DEMON VITALS armor refilled=%.0f/%.0f"), Armor, MaxArmor);
}

void ADemonCharacter::ApplyVitalLevel(int32 Level, bool bFillVitals)
{
    VitalLevel = FMath::Clamp(Level, 0, DemonShop::MaxVitalLevel);
    MaxHealth = (float)DemonShop::MaxHealthForLevel(VitalLevel);
    MaxArmor = (float)DemonShop::MaxArmorForLevel(VitalLevel);
    Health = FMath::Clamp(Health, 0.0f, MaxHealth);
    Armor = FMath::Clamp(Armor, 0.0f, MaxArmor);
    if (bFillVitals)
    {
        Health = MaxHealth;
        Armor = MaxArmor;
        TimeSinceDamage = 0.0f;
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON VITALS level=%d max_health=%.0f max_armor=%.0f health=%.0f armor=%.0f"),
           VitalLevel, MaxHealth, MaxArmor, Health, Armor);
}

void ADemonCharacter::ApplyProgression(const FDemonCampaign& C)
{
    OwnedWeaponMask = (C.OwnedWeaponMask | 1) & 0xF;
    for (int32 i = 0; i < DemonWeaponCount(); ++i)
    {
        const FDemonWeaponSpec Spec = GetDemonWeaponSpec(i);
        InitDemonWeaponState(WeaponSlots[i], Spec);
        if (OwnsWeapon(i))
        {
            if (C.WeaponAmmo.IsValidIndex(i)) { WeaponSlots[i].Ammo = FMath::Clamp(C.WeaponAmmo[i], 0, Spec.MagSize); }
            if (C.WeaponReserve.IsValidIndex(i)) { WeaponSlots[i].Reserve = FMath::Clamp(C.WeaponReserve[i], 0, Spec.MaxReserve); }
        }
        else
        {
            WeaponSlots[i].Ammo = 0;
            WeaponSlots[i].Reserve = 0;
        }
    }
    WeaponIndex = FMath::Clamp(C.EquippedWeapon, 0, DemonWeaponCount() - 1);
    if (!OwnsWeapon(WeaponIndex))
    {
        WeaponIndex = 0;
    }
    Weapon = WeaponSlots[WeaponIndex];
    VitalLevel = FMath::Clamp(C.VitalLevel, 0, DemonShop::MaxVitalLevel);
    MaxHealth = (float)DemonShop::MaxHealthForLevel(VitalLevel);
    MaxArmor = (float)DemonShop::MaxArmorForLevel(VitalLevel);
    Health = MaxHealth;
    Armor = FMath::Clamp(C.SavedArmor, 0.0f, MaxArmor);
    TimeSinceDamage = 0.0f;
    ApplyWeaponVisual();
    UE_LOG(LogTemp, Display,
           TEXT("DEMON PROGRESSION applied: owned_mask=%d weapon=%s ammo=%d/%d health=%.0f/%.0f armor=%.0f/%.0f vital=%d"),
           OwnedWeaponMask, *GetWeaponName(), Weapon.Ammo, Weapon.Reserve, Health, MaxHealth, Armor, MaxArmor, VitalLevel);
}

void ADemonCharacter::CaptureProgression(FDemonCampaign& C)
{
    WeaponSlots[WeaponIndex] = Weapon;
    C.OwnedWeaponMask = (OwnedWeaponMask | 1) & 0xF;
    C.EquippedWeapon = WeaponIndex;
    C.WeaponAmmo.SetNum(DemonWeaponCount());
    C.WeaponReserve.SetNum(DemonWeaponCount());
    for (int32 i = 0; i < DemonWeaponCount(); ++i)
    {
        C.WeaponAmmo[i] = OwnsWeapon(i) ? WeaponSlots[i].Ammo : 0;
        C.WeaponReserve[i] = OwnsWeapon(i) ? WeaponSlots[i].Reserve : 0;
    }
    C.VitalLevel = VitalLevel;
    C.SavedArmor = FMath::Clamp(Armor, 0.0f, MaxArmor);
}

void ADemonCharacter::AddAmmoFromKill(int32 ChapterId)
{
    WeaponSlots[WeaponIndex] = Weapon;   // keep the active slot's live state
    int32 Added = 0;
    for (int32 i = 0; i < DemonWeaponCount(); ++i)
    {
        if (!OwnsWeapon(i))
        {
            continue;
        }
        const FDemonWeaponSpec Spec = GetDemonWeaponSpec(i);
        int32 Amount = 2;
        if (i == 0) { Amount = 4; }
        else if (i == 1) { Amount = 8; }
        else if (i == 2) { Amount = 2; }
        else if (i == 3) { Amount = 1; }
        Amount += ChapterId / 2;
        Added += DemonWeaponAddAmmo(WeaponSlots[i], Spec, Amount);
    }
    Grenades = FMath::Min(MaxGrenades, Grenades + 1);
    Weapon = WeaponSlots[WeaponIndex];
    UE_LOG(LogTemp, Display, TEXT("DEMON WEAPON resupply +%d rounds (pistol %d smg %d shotgun %d rifle %d grenades %d)"),
           Added, WeaponSlots[0].Reserve, WeaponSlots[1].Reserve, WeaponSlots[2].Reserve, WeaponSlots[3].Reserve, Grenades);
}

void ADemonCharacter::Respawn()
{
    if (bInCover)
    {
        ExitCover();
    }
    DodgeTimer = 0.0f;
    DodgeCooldown = 0.0f;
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
    Health = MaxHealth;
    float RespawnArmor = 50.0f;
    if (UWorld* RWorld = GetWorld())
    {
        if (ADemonGameState* RGS = RWorld->GetGameState<ADemonGameState>())
        {
            if (RGS->Campaign.OwnedProperties.Contains(0))
            {
                RespawnArmor = 75.0f;   // Neon Loft safehouse perk
            }
        }
    }
    Armor = FMath::Min(MaxArmor, RespawnArmor);
    Grenades = MaxGrenades;
    TimeSinceDamage = 0.0f;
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
    if (bInCover)
    {
        ExitCover();
    }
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

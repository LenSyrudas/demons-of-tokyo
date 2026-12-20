#include "DemonCar.h"
#include "DemonAudio.h"
#include "DemonEffects.h"
#include "DemonCharacter.h"
#include "DemonGameState.h"
#include "DemonInput.h"
#include "Components/AudioComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "DemonNPC.h"
#include "UObject/ConstructorHelpers.h"

ADemonCar::ADemonCar()
{
    PrimaryActorTick.bCanEverTick = true;

    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
    RootComponent = Body;

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (CubeMesh.Succeeded())
    {
        Body->SetStaticMesh(CubeMesh.Object);
    }
    Body->SetRelativeScale3D(FVector(4.4f, 1.8f, 1.1f));
    // Physics rigid body: dynamic, collides with the world (building convex
    // hulls + the collision floor) as well as pawns and other cars.
    Body->SetCollisionProfileName(TEXT("PhysicsActor"));
    Body->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
    Body->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
    Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Body->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
    Body->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Block);

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(RootComponent);
    Camera->SetRelativeLocation(FVector(-900.0f, 0.0f, 450.0f));
    Camera->SetRelativeRotation(FRotator(-15.0f, 0.0f, 0.0f));
    Camera->bUsePawnControlRotation = false;
}

void ADemonCar::BeginPlay()
{
    Super::BeginPlay();
    const FVector Loc = GetActorLocation();
    State.Pos = FVector2D(Loc.X, Loc.Y);
    State.YawDeg = GetActorRotation().Yaw;

    if (Body)
    {
        // Imported car meshes have their origin at the ground (wheels at z=0).
        RestHeightCm = 8.0f;
        EnablePhysics();
        bPhysicsReady = true;
    }
}

void ADemonCar::EnablePhysics()
{
    if (!Body)
    {
        return;
    }
    // NOTE: SetSimulatePhysics must be re-applied after SetStaticMesh (swapping
    // the mesh recreates the physics state and drops the simulation flag).
    Body->SetSimulatePhysics(true);
    Body->SetEnableGravity(true);
    Body->SetMassOverrideInKg(NAME_None, 1200.0f, true);
    Body->SetLinearDamping(0.0f);
    Body->SetAngularDamping(1.0f);
    Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
    Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
}

void ADemonCar::SetBodyMesh(UStaticMesh* Mesh)
{
    if (Mesh && Body)
    {
        Body->SetStaticMesh(Mesh);
        Body->SetRelativeScale3D(FVector(1.0f, 1.0f, 1.0f));
        if (bPhysicsReady)
        {
            RestHeightCm = 8.0f;
            EnablePhysics();
        }
    }
}

bool ADemonCar::EnterVehicle(ADemonCharacter* InDriver)
{
    if (!InDriver || bExploded)
    {
        return false;
    }
    Driver = InDriver;
    ToggleCooldown = 0.5f;
    // GTA-style carjacking: an ambient traffic car or police unit becomes a
    // normal player car (no auto-drive loop, full physics collisions back).
    const bool bWasTraffic = bTrafficLoop;
    bTrafficLoop = false;
    bPoliceChase = false;
    AutoDriveTime = 0.0f;
    if (bWasTraffic)
    {
        UE_LOG(LogTemp, Display, TEXT("DEMON PLAYER carjacked traffic car %s"), *GetName());
    }
    if (Body)
    {
        Body->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
        Body->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Block);
    }
    // The character disappears into the car until they step back out.
    InDriver->SetActorHiddenInGame(true);
    InDriver->SetActorEnableCollision(false);
    const FVector Loc = GetActorLocation();
    State.Pos = FVector2D(Loc.X, Loc.Y);
    State.YawDeg = GetActorRotation().Yaw;
    OrbitYaw = 0.0f;
    OrbitPitch = 0.0f;
    LookIdleTimer = 0.0f;
    return true;
}

void ADemonCar::ConfigureTraffic(const FVector& Home, float YawDeg, float SpanCm)
{
    bTrafficLoop = true;
    TrafficHome = Home;
    TrafficYawDeg = YawDeg;
    TrafficSpanCm = SpanCm;
    State.YawDeg = YawDeg;
    State.Speed = 900.0f;
    State.Pos = FVector2D(Home.X, Home.Y);
    SetActorRotation(FRotator(0.0f, YawDeg, 0.0f));
    SetAutoDrive(1.0e9f);
    if (Body)
    {
        // Ambient cars sail through each other (and other physics bodies) so
        // looping traffic never piles up; they still block pawns.
        Body->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
        Body->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Ignore);
    }
}

void ADemonCar::ConfigurePoliceChase(AActor* Target)
{
    bTrafficLoop = false;
    bPoliceChase = true;
    ChaseTarget = Target;
    AutoDriveTime = 0.0f;
    State.Speed = 0.0f;
    OrbitYaw = 0.0f;
    OrbitPitch = 0.0f;
    LookIdleTimer = 0.0f;
    if (Body)
    {
        Body->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
        Body->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Block);
    }
}

bool ADemonCar::FireDriveBy()
{
    if (!Driver || !GetWorld() || bWrecked || bExploded)
    {
        return false;
    }
    const FVector Loc = GetActorLocation();
    const FVector Fwd = GetActorForwardVector();
    const FVector Right = GetActorRightVector();
    // Driver-side window just outside the body, chest height.
    const FVector Muzzle = Loc - Right * 88.0f + Fwd * 24.0f + FVector(0.0f, 0.0f, 62.0f);
    const FVector AimDir = Camera ? Camera->GetForwardVector() : Fwd;
    return Driver->TryVehicleShoot(Muzzle, AimDir, this);
}

void ADemonCar::ApplyPaintMaterial(int32 PaintIndex)
{
    if (!Body || PaintIndex == AppliedPaint)
    {
        return;
    }
    static const TCHAR* PaintPaths[] = {
        TEXT("/Game/Materials/M_BodyRed.M_BodyRed"),
        TEXT("/Game/Materials/M_BodyBlue.M_BodyBlue"),
        TEXT("/Game/Materials/M_AccentYellow.M_AccentYellow"),
        TEXT("/Game/Materials/M_BodyWhite.M_BodyWhite"),
        TEXT("/Game/Materials/M_AccentGreen.M_AccentGreen")};
    const int32 Idx = FMath::Clamp(PaintIndex, 0, 4);
    if (UMaterialInterface* PaintMat = LoadObject<UMaterialInterface>(nullptr, PaintPaths[Idx]))
    {
        int32 Changed = 0;
        for (int32 i = 0; i < Body->GetNumMaterials(); ++i)
        {
            const UMaterialInterface* Cur = Body->GetMaterial(i);
            const FString Name = Cur ? Cur->GetName() : FString();
            if (Name.Contains(TEXT("Body")))
            {
                Body->SetMaterial(i, PaintMat);
                ++Changed;
            }
        }
        AppliedPaint = Idx;
        UE_LOG(LogTemp, Display, TEXT("DEMON CAR paint: %s index=%d name=%s slots=%d"),
               *GetName(), Idx, DemonShop::PaintName(Idx), Changed);
    }
}

void ADemonCar::ApplyVehicleTuning(int32 EngineLevel, int32 HandlingLevel, int32 ArmorLevel, int32 PaintIndex, bool bRepair)
{
    EngineTuneLevel = FMath::Clamp(EngineLevel, 0, DemonShop::MaxVehicleLevel);
    HandlingTuneLevel = FMath::Clamp(HandlingLevel, 0, DemonShop::MaxVehicleLevel);
    ArmorTuneLevel = FMath::Clamp(ArmorLevel, 0, DemonShop::MaxVehicleLevel);
    State.MaxSpeedScale = 1.0f + 0.12f * EngineTuneLevel;
    State.AccelScale = 1.0f + 0.20f * EngineTuneLevel;
    State.SteerScale = 1.0f + 0.10f * HandlingTuneLevel;
    MaxHealth = 100.0f + 60.0f * ArmorTuneLevel;
    if (bRepair || !bTuningApplied || Health <= 0.0f)
    {
        Health = MaxHealth;
        bWrecked = false;
    }
    else
    {
        Health = FMath::Min(Health, MaxHealth);
    }
    bTuningApplied = true;
    ApplyPaintMaterial(PaintIndex);
    UE_LOG(LogTemp, Display, TEXT("DEMON CAR tuning: %s engine=%d handling=%d armor=%d paint=%d maxhp=%.0f health=%.0f"),
           *GetName(), EngineTuneLevel, HandlingTuneLevel, ArmorTuneLevel, FMath::Clamp(PaintIndex, 0, 4),
           MaxHealth, Health);
}

void ADemonCar::ConfigureRacePath(const TArray<FVector2D>& Points, float SpeedCm)
{
    RacePoints = Points;
    RaceIndex = 0;
    RaceSpeed = FMath::Max(400.0f, SpeedCm);
    bRaceMode = RacePoints.Num() > 0;
    bRaceFinished = false;
    bTrafficLoop = false;
    bPoliceChase = false;
    State.MaxSpeedScale = 1.15f;
    State.AccelScale = 1.25f;
    State.SteerScale = 1.1f;
}

void ADemonCar::TakeHit(float Damage)
{
    if (bWrecked || bExploded)
    {
        return;
    }
    Health -= Damage / (1.0f + 0.15f * ArmorTuneLevel);
    if (Health > 0.0f)
    {
        UE_LOG(LogTemp, Display, TEXT("DEMON CAR damaged: %s health=%.0f"), *GetName(), Health);
        return;
    }
    Health = 0.0f;
    if (Driver)
    {
        // Car the player is driving: it becomes a dead wreck that still rolls
        // to a stop and hurts the driver, but does not blow the player up.
        bWrecked = true;
        bTrafficLoop = false;
        bPoliceChase = false;
        AutoDriveTime = 0.0f;
        State.Speed = 0.0f;
        Driver->TakeHit(45.0f);
        DemonAudio::PlayAt(this, TEXT("SW_HitFlesh"), GetActorLocation(), 0.8f, 0.6f, 5000.0f);
        ADemonSpriteFX::SpawnWreckSmoke(GetWorld(), GetActorLocation());
        UE_LOG(LogTemp, Display, TEXT("DEMON CAR wrecked: %s"), *GetName());
        return;
    }
    bExploded = true;
    const FVector EL = GetActorLocation();
    DemonAudio::PlayAt(this, TEXT("SW_Explosion"), EL, 1.0f, 1.0f, 20000.0f);
    ADemonSpriteFX::SpawnExplosion(GetWorld(), EL, 1.0f);
    UE_LOG(LogTemp, Display, TEXT("DEMON CAR exploded: %s at (%.0f, %.0f)"), *GetName(), EL.X, EL.Y);
    if (UWorld* W = GetWorld())
    {
        int32 HitChars = 0;
        int32 HitNpcs = 0;
        for (TActorIterator<ADemonCharacter> It(W); It; ++It)
        {
            ADemonCharacter* Ch = *It;
            if (Ch && FVector::Dist2D(Ch->GetActorLocation(), EL) < 700.0f)
            {
                Ch->TakeHit(60.0f);
                ++HitChars;
            }
        }
        for (TActorIterator<ADemonNPC> It(W); It; ++It)
        {
            ADemonNPC* Npc = *It;
            if (Npc && !Npc->bDead && FVector::Dist2D(Npc->GetActorLocation(), EL) < 700.0f)
            {
                Npc->TakeHit(150.0f);
                ++HitNpcs;
            }
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON CAR explosion radius=700 hit_player=%d hit_npcs=%d"), HitChars, HitNpcs);
    }
    // Hide rather than Destroy: zone streaming keeps raw actor pointers.
    if (EngineAudio) { EngineAudio->Stop(); bEngineAudioOn = false; }
    if (SirenAudio) { SirenAudio->Stop(); bSirenAudioOn = false; }
    if (RadioAudio) { RadioAudio->Stop(); bRadioAudioOn = false; }
    SetActorHiddenInGame(true);
    SetActorEnableCollision(false);
    SetActorTickEnabled(false);
}

void ADemonCar::UpdateAudio()
{
    const bool bActive = (Driver != nullptr) || bTrafficLoop || bPoliceChase;
    if (!EngineAudio && bActive && !bExploded)
    {
        EngineAudio = DemonAudio::CreateLoop(this, GetRootComponent(), TEXT("SW_CarEngine"), 0.3f, 4500.0f);
        SirenAudio = DemonAudio::CreateLoop(this, GetRootComponent(), TEXT("SW_Siren"), 0.95f, 9000.0f);
        // Two radio stations alternate between cars for variety.
        const TCHAR* RadioTrack = (GetUniqueID() & 1) ? TEXT("SW_Radio2") : TEXT("SW_Radio");
        RadioAudio = DemonAudio::CreateLoop(this, GetRootComponent(), RadioTrack, 0.22f, 900.0f);
    }
    const bool bEngineWant = bActive && !bWrecked && !bExploded;
    if (EngineAudio)
    {
        if (bEngineWant && !bEngineAudioOn)
        {
            EngineAudio->Play();
            bEngineAudioOn = true;
            UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO loop_start=engine car=%s"), *GetName());
        }
        else if (!bEngineWant && bEngineAudioOn)
        {
            EngineAudio->Stop();
            bEngineAudioOn = false;
        }
        if (bEngineAudioOn)
        {
            const float Norm = FMath::Clamp(FMath::Abs(State.Speed) / 2600.0f, 0.0f, 1.0f);
            EngineAudio->SetPitchMultiplier(0.7f + Norm * 1.25f);
            EngineAudio->SetVolumeMultiplier((Driver ? 0.5f : 0.26f) * DemonAudio::GetSfxVolume());
        }
    }
    if (SirenAudio)
    {
        const bool bSirenWant = bPoliceChase && !bWrecked && !bExploded;
        if (bSirenWant && !bSirenAudioOn)
        {
            SirenAudio->Play();
            bSirenAudioOn = true;
            UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO loop_start=siren car=%s"), *GetName());
        }
        else if (!bSirenWant && bSirenAudioOn)
        {
            SirenAudio->Stop();
            bSirenAudioOn = false;
        }
        if (bSirenAudioOn)
        {
            SirenAudio->SetVolumeMultiplier(0.95f * DemonAudio::GetSfxVolume());
        }
    }
    if (RadioAudio)
    {
        if (Driver && !bRadioAudioOn)
        {
            RadioAudio->Play();
            bRadioAudioOn = true;
            UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO loop_start=radio car=%s"), *GetName());
        }
        else if (!Driver && bRadioAudioOn)
        {
            RadioAudio->Stop();
            bRadioAudioOn = false;
        }
        if (bRadioAudioOn)
        {
            RadioAudio->SetVolumeMultiplier(0.22f * DemonAudio::GetMusicVolume());
        }
    }
}

void ADemonCar::UpdateHeadlights()
{
    const bool bWant = Driver && !bWrecked && !bExploded;
    if (bWant && !HeadlightLeft && Body)
    {
        auto MakeHeadlight = [this](const FVector& Loc, const TCHAR* Name) -> USpotLightComponent*
        {
            USpotLightComponent* L = NewObject<USpotLightComponent>(this, Name);
            if (!L)
            {
                return nullptr;
            }
            L->SetupAttachment(Body);
            L->RegisterComponent();
            L->SetRelativeLocation(Loc);
            L->SetRelativeRotation(FRotator(-6.0f, 0.0f, 0.0f));
            L->SetIntensity(5200.0f);
            L->SetAttenuationRadius(3400.0f);
            L->SetInnerConeAngle(17.0f);
            L->SetOuterConeAngle(36.0f);
            L->SetLightColor(FLinearColor(1.0f, 0.88f, 0.68f));
            L->SetCastShadows(false);
            L->SetVolumetricScatteringIntensity(1.6f);
            L->SetVisibility(false);
            return L;
        };
        HeadlightLeft = MakeHeadlight(FVector(215.0f, -62.0f, 56.0f), TEXT("HeadlightL"));
        HeadlightRight = MakeHeadlight(FVector(215.0f, 62.0f, 56.0f), TEXT("HeadlightR"));
    }
    if (bWant != bHeadlightsOn)
    {
        bHeadlightsOn = bWant;
        if (HeadlightLeft) { HeadlightLeft->SetVisibility(bWant); }
        if (HeadlightRight) { HeadlightRight->SetVisibility(bWant); }
    }
}

void ADemonCar::ApplyPhysicsDrive(float Throttle, float Steer, float Brake, float Handbrake, float Dt)
{
    if (!Body || Dt <= 0.0f)
    {
        return;
    }
    // Chaos puts resting bodies to sleep and direct FBodyInstance::AddForce does
    // not wake them; wake every frame so the drive/suspension forces apply.
    Body->WakeRigidBody();
    const FVector Vel = Body->GetPhysicsLinearVelocity();
    const FVector Loc = GetActorLocation();
    const float YawRad = FMath::DegreesToRadians(GetActorRotation().Yaw);
    const FVector2D Fwd(FMath::Cos(YawRad), FMath::Sin(YawRad));
    const FVector2D Right(-Fwd.Y, Fwd.X);
    const FVector2D V2(Vel.X, Vel.Y);
    const float FwdSpeed = FVector2D::DotProduct(V2, Fwd);
    const float Mass = FMath::Max(1.0f, Body->GetMass());

    // Target forward speed comes from the verified vehicle model; lateral
    // velocity is damped by grip (handbrake lets the rear slide -> drift).
    const float TargetFwd = (Driver || AutoDriveTime > 0.0f || bPoliceChase || bTrafficLoop) ? State.Speed : 0.0f;
    const float Grip = Handbrake > 0.0f ? 0.06f
                      : (FMath::Abs(FwdSpeed) > 1500.0f ? 0.45f : 0.85f);
    const FVector2D Gripped = DemonGripVelocity(V2, YawRad, Grip);
    const float GrippedFwd = FVector2D::DotProduct(Gripped, Fwd);
    const FVector2D VelocityAfterGrip = Gripped + Fwd * (TargetFwd - GrippedFwd);

    FVector2D Delta = VelocityAfterGrip - V2;
    const float MaxAcc = 6000.0f;   // cm/s^2
    if (Delta.Size() > MaxAcc * Dt)
    {
        Delta = Delta.GetSafeNormal() * (MaxAcc * Dt);
    }
    FVector Force(Delta.X * Mass / Dt, Delta.Y * Mass / Dt, 0.0f);

    // Suspension spring keeps the body at ride height above the ground it is
    // actually over (plaza paving is 12-15 cm higher than the road, and the old
    // fixed z=8 target made cars press into it and slide sideways).
    float SurfaceZ = 0.0f;
    if (UWorld* CarWorld = GetWorld())
    {
        FHitResult GroundHit;
        FCollisionQueryParams GroundParams(FName(TEXT("DemonCarGround")), false, this);
        if (CarWorld->LineTraceSingleByChannel(GroundHit, Loc + FVector(0.0f, 0.0f, 120.0f),
                                               Loc - FVector(0.0f, 0.0f, 320.0f), ECC_WorldStatic, GroundParams))
        {
            SurfaceZ = GroundHit.Location.Z;
            if (GetName() == TEXT("DemonCar_0") && !bLoggedGroundHit)
            {
                bLoggedGroundHit = true;
                UE_LOG(LogTemp, Display, TEXT("DEMON CAR ground hit: actor=%s z=%.0f surface=%.0f"),
                       GroundHit.GetActor() ? *GroundHit.GetActor()->GetName() : TEXT("none"),
                       GroundHit.Location.Z, SurfaceZ);
            }
        }
    }
    const float RideTargetZ = SurfaceZ + RestHeightCm;
    const float Pen = RideTargetZ - Loc.Z;
    Force.Z = Mass * (980.0f + Pen * 22.0f - Vel.Z * 7.0f);

    // Chaos accumulates external forces until cleared, so clear then apply
    // exactly this frame's force (otherwise the drive/suspension force grows
    // every tick and the body is launched out of the world).
    if (FBodyInstance* BI = Body->GetBodyInstance())
    {
        BI->ClearForces();
        BI->ClearTorques();
        BI->AddForce(Force, true, false);
    }

    // World-bounds safety (the collision floor catches the body from below).
    const float Limit = DemonWorld::HalfMapCm - 500.0f;
    if (FMath::Abs(Loc.X) > Limit || FMath::Abs(Loc.Y) > Limit)
    {
        const float NewX = FMath::Clamp(Loc.X, -Limit, Limit);
        const float NewY = FMath::Clamp(Loc.Y, -Limit, Limit);
        SetActorLocation(FVector(NewX, NewY, Loc.Z));
        FVector V = Vel;
        if (Loc.X > Limit || Loc.X < -Limit) { V.X = 0.0f; }
        if (Loc.Y > Limit || Loc.Y < -Limit) { V.Y = 0.0f; }
        Body->SetPhysicsLinearVelocity(V);
    }
}

void ADemonCar::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Body || !bPhysicsReady)
    {
        return;
    }
    if (!Body->IsSimulatingPhysics())
    {
        EnablePhysics();
    }
    if (!bFirstTickLogged)
    {
        bFirstTickLogged = true;
        UE_LOG(LogTemp, Display, TEXT("DEMON CAR ready: %s z=%.0f simulating=%d mass=%.0f rest=%.0f"),
               *GetName(), GetActorLocation().Z, Body->IsSimulatingPhysics() ? 1 : 0,
               Body->GetMass(), RestHeightCm);
    }
    SettleTimer += DeltaSeconds;
    if (!bLoggedSettle && SettleTimer > 2.5f)
    {
        bLoggedSettle = true;
        {
            const FVector SL = GetActorLocation();
            const FVector SV = Body->GetPhysicsLinearVelocity();
            UE_LOG(LogTemp, Display, TEXT("DEMON CAR settle: %s pos=(%.0f, %.0f, %.0f) vel=(%.0f, %.0f, %.0f) traffic=%d cop=%d"),
                   *GetName(), SL.X, SL.Y, SL.Z, SV.X, SV.Y, SV.Z, bTrafficLoop ? 1 : 0, bPoliceChase ? 1 : 0);
        }
    }

    UpdateAudio();
    UpdateHeadlights();
    // Wet-road tyre spray behind a moving player car in rain.
    TireSprayTimer = FMath::Max(0.0f, TireSprayTimer - DeltaSeconds);
    if (Driver && !bWrecked && !bExploded && TireSprayTimer <= 0.0f && FMath::Abs(State.Speed) > 550.0f)
    {
        const ADemonGameState* WGS = GetWorld() ? GetWorld()->GetGameState<ADemonGameState>() : nullptr;
        if (WGS && WGS->Campaign.WeatherMode == 1)
        {
            TireSprayTimer = 0.045f;
            const FVector Loc = GetActorLocation();
            const FVector Fwd = GetActorForwardVector();
            const FVector Right = GetActorRightVector();
            const FVector Vel = Body ? Body->GetPhysicsLinearVelocity() : Fwd * State.Speed;
            const FVector Rear = Loc - Fwd * 165.0f + FVector(0.0f, 0.0f, 8.0f);
            ADemonSpriteFX::SpawnRainSpray(GetWorld(), Rear - Right * 72.0f, Vel);
            ADemonSpriteFX::SpawnRainSpray(GetWorld(), Rear + Right * 72.0f, Vel);
        }
    }
    if (Driver && !bWrecked && !bExploded)
    {
        Driver->TickDriveBy(DeltaSeconds);
    }
    APlayerController* PC = Cast<APlayerController>(GetController());
    float Throttle = 0.0f;
    float Steer = 0.0f;
    float Brake = 0.0f;
    float Handbrake = 0.0f;
    if (PC)
    {
        ADemonGameState* DriveGS = GetWorld() ? GetWorld()->GetGameState<ADemonGameState>() : nullptr;
        const FDemonCampaign* InputOpt = DriveGS ? &DriveGS->Campaign : nullptr;
        const bool bW = DemonActionDown(PC, InputOpt, DemonInput::Forward);
        const bool bS = DemonActionDown(PC, InputOpt, DemonInput::Back);
        auto Dead = [](float V)
        {
            const float D = 0.22f;
            return FMath::Abs(V) < D ? 0.0f : FMath::Clamp((V - FMath::Sign(V) * D) / (1.0f - D), -1.0f, 1.0f);
        };
        const float PadMoveX = Dead(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX));
        const float PadMoveY = Dead(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY));
        Throttle = FMath::Clamp((bW ? 1.0f : 0.0f) - (bS ? 1.0f : 0.0f) + PadMoveY, -1.0f, 1.0f);
        Steer = FMath::Clamp((DemonActionDown(PC, InputOpt, DemonInput::Right) ? 1.0f : 0.0f) -
                             (DemonActionDown(PC, InputOpt, DemonInput::Left) ? 1.0f : 0.0f) + PadMoveX, -1.0f, 1.0f);
        if (DriveGS)
        {
            if (!FMath::IsNearlyZero(PadMoveX) || !FMath::IsNearlyZero(PadMoveY))
            {
                DriveGS->bUsingGamepad = true;
            }
            else if (bW || bS || PC->IsInputKeyDown(DemonActionKey(InputOpt, DemonInput::Right)) ||
                     PC->IsInputKeyDown(DemonActionKey(InputOpt, DemonInput::Left)))
            {
                DriveGS->bUsingGamepad = false;
            }
        }
        // GTA-style: jump/handbrake key (and sprint) is the handbrake; back
        // brakes hard while rolling forward and reverses once nearly stopped.
        Handbrake = (DemonActionDown(PC, InputOpt, DemonInput::Jump) ||
                     DemonActionDown(PC, InputOpt, DemonInput::Sprint)) ? 1.0f : 0.0f;
        Brake = 0.0f;
        if (bS && !bW && State.Speed > 30.0f)
        {
            Throttle = 0.0f;
            Brake = 1.0f;
        }

        // ---- Drive-by combat: weapon switching, reload, aim, fire ----
        if (Driver && !bWrecked && !bExploded)
        {
            if (DemonActionPressed(PC, InputOpt, DemonInput::Weapon1))
            {
                Driver->VehicleSwitchWeapon(0);
            }
            if (DemonActionPressed(PC, InputOpt, DemonInput::Weapon2))
            {
                Driver->VehicleSwitchWeapon(1);
            }
            if (DemonActionPressed(PC, InputOpt, DemonInput::Weapon3))
            {
                Driver->VehicleSwitchWeapon(2);
            }
            if (DemonActionPressed(PC, InputOpt, DemonInput::Weapon4))
            {
                Driver->VehicleSwitchWeapon(3);
            }
            if (DemonActionPressed(PC, InputOpt, DemonInput::NextWeapon))
            {
                Driver->VehicleCycleWeapon();
            }
            if (DemonActionPressed(PC, InputOpt, DemonInput::Reload))
            {
                Driver->ReloadCurrentWeapon();
            }
            bool bAimNow = false;
            if (InputOpt && InputOpt->bToggleAim)
            {
                if (DemonActionPressed(PC, InputOpt, DemonInput::Aim))
                {
                    bToggleDriveAiming = !bToggleDriveAiming;
                }
                bAimNow = bToggleDriveAiming;
            }
            else
            {
                bToggleDriveAiming = false;
                bAimNow = DemonActionDown(PC, InputOpt, DemonInput::Aim);
            }
            if (bAimNow != bDriveAiming)
            {
                bDriveAiming = bAimNow;
                UE_LOG(LogTemp, Display, TEXT("DEMON DRIVEBY aim=%d weapon=%s"), bDriveAiming ? 1 : 0, *Driver->GetWeaponName());
            }
            const bool bFirePressed = DemonActionPressed(PC, InputOpt, DemonInput::Fire);
            const bool bAutoHeld = Driver->IsVehicleWeaponAuto() && DemonActionDown(PC, InputOpt, DemonInput::Fire);
            if (bFirePressed || bAutoHeld)
            {
                FireDriveBy();
            }
        }
        else
        {
            bDriveAiming = false;
        }

        ToggleCooldown = FMath::Max(0.0f, ToggleCooldown - DeltaSeconds);
        if ((DemonActionPressed(PC, InputOpt, DemonInput::Interact) ||
             DemonActionPressed(PC, InputOpt, DemonInput::ExitVehicle)) && ToggleCooldown <= 0.0f && Driver)
        {
            bDriveAiming = false;
            bToggleDriveAiming = false;
            // Step out beside the car (driver's side) instead of teleporting
            // back to where the player got in.
            const FVector CarLoc = GetActorLocation();
            const FVector SideVec = GetActorRightVector();
            const FVector ExitLoc = CarLoc - SideVec * 195.0f + FVector(0.0f, 0.0f, 95.0f);
            ADemonCharacter* OutDriver = Driver;
            Driver = nullptr;
            OutDriver->SetActorLocation(ExitLoc, false, nullptr, ETeleportType::TeleportPhysics);
            OutDriver->SetActorHiddenInGame(false);
            OutDriver->SetActorEnableCollision(true);
            OutDriver->NotifyLeftVehicle();
            PC->Possess(OutDriver);
            UE_LOG(LogTemp, Display, TEXT("DEMON PLAYER left vehicle pos=(%.0f, %.0f)"), ExitLoc.X, ExitLoc.Y);
            ToggleCooldown = 0.5f;
        }

        // Chase camera: mouse orbits the car, wheel zooms, and it eases back
        // behind the car once the player stops looking around while driving.
        const float MX = PC->GetInputAnalogKeyState(EKeys::MouseX);
        const float MY = PC->GetInputAnalogKeyState(EKeys::MouseY);
        const bool bSpike = FMath::Abs(MX) > 35.0f || FMath::Abs(MY) > 35.0f;
        if (!bSpike && (!FMath::IsNearlyZero(MX) || !FMath::IsNearlyZero(MY)))
        {
            const float DriveSens = DriveGS ? DriveGS->Campaign.MouseSensitivity : 1.0f;
            const float DriveInvertY = (DriveGS && DriveGS->Campaign.bInvertY) ? -1.0f : 1.0f;
            OrbitYaw = FMath::Clamp(OrbitYaw - MX * 1.6f * DriveSens, -150.0f, 150.0f);
            OrbitPitch = FMath::Clamp(OrbitPitch + MY * 1.2f * DriveSens * DriveInvertY, -18.0f, 30.0f);
            LookIdleTimer = 0.0f;
        }
        else
        {
            LookIdleTimer += DeltaSeconds;
        }
        // Gamepad right stick orbits the chase camera.
        const float PadRX = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX);
        const float PadRY = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY);
        const float PadMag = FMath::Sqrt(PadRX * PadRX + PadRY * PadRY);
        if (PadMag > 0.22f)
        {
            const float Norm = FMath::Clamp((PadMag - 0.22f) / 0.78f, 0.0f, 1.0f) / PadMag;
            const float DriveSens = DriveGS ? DriveGS->Campaign.MouseSensitivity : 1.0f;
            const float DriveInvertY = (DriveGS && DriveGS->Campaign.bInvertY) ? -1.0f : 1.0f;
            OrbitYaw = FMath::Clamp(OrbitYaw - PadRX * Norm * 120.0f * DeltaSeconds * DriveSens, -150.0f, 150.0f);
            OrbitPitch = FMath::Clamp(OrbitPitch + PadRY * Norm * 90.0f * DeltaSeconds * DriveSens * DriveInvertY, -18.0f, 30.0f);
            LookIdleTimer = 0.0f;
            if (DriveGS)
            {
                DriveGS->bUsingGamepad = true;
            }
        }
        const float Wheel = PC->GetInputAnalogKeyState(EKeys::MouseWheelAxis);
        if (FMath::Abs(Wheel) > 0.01f)
        {
            CamDist = FMath::Clamp(CamDist - Wheel * 90.0f, 520.0f, 1500.0f);
        }
        if (!bDriveAiming && LookIdleTimer > 0.9f && FMath::Abs(State.Speed) > 250.0f)
        {
            OrbitYaw = FMath::FInterpTo(OrbitYaw, 0.0f, DeltaSeconds, 2.2f);
        }
        if (!bDriveAiming && LookIdleTimer > 2.0f && FMath::Abs(State.Speed) <= 250.0f)
        {
            OrbitPitch = FMath::FInterpTo(OrbitPitch, 0.0f, DeltaSeconds, 1.2f);
        }
        if (Camera)
        {
            const float PitchDeg = 16.0f + OrbitPitch;
            const float PitchRad = FMath::DegreesToRadians(PitchDeg);
            const float YawRad = FMath::DegreesToRadians(OrbitYaw);
            const float Back = CamDist * FMath::Cos(PitchRad);
            const float Up = CamDist * FMath::Sin(PitchRad) + 70.0f;
            Camera->SetRelativeLocation(FVector(-Back * FMath::Cos(YawRad), -Back * FMath::Sin(YawRad), Up));
            Camera->SetRelativeRotation(FRotator(-PitchDeg, OrbitYaw, 0.0f));
            const float BaseFOV = InputOpt ? InputOpt->FieldOfView : 90.0f;
            const float DriveFOV = FMath::Max(55.0f, BaseFOV - 4.0f);
            const float AimFOV = FMath::Max(55.0f, BaseFOV - 18.0f);
            Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, bDriveAiming ? AimFOV : DriveFOV, DeltaSeconds, 8.0f));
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
    }
    if (AutoDriveTime > 0.0f)
    {
        AutoDriveTime = FMath::Max(0.0f, AutoDriveTime - DeltaSeconds);
        Throttle = 1.0f;
        AutoDriveLog -= DeltaSeconds;
        if (AutoDriveLog <= 0.0f)
        {
            AutoDriveLog = 1.0f;
            const FVector LV = Body->GetPhysicsLinearVelocity();
            UE_LOG(LogTemp, Display,
                   TEXT("DEMON CAR tick: state_speed=%.0f vel=%.0f z=%.0f vz=%.0f sim=%d awake=%d"),
                   State.Speed, LV.Size2D(), GetActorLocation().Z, LV.Z,
                   Body->IsSimulatingPhysics() ? 1 : 0, Body->RigidBodyIsAwake() ? 1 : 0);
        }
    }

    // Street-race rival AI: drive through the checkpoint list at race pace.
    if (bRaceMode && !PC && !bRaceFinished && RacePoints.Num() > 0)
    {
        const FVector PLoc = GetActorLocation();
        if (RaceIndex >= RacePoints.Num())
        {
            bRaceFinished = true;
            Throttle = 0.0f;
            Brake = 1.0f;
        }
        else
        {
            const FVector2D& CP = RacePoints[RaceIndex];
            const FVector2D D(CP.X - PLoc.X, CP.Y - PLoc.Y);
            if (D.Size() < 800.0f)
            {
                ++RaceIndex;
                if (RaceIndex >= RacePoints.Num())
                {
                    bRaceFinished = true;
                    UE_LOG(LogTemp, Display, TEXT("DEMON RACE: rival %s finished"), *GetName());
                }
            }
            if (!bRaceFinished)
            {
                const float DesiredYaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
                const float Diff = FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, DesiredYaw);
                Steer = FMath::Clamp(Diff / 32.0f, -1.0f, 1.0f);
                Throttle = State.Speed < RaceSpeed ? 1.0f : 0.0f;
                Brake = 0.0f;
                Handbrake = (FMath::Abs(Diff) > 65.0f && State.Speed > 1050.0f) ? 1.0f : 0.0f;
            }
        }
    }

    // Police AI: steer toward the chase target, brake at close range and apply
    // contact damage to the player (or their car's driver).
    if (bPoliceChase && !PC)
    {
        AActor* T = ChaseTarget.Get();
        if (T)
        {
            const FVector TL = T->GetActorLocation();
            const FVector PLoc = GetActorLocation();
            const FVector2D D(TL.X - PLoc.X, TL.Y - PLoc.Y);
            const float Dist = D.Size();
            const float DesiredYaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
            const float Diff = FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, DesiredYaw);
            Steer = FMath::Clamp(Diff / 35.0f, -1.0f, 1.0f);
            Throttle = Dist > 800.0f ? 1.0f : (Dist < 450.0f ? 0.0f : 0.5f);
            Brake = (Dist < 450.0f && FMath::Abs(State.Speed) > 350.0f) ? 0.9f : 0.0f;
            Handbrake = (FMath::Abs(Diff) > 60.0f && State.Speed > 1200.0f) ? 1.0f : 0.0f;
            if (Dist < 520.0f)
            {
                ADemonCharacter* TargetChar = Cast<ADemonCharacter>(T);
                const bool bDirectHit = TargetChar != nullptr;
                if (!TargetChar)
                {
                    if (ADemonCar* TargetCar = Cast<ADemonCar>(T))
                    {
                        TargetChar = TargetCar->Driver;
                    }
                }
                if (TargetChar)
                {
                    TargetChar->TakeHit((bDirectHit ? 9.0f : 6.0f) * DeltaSeconds);
                }
                if (!bLoggedPoliceHit)
                {
                    bLoggedPoliceHit = true;
                    UE_LOG(LogTemp, Display, TEXT("DEMON POLICE: unit %s in contact dist=%.0f"), *GetName(), Dist);
                }
            }
        }
    }

    // Wrecked player car: no drive force, brakes locked.
    if (bWrecked)
    {
        Throttle = 0.0f;
        Steer = 0.0f;
        Brake = 1.0f;
        Handbrake = 1.0f;
    }

    // Heading/steer + target speed from the verified model; position is
    // simulated by the physics body (forces), not by the model.
    State.Pos = FVector2D(GetActorLocation().X, GetActorLocation().Y);
    State.YawDeg = GetActorRotation().Yaw;
    State.Step(Throttle, Steer, Brake, Handbrake, DeltaSeconds);
    if (bTrafficLoop)
    {
        // Ambient cars cruise gently; the cap follows the time-of-day schedule.
        State.Speed = FMath::Clamp(State.Speed, 0.0f, TrafficSpeedCap);
    }
    SetActorRotation(FRotator(0.0f, State.YawDeg, 0.0f));
    ApplyPhysicsDrive(Throttle, Steer, Brake, Handbrake, DeltaSeconds);

    if (bTrafficLoop)
    {
        const FVector Fwd = FRotator(0.0f, TrafficYawDeg, 0.0f).Vector();
        const float Along = FVector::DotProduct(GetActorLocation() - TrafficHome, Fwd);
        if (Along > TrafficSpanCm || GetActorLocation().Z < -50.0f)
        {
            const FVector NewLoc(TrafficHome.X, TrafficHome.Y, TrafficHome.Z);
            SetActorLocation(NewLoc, false, nullptr, ETeleportType::TeleportPhysics);
            State.Pos = FVector2D(NewLoc.X, NewLoc.Y);
            State.Speed = 900.0f;
            if (Body)
            {
                Body->WakeRigidBody();
                Body->SetPhysicsLinearVelocity(Fwd * 900.0f);
                Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
            }
        }
    }
}

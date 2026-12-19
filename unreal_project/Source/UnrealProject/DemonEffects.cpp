#include "DemonEffects.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    const TCHAR* kFireStems[] = {
        TEXT("fire_01"), TEXT("fire_02"), TEXT("flame_01"), TEXT("flame_02"),
        TEXT("flame_03"), TEXT("flame_04"), TEXT("flame_05"), TEXT("flame_06"),
    };
    const TCHAR* kSmokeStems[] = {
        TEXT("smoke_01"), TEXT("smoke_02"), TEXT("smoke_04"), TEXT("smoke_05"),
        TEXT("smoke_07"), TEXT("smoke_08"), TEXT("smoke_09"), TEXT("smoke_10"),
    };
    const TCHAR* kSparkStems[] = {
        TEXT("spark_01"), TEXT("spark_02"), TEXT("spark_03"), TEXT("spark_04"),
        TEXT("spark_05"), TEXT("spark_06"), TEXT("spark_07"),
    };
    const TCHAR* kMuzzleStems[] = {
        TEXT("muzzle_01"), TEXT("muzzle_02"), TEXT("muzzle_03"), TEXT("muzzle_04"), TEXT("muzzle_05"),
    };
    const TCHAR* kScorchStems[] = { TEXT("scorch_01"), TEXT("scorch_02"), TEXT("scorch_03") };

    template <int32 N>
    const TCHAR* PickStem(const TCHAR* (&Arr)[N])
    {
        return Arr[FMath::RandRange(0, N - 1)];
    }

    UTexture* LoadPartTex(const TCHAR* Stem)
    {
        const FString Path = FString::Printf(TEXT("/Game/Particles/T_%s.T_%s"), Stem, Stem);
        return LoadObject<UTexture>(nullptr, *Path);
    }

    UMaterialInterface* LoadSpriteMat(bool bFire)
    {
        return LoadObject<UMaterialInterface>(nullptr, bFire
            ? TEXT("/Game/Materials/M_FireSprite.M_FireSprite")
            : TEXT("/Game/Materials/M_SmokeSprite.M_SmokeSprite"));
    }

    float GroundZ(UWorld* World, const FVector& Loc)
    {
        if (!World)
        {
            return Loc.Z - 70.0f;
        }
        FHitResult Hit;
        FCollisionQueryParams Params(FName(TEXT("DemonFXXGround")), false);
        const FVector Start(Loc.X, Loc.Y, Loc.Z + 120.0f);
        const FVector End(Loc.X, Loc.Y, Loc.Z - 1200.0f);
        if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, Params))
        {
            return Hit.ImpactPoint.Z + 2.0f;
        }
        return Loc.Z - 70.0f;
    }

    ADemonSpriteFX* SpawnRaw(UWorld* World, bool bFire, const TCHAR* Stem, const FVector& Pos,
                             const FVector& Vel, float Life, float S0, float S1, float Op0,
                             float Boost, const FLinearColor& Tint, bool bGround, float Gravity,
                             float RollRate)
    {
        if (!World)
        {
            return nullptr;
        }
        UMaterialInterface* Mat = LoadSpriteMat(bFire);
        UTexture* Tex = LoadPartTex(Stem);
        if (!Mat || !Tex)
        {
            return nullptr;
        }
        FActorSpawnParameters P;
        P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ADemonSpriteFX* FX = World->SpawnActor<ADemonSpriteFX>(ADemonSpriteFX::StaticClass(), Pos, FRotator::ZeroRotator, P);
        if (FX)
        {
            FX->InitSprite(Mat, Tex, Vel, Life, S0, S1, FMath::FRandRange(0.0f, 360.0f), RollRate,
                           Op0, 0.0f, Boost, Tint, bGround, Gravity);
        }
        return FX;
    }
}

ADemonSpriteFX::ADemonSpriteFX()
{
    PrimaryActorTick.bCanEverTick = true;

    Quad = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Quad"));
    RootComponent = Quad;
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
    if (Plane.Succeeded())
    {
        Quad->SetStaticMesh(Plane.Object);
    }
    Quad->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Quad->SetGenerateOverlapEvents(false);
    Quad->SetCastShadow(false);
    Quad->SetReceivesDecals(false);
}

void ADemonSpriteFX::InitSprite(UMaterialInterface* InMat, UTexture* InTex, const FVector& InVelocity,
                                float InLife, float InSize0, float InSize1, float InRoll, float InRollRate,
                                float InOpacity0, float InOpacity1, float InBoost, const FLinearColor& InTint,
                                bool bInGround, float InGravity)
{
    Vel = InVelocity;
    Life = FMath::Max(0.02f, InLife);
    Size0 = InSize0;
    Size1 = InSize1;
    Roll = InRoll;
    RollRate = InRollRate;
    Opacity0 = InOpacity0;
    Opacity1 = InOpacity1;
    Gravity = InGravity;
    bGround = bInGround;
    if (Quad && InMat)
    {
        MID = UMaterialInstanceDynamic::Create(InMat, this);
        if (MID)
        {
            if (InTex)
            {
                MID->SetTextureParameterValue(FName(TEXT("SpriteTex")), InTex);
            }
            MID->SetScalarParameterValue(FName(TEXT("Opacity")), Opacity0);
            MID->SetScalarParameterValue(FName(TEXT("Boost")), InBoost);
            MID->SetVectorParameterValue(FName(TEXT("Tint")), InTint);
            Quad->SetMaterial(0, MID);
        }
    }
    if (bGround)
    {
        SetActorRotation(FRotator(0.0f, Roll, 0.0f));
    }
    UpdateVisual(FVector::ZeroVector);
}

void ADemonSpriteFX::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Age += DeltaSeconds;
    if (Age >= Life)
    {
        Destroy();
        return;
    }
    if (!bGround)
    {
        Vel.Z -= Gravity * DeltaSeconds;
        AddActorWorldOffset(Vel * DeltaSeconds, false);
        // Air drag: smoke/fire puffs slow down as they expand.
        Vel *= FMath::Exp(-1.4f * DeltaSeconds);
    }
    FVector CamLoc = FVector::ZeroVector;
    if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
    {
        if (PC->PlayerCameraManager)
        {
            CamLoc = PC->PlayerCameraManager->GetCameraLocation();
        }
    }
    UpdateVisual(CamLoc);
}

void ADemonSpriteFX::UpdateVisual(const FVector& CamLoc)
{
    const float T = FMath::Clamp(Age / Life, 0.0f, 1.0f);
    // Puffs expand quickly then settle; scorch decals stay fixed size.
    const float S = bGround ? Size0 : FMath::Lerp(Size0, Size1, 1.0f - FMath::Pow(1.0f - T, 2.0f));
    const float ScaleCm = S / 100.0f;   // engine Plane is 100 cm square -> S in cm
    SetActorScale3D(FVector(ScaleCm, ScaleCm, 1.0f));
    if (MID)
    {
        float Op;
        if (bGround)
        {
            Op = Opacity0 * ((Life - Age) < 3.0f ? FMath::Clamp((Life - Age) / 3.0f, 0.0f, 1.0f) : 1.0f);
        }
        else
        {
            Op = FMath::Lerp(Opacity0, Opacity1, FMath::Pow(T, 1.35f));
        }
        MID->SetScalarParameterValue(FName(TEXT("Opacity")), FMath::Clamp(Op, 0.0f, 1.0f));
    }
    if (!bGround && !CamLoc.IsNearlyZero())
    {
        const FVector ToCam = (CamLoc - GetActorLocation()).GetSafeNormal();
        if (!ToCam.IsNearlyZero())
        {
            const FQuat Face = FRotationMatrix::MakeFromZ(ToCam).ToQuat();
            const FQuat SpinRot(FVector::UpVector, FMath::DegreesToRadians(Roll + RollRate * Age));
            SetActorRotation(Face * SpinRot);
        }
    }
}

void ADemonSpriteFX::SpawnExplosion(UWorld* World, const FVector& Loc, float Scale)
{
    if (!World || !LoadSpriteMat(true) || !LoadSpriteMat(false))
    {
        return;
    }
    const FVector Base(Loc.X, Loc.Y, Loc.Z + 20.0f);
    const float Ground = GroundZ(World, Loc);
    // 1. Bright additive flash core.
    for (int32 i = 0; i < 3; ++i)
    {
        const FVector P = Base + FVector(FMath::FRandRange(-50.0f, 50.0f), FMath::FRandRange(-50.0f, 50.0f), 45.0f + i * 25.0f);
        SpawnRaw(World, true, PickStem(kFireStems), P, FVector(0, 0, 45.0f),
                 0.42f + i * 0.08f, 240.0f * Scale, 1250.0f * Scale, 0.95f, 6.0f,
                 FLinearColor(1.0f, 0.86f, 0.62f), false, 0.0f, FMath::FRandRange(-90.0f, 90.0f));
    }
    // 2. Fireballs thrown outward.
    for (int32 i = 0; i < 12; ++i)
    {
        const float Ang = FMath::FRandRange(0.0f, 2.0f * PI);
        const float Speed = FMath::FRandRange(140.0f, 620.0f) * Scale;
        const FVector P = Base + FVector(FMath::Cos(Ang) * 80.0f, FMath::Sin(Ang) * 80.0f, FMath::FRandRange(0.0f, 110.0f));
        const FVector V(FMath::Cos(Ang) * Speed, FMath::Sin(Ang) * Speed, FMath::FRandRange(180.0f, 500.0f));
        SpawnRaw(World, true, PickStem(kFireStems), P, V, FMath::FRandRange(0.65f, 1.15f),
                 FMath::FRandRange(170.0f, 250.0f) * Scale, FMath::FRandRange(540.0f, 780.0f) * Scale,
                 0.94f, 3.0f, FLinearColor(1.0f, FMath::FRandRange(0.55f, 0.85f), 0.25f),
                 false, 110.0f, FMath::FRandRange(-160.0f, 160.0f));
    }
    // 3. Rising smoke cloud (Kenney smoke textures are dark grey dust; tinted near white
    //    so the puff detail reads instead of saturating to black).
    for (int32 i = 0; i < 14; ++i)
    {
        const float Ang = FMath::FRandRange(0.0f, 2.0f * PI);
        const float R = FMath::FRandRange(30.0f, 190.0f) * Scale;
        const FVector P = Base + FVector(FMath::Cos(Ang) * R, FMath::Sin(Ang) * R, FMath::FRandRange(40.0f, 160.0f));
        const FVector V(FMath::Cos(Ang) * FMath::FRandRange(40.0f, 150.0f), FMath::Sin(Ang) * FMath::FRandRange(40.0f, 150.0f),
                        FMath::FRandRange(160.0f, 360.0f));
        const float G = FMath::FRandRange(0.72f, 0.95f);
        const FLinearColor Tint(G, G * FMath::FRandRange(0.88f, 0.97f), G * FMath::FRandRange(0.82f, 0.93f));
        SpawnRaw(World, false, PickStem(kSmokeStems), P, V, FMath::FRandRange(2.4f, 4.2f),
                 FMath::FRandRange(220.0f, 320.0f) * Scale, FMath::FRandRange(1050.0f, 1600.0f) * Scale,
                 0.88f, 1.0f, Tint, false, 0.0f, FMath::FRandRange(-25.0f, 25.0f));
    }
    // 4. Additive sparks flying out.
    for (int32 i = 0; i < 18; ++i)
    {
        const float Ang = FMath::FRandRange(0.0f, 2.0f * PI);
        const float Speed = FMath::FRandRange(420.0f, 980.0f) * Scale;
        const FVector P = Base + FVector(0, 0, FMath::FRandRange(0.0f, 70.0f));
        const FVector V(FMath::Cos(Ang) * Speed, FMath::Sin(Ang) * Speed, FMath::FRandRange(140.0f, 620.0f));
        SpawnRaw(World, true, PickStem(kSparkStems), P, V, FMath::FRandRange(0.5f, 1.0f),
                 FMath::FRandRange(22.0f, 34.0f) * Scale, FMath::FRandRange(55.0f, 95.0f) * Scale,
                 1.0f, 5.0f, FLinearColor(1.0f, 0.80f, 0.42f), false, 700.0f, 0.0f);
    }
    // 5. Persistent scorch mark on the road/ground.
    SpawnRaw(World, false, PickStem(kScorchStems), FVector(Base.X, Base.Y, Ground),
             FVector::ZeroVector, 30.0f, 760.0f * Scale, 760.0f * Scale, 0.9f, 1.0f,
             FLinearColor(0.85f, 0.83f, 0.80f), true, 0.0f, 0.0f);
    UE_LOG(LogTemp, Display, TEXT("DEMON FX: explosion particle burst at (%.0f, %.0f) ground_z=%.0f"), Loc.X, Loc.Y, Ground);
}

void ADemonSpriteFX::SpawnWreckSmoke(UWorld* World, const FVector& Loc)
{
    if (!World)
    {
        return;
    }
    for (int32 i = 0; i < 10; ++i)
    {
        const float Ang = FMath::FRandRange(0.0f, 2.0f * PI);
        const float R = FMath::FRandRange(25.0f, 95.0f);
        const FVector P = Loc + FVector(FMath::Cos(Ang) * R, FMath::Sin(Ang) * R, 65.0f + FMath::FRandRange(0.0f, 40.0f));
        const FVector V(FMath::Cos(Ang) * FMath::FRandRange(15.0f, 70.0f), FMath::Sin(Ang) * FMath::FRandRange(15.0f, 70.0f),
                        FMath::FRandRange(110.0f, 200.0f));
        const float G = FMath::FRandRange(0.72f, 0.92f);
        const FLinearColor Tint(G, G * 0.97f, G * 0.92f);
        SpawnRaw(World, false, PickStem(kSmokeStems), P, V, FMath::FRandRange(2.6f, 4.6f),
                 FMath::FRandRange(90.0f, 150.0f), FMath::FRandRange(560.0f, 820.0f),
                 0.75f, 1.0f, Tint, false, 0.0f, FMath::FRandRange(-40.0f, 40.0f));
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON FX: wreck smoke puffs spawned"));
}

void ADemonSpriteFX::SpawnMuzzleFlash(UWorld* World, const FVector& Loc, const FVector& Dir)
{
    if (!World)
    {
        return;
    }
    const FLinearColor Tint(1.0f, FMath::FRandRange(0.78f, 0.90f), FMath::FRandRange(0.45f, 0.64f));
    SpawnRaw(World, true, PickStem(kMuzzleStems), Loc, Dir * 60.0f, 0.075f,
             60.0f, 130.0f, 0.95f, 5.0f, Tint, false, 0.0f, FMath::FRandRange(-120.0f, 120.0f));
}

void ADemonSpriteFX::SpawnImpactSparks(UWorld* World, const FVector& Loc, const FVector& Normal)
{
    if (!World)
    {
        return;
    }
    const FVector N = Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
    for (int32 i = 0; i < 4; ++i)
    {
        const FVector Rand = FMath::VRand();
        FVector V = (N * 0.7f + Rand * 0.8f).GetSafeNormal() * FMath::FRandRange(180.0f, 520.0f);
        V.Z += 120.0f;
        SpawnRaw(World, true, PickStem(kSparkStems), Loc + N * 4.0f, V, FMath::FRandRange(0.22f, 0.42f),
                 FMath::FRandRange(12.0f, 20.0f), FMath::FRandRange(34.0f, 58.0f), 1.0f, 4.0f,
                 FLinearColor(1.0f, 0.82f, 0.48f), false, 620.0f, 0.0f);
    }
    SpawnRaw(World, false, PickStem(kSmokeStems), Loc + N * 6.0f, N * 55.0f, 0.5f,
             28.0f, 95.0f, 0.42f, 1.0f, FLinearColor(0.78f, 0.78f, 0.80f), false, 30.0f,
             FMath::FRandRange(-60.0f, 60.0f));
}

void ADemonSpriteFX::SpawnRainSpray(UWorld* World, const FVector& Loc, const FVector& CarVelocity)
{
    if (!World)
    {
        return;
    }
    const FVector Back = -CarVelocity.GetSafeNormal2D();
    const FVector V = Back * FMath::FRandRange(110.0f, 240.0f) + FVector(0.0f, 0.0f, FMath::FRandRange(70.0f, 150.0f))
                      + FMath::VRand() * 35.0f;
    const float G = FMath::FRandRange(0.72f, 0.88f);
    const FLinearColor Tint(G * 0.88f, G * 0.94f, G * 1.02f);
    SpawnRaw(World, false, PickStem(kSmokeStems), Loc, V, FMath::FRandRange(0.35f, 0.6f),
             FMath::FRandRange(28.0f, 42.0f), FMath::FRandRange(110.0f, 170.0f), 0.38f, 1.0f,
             Tint, false, 20.0f, FMath::FRandRange(-50.0f, 50.0f));
}

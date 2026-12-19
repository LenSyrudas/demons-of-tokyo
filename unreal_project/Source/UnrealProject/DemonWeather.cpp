#include "DemonWeather.h"
#include "DemonAudio.h"
#include "DemonGameState.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    constexpr int32 RainDropCount = 1200;
    constexpr int32 SplashCount = 150;
    constexpr float RainBoxXY = 1200.0f;
    constexpr float RainTopOffset = 850.0f;
    constexpr float RainBottomOffset = -480.0f;
}

ADemonWeather::ADemonWeather()
{
    PrimaryActorTick.bCanEverTick = true;

    USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    RootComponent = Root;

    RainISM = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("RainISM"));
    RainISM->SetupAttachment(Root);
    RainISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RainISM->SetGenerateOverlapEvents(false);
    RainISM->SetCastShadow(false);
    RainISM->SetMobility(EComponentMobility::Movable);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (CubeMesh.Succeeded())
    {
        RainISM->SetStaticMesh(CubeMesh.Object);
    }

    SplashISM = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SplashISM"));
    SplashISM->SetupAttachment(Root);
    SplashISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SplashISM->SetGenerateOverlapEvents(false);
    SplashISM->SetCastShadow(false);
    SplashISM->SetMobility(EComponentMobility::Movable);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMesh(TEXT("/Engine/BasicShapes/Plane.Plane"));
    if (PlaneMesh.Succeeded())
    {
        SplashISM->SetStaticMesh(PlaneMesh.Object);
    }
}

void ADemonWeather::BeginPlay()
{
    Super::BeginPlay();

    if (UWorld* World = GetWorld())
    {
        for (TActorIterator<ADirectionalLight> It(World); It; ++It)
        {
            if (UDirectionalLightComponent* C = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
            {
                SunComp = C;
                break;
            }
        }
        for (TActorIterator<ASkyLight> It(World); It; ++It)
        {
            if (USkyLightComponent* C = It->GetLightComponent())
            {
                SkyComp = C;
                break;
            }
        }
        for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
        {
            if (UExponentialHeightFogComponent* C = It->GetComponent())
            {
                FogComp = C;
                break;
            }
        }
    }

    if (RainISM)
    {
        if (UMaterialInterface* RainMat = LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Materials/M_RainStreak.M_RainStreak")))
        {
            RainISM->SetMaterial(0, RainMat);
        }
    }
    if (SplashISM)
    {
        if (UMaterialInterface* RippleMat = LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Materials/M_RainRipple.M_RainRipple")))
        {
            SplashISM->SetMaterial(0, RippleMat);
        }
    }
    InitRain();
    const ADemonGameState* GS = GetWorld() ? GetWorld()->GetGameState<ADemonGameState>() : nullptr;
    ApplyWeatherMode(GS ? GS->Campaign.WeatherMode : 0);
}

void ADemonWeather::InitRain()
{
    if (!RainISM)
    {
        return;
    }
    // Clear any editor/pre-existing instances, then add the drop pool once.
    RainISM->ClearInstances();
    DropPos.SetNum(RainDropCount);
    DropSpeed.SetNum(RainDropCount);
    DropLen.SetNum(RainDropCount);
    Transforms.SetNum(RainDropCount);
    for (int32 i = 0; i < RainDropCount; ++i)
    {
        DropPos[i] = FVector(FMath::FRandRange(-RainBoxXY, RainBoxXY),
                             FMath::FRandRange(-RainBoxXY, RainBoxXY),
                             FMath::FRandRange(RainBottomOffset, RainTopOffset));
        DropSpeed[i] = FMath::FRandRange(1750.0f, 2650.0f);
        DropLen[i] = FMath::FRandRange(40.0f, 95.0f);
        const FTransform Init(FRotator::ZeroRotator, FVector(0.0f, 0.0f, -100000.0f), FVector(0.001f));
        RainISM->AddInstance(Init, true);
        Transforms[i] = Init;
    }
    RainISM->SetVisibility(false);

    if (SplashISM)
    {
        SplashISM->ClearInstances();
        SplashPos.SetNum(SplashCount);
        SplashAge.SetNum(SplashCount);
        SplashLife.SetNum(SplashCount);
        SplashYaw.SetNum(SplashCount);
        SplashSize.SetNum(SplashCount);
        SplashTransforms.SetNum(SplashCount);
        for (int32 i = 0; i < SplashCount; ++i)
        {
            SplashPos[i] = FVector(0.0f, 0.0f, -100000.0f);
            SplashAge[i] = 1.0f;
            SplashLife[i] = 0.5f;
            SplashYaw[i] = FMath::FRandRange(0.0f, 360.0f);
            SplashSize[i] = 30.0f;
            const FTransform Init(FRotator::ZeroRotator, FVector(0.0f, 0.0f, -100000.0f), FVector(0.001f));
            SplashISM->AddInstance(Init, true);
            SplashTransforms[i] = Init;
        }
        SplashISM->SetVisibility(false);
    }
}

void ADemonWeather::RefreshLighting()
{
    const bool bRain = CurrentMode == 1;
    if (SunComp)
    {
        SunComp->SetIntensity(bRain ? RainSunIntensity : ClearSunIntensity);
        SunComp->SetLightColor(bRain ? FLinearColor(0.74f, 0.82f, 0.95f)
                                     : FLinearColor(1.0f, 0.73f, 0.49f));
    }
    if (SkyComp)
    {
        SkyComp->SetIntensity(bRain ? RainSkyIntensity : ClearSkyIntensity);
    }
    if (FogComp)
    {
        FogComp->SetFogDensity(bRain ? 0.0085f : 0.0028f);
        FogComp->SetFogInscatteringColor(bRain ? FLinearColor(0.34f, 0.40f, 0.50f)
                                               : FLinearColor(0.52f, 0.42f, 0.38f));
        FogComp->SetVolumetricFogAlbedo(bRain ? FColor(172, 186, 208) : FColor(240, 222, 208));
        FogComp->SetVolumetricFogDistance(bRain ? 12000.0f : 16000.0f);
        FogComp->SetFogMaxOpacity(bRain ? 0.88f : 0.70f);
    }
}

void ADemonWeather::ApplyWeatherMode(int32 Mode)
{
    const int32 NewMode = FMath::Clamp(Mode, 0, 1);
    if (NewMode == CurrentMode)
    {
        return;
    }
    CurrentMode = NewMode;
    LightningFlash = 0.0f;
    LightningTimer = FMath::FRandRange(6.0f, 14.0f);
    RefreshLighting();
    if (RainISM)
    {
        RainISM->SetVisibility(CurrentMode == 1);
    }
    if (SplashISM)
    {
        SplashISM->SetVisibility(CurrentMode == 1);
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON WEATHER: mode=%d (%s) drops=%d"),
           CurrentMode, CurrentMode == 1 ? TEXT("rain") : TEXT("clear"), RainDropCount);
}

void ADemonWeather::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    ADemonGameState* GS = GetWorld() ? GetWorld()->GetGameState<ADemonGameState>() : nullptr;
    const int32 Mode = GS ? GS->Campaign.WeatherMode : 0;
    if (Mode != CurrentMode)
    {
        ApplyWeatherMode(Mode);
    }
    if (CurrentMode != 1 || !RainISM)
    {
        return;
    }

    UWorld* World = GetWorld();
    APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    FVector CamLoc = PC ? PC->GetPawn() ? PC->GetPawn()->GetActorLocation() : FVector::ZeroVector : FVector::ZeroVector;
    if (PC && PC->PlayerCameraManager)
    {
        CamLoc = PC->PlayerCameraManager->GetCameraLocation();
    }

    // Occasional lightning flash + thunder roll during rain.
    if (LightningFlash > 0.0f)
    {
        LightningFlash = FMath::Max(0.0f, LightningFlash - DeltaSeconds);
        const float Pulse = LightningFlash > 0.0f ? (0.35f + 0.65f * FMath::Abs(FMath::Sin(LightningFlash * 55.0f))) : 0.0f;
        if (SunComp)
        {
            SunComp->SetIntensity(RainSunIntensity + 14.0f * Pulse);
        }
        if (SkyComp)
        {
            SkyComp->SetIntensity(RainSkyIntensity + 1.1f * Pulse);
        }
        if (LightningFlash <= 0.0f)
        {
            RefreshLighting();
        }
    }
    else
    {
        LightningTimer -= DeltaSeconds;
        if (LightningTimer <= 0.0f)
        {
            LightningTimer = FMath::FRandRange(10.0f, 24.0f);
            LightningFlash = 0.24f;
            const FVector ThunderLoc = CamLoc + FVector(FMath::FRandRange(-5000.0f, 5000.0f),
                                                        FMath::FRandRange(-5000.0f, 5000.0f), 2000.0f);
            DemonAudio::PlayAt(this, TEXT("SW_Thunder"), ThunderLoc, 0.85f, FMath::FRandRange(0.85f, 1.05f), 80000.0f);
            UE_LOG(LogTemp, Display, TEXT("DEMON WEATHER: lightning flash"));
        }
    }

    // Advance drops around the camera and wrap them back into the volume.
    const FVector Wind(-90.0f, 55.0f, 0.0f);
    for (int32 i = 0; i < DropPos.Num(); ++i)
    {
        DropPos[i] += (Wind + FVector(0.0f, 0.0f, -DropSpeed[i])) * DeltaSeconds;
        FVector Rel = DropPos[i] - CamLoc;
        if (Rel.Z < RainBottomOffset || FMath::Abs(Rel.X) > RainBoxXY || FMath::Abs(Rel.Y) > RainBoxXY)
        {
            DropPos[i] = CamLoc + FVector(FMath::FRandRange(-RainBoxXY, RainBoxXY),
                                          FMath::FRandRange(-RainBoxXY, RainBoxXY),
                                          FMath::FRandRange(250.0f, RainTopOffset));
            DropSpeed[i] = FMath::FRandRange(1750.0f, 2650.0f);
            DropLen[i] = FMath::FRandRange(40.0f, 95.0f);
        }
        const FVector Vel = Wind + FVector(0.0f, 0.0f, -DropSpeed[i]);
        const FVector Dir = Vel.GetSafeNormal();
        const FRotator Rot = FRotationMatrix::MakeFromZ(-Dir).Rotator();
        Transforms[i] = FTransform(Rot, DropPos[i], FVector(0.018f, 0.018f, DropLen[i] / 100.0f));
    }
    RainISM->BatchUpdateInstancesTransforms(0, Transforms, true, true, false);

    // Ground splash ripples: short-lived expanding rings on the wet pavement.
    if (SplashISM && SplashPos.Num() == SplashCount)
    {
        FCollisionQueryParams TraceParams(FName(TEXT("DemonRainSplash")), false, this);
        for (int32 i = 0; i < SplashCount; ++i)
        {
            SplashAge[i] += DeltaSeconds;
            if (SplashAge[i] >= SplashLife[i])
            {
                SplashAge[i] = 0.0f;
                SplashLife[i] = FMath::FRandRange(0.34f, 0.62f);
                SplashSize[i] = FMath::FRandRange(20.0f, 42.0f);
                SplashYaw[i] = FMath::FRandRange(0.0f, 360.0f);
                const float SX = CamLoc.X + FMath::FRandRange(-1100.0f, 1100.0f);
                const float SY = CamLoc.Y + FMath::FRandRange(-1100.0f, 1100.0f);
                FHitResult Hit;
                const FVector Start(SX, SY, CamLoc.Z + 150.0f);
                const FVector End(SX, SY, CamLoc.Z - 1800.0f);
                if (World && World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, TraceParams))
                {
                    SplashPos[i] = Hit.ImpactPoint + FVector(0.0f, 0.0f, 2.0f);
                }
                else
                {
                    SplashPos[i] = FVector(SX, SY, -100000.0f);
                }
            }
            const float T = FMath::Clamp(SplashAge[i] / FMath::Max(0.01f, SplashLife[i]), 0.0f, 1.0f);
            const bool bValid = SplashPos[i].Z > -50000.0f;
            const float Scale = bValid ? (SplashSize[i] / 100.0f) * (0.35f + 1.55f * T) : 0.001f;
            SplashTransforms[i] = FTransform(FRotator(0.0f, SplashYaw[i], 0.0f), SplashPos[i],
                                             FVector(Scale, Scale, 1.0f));
        }
        SplashISM->BatchUpdateInstancesTransforms(0, SplashTransforms, true, true, false);
    }
}

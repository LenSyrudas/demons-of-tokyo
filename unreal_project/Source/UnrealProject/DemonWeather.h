#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DemonWeather.generated.h"

class UInstancedStaticMeshComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class UExponentialHeightFogComponent;

/** Dynamic weather pass: camera-following instanced rain streaks, wet/dusk
 *  lighting blend, rain fog and occasional lightning + thunder. Driven by the
 *  campaign WeatherMode setting (0 clear, 1 rain). */
UCLASS()
class UNREALPROJECT_API ADemonWeather : public AActor
{
    GENERATED_BODY()

public:
    ADemonWeather();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    void ApplyWeatherMode(int32 Mode);
    int32 GetWeatherMode() const { return CurrentMode; }
    float GetDayPhase() const { return DayPhase; }

private:
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> RainISM;

    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> SplashISM;

    UPROPERTY()
    TObjectPtr<UDirectionalLightComponent> SunComp;

    UPROPERTY()
    TObjectPtr<USkyLightComponent> SkyComp;

    UPROPERTY()
    TObjectPtr<UExponentialHeightFogComponent> FogComp;

    UPROPERTY()
    TObjectPtr<class UMaterialInstanceDynamic> SkyMID;

    TArray<FVector> DropPos;
    TArray<float> DropSpeed;
    TArray<float> DropLen;
    TArray<FTransform> Transforms;
    TArray<FVector> SplashPos;
    TArray<float> SplashAge;
    TArray<float> SplashLife;
    TArray<float> SplashYaw;
    TArray<float> SplashSize;
    TArray<FTransform> SplashTransforms;
    int32 CurrentMode = -1;
    float LightningTimer = 7.0f;
    float LightningFlash = 0.0f;
    float DayPhase = 0.0f;
    float LastLightPhase = -1.0f;
    float DayCycleSeconds = 600.0f;

    static constexpr float ClearSunIntensity = 3.8f;
    static constexpr float RainSunIntensity = 2.1f;
    static constexpr float ClearSkyIntensity = 0.82f;
    static constexpr float RainSkyIntensity = 0.60f;

    void InitRain();
    void RefreshLighting();
};

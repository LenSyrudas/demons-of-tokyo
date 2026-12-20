#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "DemonTypes.h"
#include "DemonCar.generated.h"

class UStaticMeshComponent;
class UCameraComponent;
class ADemonCharacter;

/** Drivable car: force-based rigid-body vehicle (mass, suspension spring,
 *  lateral grip with handbrake drift, momentum) driven by the verified
 *  FDemonVehicleState speed/steer model. W/S throttle & brake-reverse, A/D
 *  steer, Space handbrake, F or E exit; chase camera orbits with the mouse,
 *  zooms with the wheel and auto-centres behind the car while driving. */
UCLASS()
class UNREALPROJECT_API ADemonCar : public APawn
{
    GENERATED_BODY()

public:
    ADemonCar();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    bool EnterVehicle(ADemonCharacter* InDriver);

    /** Copy the imported mesh from the Vehicle_ marker onto this actor. */
    void SetBodyMesh(UStaticMesh* Mesh);

    /** Autonomous throttle for the headless physics self-test. */
    void SetAutoDrive(float Seconds) { AutoDriveTime = Seconds; }
    bool IsAutoDriving() const { return AutoDriveTime > 0.0f; }

    /** Ambient traffic: auto-drives straight along Yaw, loops back to Home
     *  after SpanCm, cruises at a fixed speed and ignores physics bodies so
     *  looping cars never pile up on each other. */
    void ConfigureTraffic(const FVector& Home, float YawDeg, float SpanCm);

    /** Police unit: drives itself toward Target (player or their car), braking
     *  at close range and applying contact damage. Disabled once the player
     *  carjacks it. */
    void ConfigurePoliceChase(AActor* Target);

    /** Street-race rival: drives through a list of world-space checkpoints. */
    void ConfigureRacePath(const TArray<FVector2D>& Points, float SpeedCm);
    int32 GetRaceIndex() const { return RaceIndex; }
    bool IsRaceFinished() const { return bRaceFinished; }
    /** Ambient traffic speed cap (time-of-day schedule). */
    void SetTrafficSpeedCap(float Cap) { TrafficSpeedCap = FMath::Clamp(Cap, 400.0f, 1600.0f); }

    /** Gunfire damage: wrecks a driven car, or blows up an empty one with a
     *  AoE that hurts nearby characters and pedestrians. */
    void TakeHit(float Damage);

    /** Apply Black Market vehicle tuning (engine/handling/armor 0..2, paint 0..4).
     *  bRepair refills health to the new maximum (used on purchase/delivery). */
    void ApplyVehicleTuning(int32 EngineLevel, int32 HandlingLevel, int32 ArmorLevel, int32 PaintIndex, bool bRepair);
    bool IsAmbientTraffic() const { return bTrafficLoop; }
    bool IsPoliceUnit() const { return bPoliceChase; }
    float GetVehicleHealth() const { return Health; }
    float GetVehicleMaxHealth() const { return MaxHealth; }
    int32 GetEngineLevel() const { return EngineTuneLevel; }
    int32 GetHandlingLevel() const { return HandlingTuneLevel; }
    int32 GetArmorLevel() const { return ArmorTuneLevel; }

    /** Drive-by: fire the driver's current weapon from the side window with
     *  soft auto-aim. Used by the player input path and the headless test. */
    bool FireDriveBy();
    bool IsDriveAiming() const { return bDriveAiming; }
    /** Which radio station this car plays (0 = Neon Rain FM, 1 = Kitsune Wave). */
    int32 GetRadioStationIndex() const { return (GetUniqueID() & 1) ? 1 : 0; }

    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UStaticMeshComponent> Body;

    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UCameraComponent> Camera;

    UPROPERTY()
    TObjectPtr<ADemonCharacter> Driver;

    FDemonVehicleState State;
    float ToggleCooldown = 0.0f;

private:
    void ApplyPhysicsDrive(float Throttle, float Steer, float Brake, float Handbrake, float Dt);
    void EnablePhysics();

    float RestHeightCm = 8.0f;
    float AutoDriveTime = 0.0f;
    float AutoDriveLog = 0.0f;
    bool bPhysicsReady = false;
    bool bFirstTickLogged = false;
    bool bLoggedSettle = false;
    bool bLoggedGroundHit = false;
    float SettleTimer = 0.0f;
    float OrbitYaw = 0.0f;
    float OrbitPitch = 0.0f;
    float CamDist = 900.0f;
    float LookIdleTimer = 0.0f;
    bool bTrafficLoop = false;
    float TrafficSpeedCap = 1150.0f;
    bool bRaceMode = false;
    bool bRaceFinished = false;
    TArray<FVector2D> RacePoints;
    int32 RaceIndex = 0;
    float RaceSpeed = 1150.0f;
    FVector TrafficHome = FVector::ZeroVector;
    float TrafficYawDeg = 0.0f;
    float TrafficSpanCm = 0.0f;
    bool bPoliceChase = false;
    TWeakObjectPtr<AActor> ChaseTarget;
    bool bLoggedPoliceHit = false;
    float Health = 100.0f;
    float MaxHealth = 100.0f;
    int32 EngineTuneLevel = 0;
    int32 HandlingTuneLevel = 0;
    int32 ArmorTuneLevel = 0;
    int32 AppliedPaint = -1;
    bool bTuningApplied = false;
    void ApplyPaintMaterial(int32 PaintIndex);
    bool bWrecked = false;
    bool bExploded = false;
    bool bDriveAiming = false;
    bool bToggleDriveAiming = false;

    /** Looping engine / siren / radio audio components (created lazily). */
    UPROPERTY()
    TObjectPtr<class UAudioComponent> EngineAudio;
    UPROPERTY()
    TObjectPtr<class UAudioComponent> SirenAudio;
    UPROPERTY()
    TObjectPtr<class UAudioComponent> RadioAudio;
    bool bEngineAudioOn = false;
    bool bSirenAudioOn = false;
    bool bRadioAudioOn = false;
    void UpdateAudio();

    /** Real headlight spotlights for the player's car (created lazily). */
    UPROPERTY()
    TObjectPtr<class USpotLightComponent> HeadlightLeft;
    UPROPERTY()
    TObjectPtr<class USpotLightComponent> HeadlightRight;
    bool bHeadlightsOn = false;
    void UpdateHeadlights();
    float TireSprayTimer = 0.0f;
};

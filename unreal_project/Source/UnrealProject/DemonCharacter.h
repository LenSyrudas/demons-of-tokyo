#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "DemonTypes.h"
#include "DemonProceduralPose.h"
#include "DemonCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UPoseableMeshComponent;

/** Player character: third-person camera, WASD movement, LMB pistol (hitscan,
 *  ammo + reload on R), Q melee, E to enter/exit a nearby car, health/armor
 *  and respawn at PlayerStart. */
UCLASS()
class UNREALPROJECT_API ADemonCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    ADemonCharacter();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    /** Called by ADemonCar when a police unit catches the player on foot. */
    void TriggerBusted();

    /** Called by a car when the player steps out; blocks the exit key from
     *  immediately re-entering the same vehicle on the next frame. */
    void NotifyLeftVehicle() { EnterCooldown = 0.6f; bToggleAiming = false; }

    /** Current weapon slot name (PISTOL / SMG / SHOTGUN / RIFLE). */
    FString GetWeaponName() const { return FString(GetDemonWeaponSpec(WeaponIndex).Name); }
    /** Per-pellet damage of the current weapon. */
    float GetWeaponDamage() const { return GetDemonWeaponSpec(WeaponIndex).Damage; }
    int32 GetWeaponIndex() const { return WeaponIndex; }
    int32 GetSlotAmmo(int32 Index) const { return Index == WeaponIndex ? Weapon.Ammo : WeaponSlots[FMath::Clamp(Index, 0, 3)].Ammo; }
    int32 GetSlotReserve(int32 Index) const { return Index == WeaponIndex ? Weapon.Reserve : WeaponSlots[FMath::Clamp(Index, 0, 3)].Reserve; }
    int32 GetSlotMagSize(int32 Index) const { return GetDemonWeaponSpec(Index).MagSize; }
    /** Kill loot: top up every weapon's reserve (clamped to its cap). */
    void AddAmmoFromKill(int32 ChapterId);

    /** True while RMB aim (shoulder camera + strafe facing) is held. */
    bool IsAiming() const { return bAimingState; }

    // ---- Progression & economy (Black Market) ----
    /** Mask of weapon slots the player owns (bit 0 pistol; bits 1-3 buyable). */
    int32 GetOwnedWeaponMask() const { return OwnedWeaponMask; }
    bool OwnsWeapon(int32 Index) const
    {
        return Index >= 0 && Index < DemonWeaponCount() && (OwnedWeaponMask & (1 << Index)) != 0;
    }
    /** Unlock + fill a weapon slot; auto-equips it when not downed. */
    bool GrantWeapon(int32 Index);
    /** Top every owned weapon's magazine + reserve up to cap; returns rounds added. */
    int32 RefillAllAmmo();
    bool IsAmmoFull() const;
    void RefillHealth();
    void RefillArmor();
    bool IsHealthFull() const { return Health >= MaxHealth - 0.5f; }
    bool IsArmorFull() const { return Armor >= MaxArmor - 0.5f; }
    void SetArmor(float NewArmor) { Armor = FMath::Clamp(NewArmor, 0.0f, MaxArmor); }
    /** Apply a vital upgrade rank (0..2): +25 max health and +25 max armor per rank. */
    void ApplyVitalLevel(int32 Level, bool bFillVitals);
    int32 GetVitalLevel() const { return VitalLevel; }
    /** Load persisted progression (ownership, ammo, equipped slot, upgrades, armor). */
    void ApplyProgression(const FDemonCampaign& C);
    /** Snapshot current progression back into the campaign for saving. */
    void CaptureProgression(FDemonCampaign& C);
    /** Switch to the next owned weapon slot (skips locked weapons). */
    void CycleWeapon();

    /** Apply incoming damage (armor absorbs 60%); respawns at 0 health. */
    void TakeHit(float Damage);

    /** Play a bespoke one-shot pose clip on the real avatar (e.g. mission-pass victory). */
    void PlayBespokePose(const FString& ClipName, float Duration);

    /** Throw a fragmentation grenade along the camera aim direction. */
    bool TryThrowGrenade();
    /** Cover system: enter/exit wall cover, or dodge-roll in a world direction. */
    bool ToggleCover();
    bool TryDodgeRoll(const FVector& Dir);
    bool IsInCover() const { return bInCover; }
    bool IsDodging() const { return DodgeTimer > 0.0f; }
    int32 GetGrenades() const { return Grenades; }
    int32 GetMaxGrenades() const { return MaxGrenades; }
    int32 GetMeleeComboIndex() const { return MeleeComboIndex; }

    /** Drive-by combat: fire the current weapon from a vehicle window with
     *  soft auto-aim toward the nearest hostile in the camera cone. */
    bool TryVehicleShoot(const FVector& MuzzleLocation, const FVector& AimDirection, AActor* IgnoreActor);
    void VehicleSwitchWeapon(int32 NewIndex);
    void VehicleCycleWeapon();
    bool ReloadCurrentWeapon();
    bool IsVehicleWeaponAuto() const { return GetDemonWeaponSpec(WeaponIndex).bAuto; }
    /** Advance weapon cooldown/reload timers while the character is hidden in a car. */
    void TickDriveBy(float Dt) { Weapon.Tick(Dt); }

    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<USpringArmComponent> CameraBoom;

    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UCameraComponent> Camera;

    /** Visible humanoid mesh (imported player_character, cylinder fallback). */
    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UStaticMeshComponent> BodyMesh;

    /** Real GLB human avatar driven by the procedural Bip01 pose. */
    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UPoseableMeshComponent> RealMesh;

    /** Pistol prop attached to the right-hand bone once the rig is loaded. */
    UPROPERTY(VisibleAnywhere, Category = "Demons")
    TObjectPtr<UStaticMeshComponent> PistolMesh;

    /** Last car the player entered (highlighted on the radar when on foot). */
    TWeakObjectPtr<class ADemonCar> PersonalCar;

    UPROPERTY(BlueprintReadOnly, Category = "Demons")
    float Health = 100.0f;

    UPROPERTY(BlueprintReadOnly, Category = "Demons")
    float Armor = 50.0f;

    UPROPERTY(BlueprintReadOnly, Category = "Demons")
    float MaxHealth = 100.0f;

    UPROPERTY(BlueprintReadOnly, Category = "Demons")
    float MaxArmor = 50.0f;

    FDemonWeaponState Weapon;

private:
    int32 OwnedWeaponMask = 0xF;   // default all (standalone tests); campaign applies real ownership
    int32 VitalLevel = 0;
    float AttackCooldown = 0.0f;
    float EnterCooldown = 0.0f;
    int32 Grenades = 3;
    int32 MaxGrenades = 4;
    float GrenadeCooldown = 0.0f;
    int32 MeleeComboIndex = 0;
    float MeleeComboTimer = 0.0f;
    bool bInCover = false;
    FVector CoverNormal = FVector::ZeroVector;
    float CoverCheckTimer = 0.0f;
    float DodgeTimer = 0.0f;
    float DodgeCooldown = 0.0f;
    FVector DodgeDir = FVector::ZeroVector;
    bool TryEnterCover();
    void ExitCover();
    float FootstepTimer = 0.0f;
    bool bDown = false;          // WASTED / BUSTED sequence running
    bool bDownBusted = false;
    float DownTimer = 0.0f;
    int32 WeaponIndex = 0;       // 0 pistol, 1 SMG, 2 shotgun, 3 rifle
    FDemonWeaponState WeaponSlots[4];
    void SwitchWeapon(int32 NewIndex);
    void ApplyWeaponVisual();
    float TimeSinceDamage = 0.0f;
    bool bInputReady = false;
    bool bLoggedLook = false;
    bool bLoggedMoveKey = false;
    bool bWasAiming = false;
    bool bAimingState = false;
    bool bToggleAiming = false;
    bool bWasSprinting = false;
    bool bWasInAir = false;
    float MoveLogTimer = 0.0f;
    float LookIdleTime = 0.0f;
    float RecoilPitch = 0.0f;
    float CamArm = 600.0f;
    FVector LastMoveLogPos = FVector::ZeroVector;

    /** Rigged skeletal mesh + single-node locomotion animations. */
    UPROPERTY()
    TObjectPtr<class UAnimSequence> IdleAnim;

    UPROPERTY()
    TObjectPtr<class UAnimSequence> WalkAnim;

    UPROPERTY()
    TObjectPtr<class UAnimSequence> RunAnim;

    UPROPERTY()
    TObjectPtr<class UAnimSequence> AimAnim;

    UPROPERTY()
    TObjectPtr<class UAnimSequence> CurrentAnim;

    bool bUsingSkeletal = false;
    bool bRealAvatar = false;
    FRealAvatarPose RealPose;
    void SetupRealAvatar(class USkeletalMesh* InMesh);
    void UpdateRealAvatarPose(float Dt);

    void SetupSkeletalMesh();
    void UpdateLocomotionAnim();
    void TryEnterVehicle(float MaxDistCm);
    void TryAttack();
    void TryShoot();
    bool FireCurrentWeapon(const FVector& OriginBase, float ForwardOffset, const FVector& BaseDirection,
                           AActor* IgnoreActor, bool bVehicle, const FVector& NoiseLocation);
    TWeakObjectPtr<AActor> LastDriveByTarget;
    void Respawn();
};

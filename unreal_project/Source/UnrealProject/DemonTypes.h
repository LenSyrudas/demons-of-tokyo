#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace DemonWorld
{
    constexpr float MapSizeKm = 20.97152f;
    constexpr float HalfMapCm = 1048576.0f;
    constexpr float CmPerKm = 100000.0f;
    constexpr int32 FastTravelCost = 150;   // Tokyo Metro fare per district jump
    constexpr int32 DistrictCount = 8;
}

enum class EDemonBehavior : uint8
{
    Idle,
    Wander,
    Flee,
    Chase,
    Combat,
    YakuzaCombat,
    RacingRival,
    CorporateSpy
};

struct FDemonMission
{
    int32 Id = 0;
    FString Title;
    FString Type;
    FVector2D TargetKm = FVector2D(0.0f, 0.0f);
    int32 Count = 1;
    int32 Money = 0;
    int32 XP = 0;
    /** Data-driven race checkpoints (km, centred) exported by chapter_system. */
    TArray<FVector2D> CheckpointsKm;
};

struct FDemonChapter
{
    int32 Id = 0;
    FString Name;
    FVector2D ZoneKm = FVector2D(0.0f, 0.0f);
    TArray<FDemonMission> Missions;
};

/** Arcade vehicle integration shared by ADemonCar and the automation tests.
 *  Constants mirror the verified Python Car contract (cm/s, cm/s^2, deg/s). */
struct FDemonVehicleState
{
    FVector2D Pos = FVector2D(0.0f, 0.0f);
    float YawDeg = 0.0f;
    float Speed = 0.0f;
    // Vehicle tuning multipliers (1.0 = stock; raised by Black Market upgrades).
    float MaxSpeedScale = 1.0f;
    float AccelScale = 1.0f;
    float SteerScale = 1.0f;

    void Step(float Throttle, float Steer, float Brake, float Handbrake, float Dt)
    {
        const float MaxSpeed = 2000.0f * FMath::Max(0.1f, MaxSpeedScale);
        const float MaxReverseSpeed = 500.0f;
        const float Accel = 800.0f * FMath::Max(0.1f, AccelScale);
        const float BrakeDecel = 1200.0f;
        const float Friction = 300.0f;
        const float SteerRate = 180.0f * FMath::Max(0.1f, SteerScale);

        if (Throttle > 0.0f)
        {
            Speed += Accel * Throttle * Dt;
        }
        else if (Throttle < 0.0f)
        {
            Speed += Accel * 0.5f * Throttle * Dt;
        }
        if (Brake > 0.0f)
        {
            const float BrakeStep = BrakeDecel * Brake * Dt;
            if (Speed > 0.0f)
            {
                Speed = FMath::Max(0.0f, Speed - BrakeStep);
            }
            else if (Speed < 0.0f)
            {
                Speed = FMath::Min(0.0f, Speed + BrakeStep);
            }
        }
        else if (FMath::IsNearlyZero(Throttle))
        {
            // Coasting drag only: friction must not cap top speed under throttle.
            const float FrictionNow = Friction * (Handbrake > 0.0f ? 3.0f : 1.0f);
            Speed = FMath::FInterpConstantTo(Speed, 0.0f, Dt, FrictionNow);
        }
        Speed = FMath::Clamp(Speed, -MaxReverseSpeed, MaxSpeed);

        const float SpeedFactor = FMath::Clamp(FMath::Abs(Speed) / MaxSpeed, 0.0f, 1.0f);
        YawDeg = FMath::UnwindDegrees(YawDeg + Steer * SteerRate * SpeedFactor * Dt * (Speed < 0.0f ? -1.0f : 1.0f));

        const float Rad = FMath::DegreesToRadians(YawDeg);
        const FVector2D Dir(FMath::Cos(Rad), FMath::Sin(Rad));
        Pos += Dir * Speed * Dt;
        Pos.X = FMath::Clamp(Pos.X, -DemonWorld::HalfMapCm, DemonWorld::HalfMapCm);
        Pos.Y = FMath::Clamp(Pos.Y, -DemonWorld::HalfMapCm, DemonWorld::HalfMapCm);
    }
};

inline float DemonBehaviorSpeed(EDemonBehavior Behavior)
{
    switch (Behavior)
    {
    case EDemonBehavior::Chase: return 225.0f;
    case EDemonBehavior::Flee: return 300.0f;
    case EDemonBehavior::Combat: return 250.0f;
    case EDemonBehavior::YakuzaCombat: return 250.0f;
    case EDemonBehavior::RacingRival: return 400.0f;
    case EDemonBehavior::CorporateSpy: return 180.0f;
    default: return 150.0f;
    }
}

inline bool DemonBehaviorIsAggressive(EDemonBehavior Behavior)
{
    return Behavior == EDemonBehavior::Chase || Behavior == EDemonBehavior::Combat ||
           Behavior == EDemonBehavior::YakuzaCombat || Behavior == EDemonBehavior::RacingRival;
}

/** Perception-driven behaviour transition (mirrors the Python NPC contract). */
inline EDemonBehavior ChooseNPCBehavior(const FVector2D& Pos, const FVector2D& PlayerPos, EDemonBehavior Current)
{
    const float Vision = 3000.0f;
    const float CombatRange = 500.0f;
    const float Dist = FVector2D::Distance(Pos, PlayerPos);
    const bool bAggressive = DemonBehaviorIsAggressive(Current);
    if (Dist < Vision)
    {
        return (bAggressive && Dist < CombatRange) ? EDemonBehavior::Combat : EDemonBehavior::Chase;
    }
    if (bAggressive)
    {
        return EDemonBehavior::Wander;
    }
    return Current;
}

inline FVector2D StepNPCMove(const FVector2D& Pos, const FVector2D& TargetPos, float Speed, float Dt)
{
    const FVector2D Delta = TargetPos - Pos;
    const float Dist = Delta.Size();
    if (Dist < 1.0f)
    {
        return Pos;
    }
    const FVector2D Dir = Delta / Dist;
    FVector2D NewPos = Pos + Dir * FMath::Min(Speed * Dt, Dist);
    NewPos.X = FMath::Clamp(NewPos.X, -DemonWorld::HalfMapCm, DemonWorld::HalfMapCm);
    NewPos.Y = FMath::Clamp(NewPos.Y, -DemonWorld::HalfMapCm, DemonWorld::HalfMapCm);
    return NewPos;
}

/** Per-archetype NPC combat stats (health, weapon behaviour, speed, accuracy). */
struct FDemonEnemySpec
{
    float MaxHealth = 80.0f;
    bool bRanged = false;
    float MoveSpeed = 150.0f;
    float MeleeDamage = 6.0f;
    float MeleeRange = 220.0f;
    float RangedDamage = 0.0f;
    float RangedInterval = 1.4f;
    float RangedRange = 0.0f;
    float Standoff = 800.0f;
    float Accuracy = 0.5f;
};

inline bool DemonArchetypeIsPassive(const FString& Archetype)
{
    return Archetype == TEXT("civilian") || Archetype == TEXT("monk") ||
           Archetype == TEXT("dock_worker") || Archetype == TEXT("cyber_punk") || Archetype.IsEmpty();
}

inline bool DemonArchetypeIsHostile(const FString& Archetype)
{
    return Archetype == TEXT("yakuza") || Archetype == TEXT("corporate_spy") ||
           Archetype == TEXT("racer") || Archetype == TEXT("final_boss") || Archetype == TEXT("boss");
}

inline FDemonEnemySpec GetDemonEnemySpec(const FString& Archetype)
{
    FDemonEnemySpec S;
    if (Archetype == TEXT("yakuza"))
    {
        S.MaxHealth = 95.0f; S.bRanged = true; S.MoveSpeed = 250.0f;
        S.MeleeDamage = 10.0f; S.RangedDamage = 6.0f; S.RangedInterval = 1.8f;
        S.RangedRange = 1900.0f; S.Standoff = 850.0f; S.Accuracy = 0.50f;
    }
    else if (Archetype == TEXT("corporate_spy"))
    {
        S.MaxHealth = 80.0f; S.bRanged = true; S.MoveSpeed = 200.0f;
        S.MeleeDamage = 8.0f; S.RangedDamage = 8.0f; S.RangedInterval = 1.3f;
        S.RangedRange = 2400.0f; S.Standoff = 1250.0f; S.Accuracy = 0.58f;
    }
    else if (Archetype == TEXT("racer"))
    {
        S.MaxHealth = 70.0f; S.bRanged = false; S.MoveSpeed = 430.0f;
        S.MeleeDamage = 11.0f; S.MeleeRange = 235.0f;
    }
    else if (Archetype == TEXT("final_boss"))
    {
        S.MaxHealth = 450.0f; S.bRanged = true; S.MoveSpeed = 280.0f;
        S.MeleeDamage = 16.0f; S.MeleeRange = 245.0f; S.RangedDamage = 11.0f;
        S.RangedInterval = 1.3f; S.RangedRange = 2600.0f; S.Standoff = 800.0f; S.Accuracy = 0.66f;
    }
    else if (Archetype == TEXT("boss"))
    {
        S.MaxHealth = 320.0f; S.bRanged = true; S.MoveSpeed = 255.0f;
        S.MeleeDamage = 14.0f; S.RangedDamage = 10.0f; S.RangedInterval = 1.25f;
        S.RangedRange = 2400.0f; S.Standoff = 850.0f; S.Accuracy = 0.64f;
    }
    else if (Archetype == TEXT("dock_worker"))
    {
        S.MaxHealth = 90.0f;
    }
    else if (Archetype == TEXT("cyber_punk"))
    {
        S.MaxHealth = 85.0f;
    }
    return S;
}

/** Chance a ranged NPC shot connects: slower/closer targets are easier to hit,
 *  an enraged boss is more accurate. Clamped so fights never become hopeless. */
inline float DemonNpcHitChance(float Accuracy, float Dist, float ShotRange, float PlayerSpeed, bool bEnraged)
{
    float Chance = Accuracy
        - FMath::Clamp(PlayerSpeed / 780.0f, 0.0f, 1.5f) * 0.22f
        - FMath::Clamp(Dist / FMath::Max(ShotRange, 1.0f), 0.0f, 1.5f) * 0.18f;
    if (bEnraged)
    {
        Chance += 0.12f;
    }
    return FMath::Clamp(Chance, 0.08f, 0.95f);
}

/** Remappable gameplay actions. The save stores one key per action; defaults
 *  match the original hard-coded controls. UI-only keys (W/S/A/D/arrows,
 *  Enter, Escape, mouse click in menus) stay hard-coded so rebinding can never
 *  trap the player inside the menus. */
namespace DemonInput
{
    enum EAction : int32
    {
        Forward = 0,
        Back,
        Left,
        Right,
        Sprint,
        Jump,
        Aim,
        Fire,
        Melee,
        Reload,
        NextWeapon,
        Interact,
        ExitVehicle,
        Shop,
        SideJobs,
        CityMap,
        Pause,
        Weapon1,
        Weapon2,
        Weapon3,
        Weapon4,
        ThrowGrenade,
        Cover,
        Count
    };

    constexpr int32 ActionCount = (int32)Count;

    struct FActionDef
    {
        const TCHAR* Name;
        const TCHAR* DefaultKeyName;
    };

    inline const FActionDef& ActionDef(int32 Action)
    {
        static const FActionDef Defs[ActionCount] = {
            {TEXT("MOVE FORWARD"), TEXT("W")},
            {TEXT("MOVE BACK"), TEXT("S")},
            {TEXT("MOVE LEFT"), TEXT("A")},
            {TEXT("MOVE RIGHT"), TEXT("D")},
            {TEXT("SPRINT"), TEXT("LeftShift")},
            {TEXT("JUMP / HANDBRAKE"), TEXT("SpaceBar")},
            {TEXT("AIM"), TEXT("RightMouseButton")},
            {TEXT("FIRE / PUNCH"), TEXT("LeftMouseButton")},
            {TEXT("MELEE"), TEXT("Q")},
            {TEXT("RELOAD"), TEXT("R")},
            {TEXT("NEXT WEAPON"), TEXT("Tab")},
            {TEXT("INTERACT / ENTER"), TEXT("F")},
            {TEXT("EXIT VEHICLE"), TEXT("E")},
            {TEXT("BLACK MARKET"), TEXT("B")},
            {TEXT("SIDE JOBS"), TEXT("J")},
            {TEXT("CITY MAP"), TEXT("M")},
            {TEXT("PAUSE"), TEXT("P")},
            {TEXT("WEAPON 1"), TEXT("One")},
            {TEXT("WEAPON 2"), TEXT("Two")},
            {TEXT("WEAPON 3"), TEXT("Three")},
            {TEXT("WEAPON 4"), TEXT("Four")},
            {TEXT("THROW GRENADE"), TEXT("G")},
            {TEXT("COVER"), TEXT("C")},
        };
        return Defs[FMath::Clamp(Action, 0, ActionCount - 1)];
    }

    inline const TCHAR* ActionName(int32 Action)
    {
        return ActionDef(Action).Name;
    }

    inline FKey DefaultKey(int32 Action)
    {
        return FKey(FName(ActionDef(Action).DefaultKeyName));
    }

    inline TArray<FKey> DefaultBindings()
    {
        TArray<FKey> Out;
        Out.Reserve(ActionCount);
        for (int32 i = 0; i < ActionCount; ++i)
        {
            Out.Add(DefaultKey(i));
        }
        return Out;
    }

    /** Keys that can be assigned to a gameplay action (keyboard/mouse buttons,
     *  no axes, gamepad, touch, virtual/gesture keys or the Escape cancel key). */
    inline bool IsBindableKey(const FKey& Key)
    {
        if (!Key.IsValid() || Key == EKeys::Invalid || Key == EKeys::Escape)
        {
            return false;
        }
        if (Key.IsAxis1D() || Key.IsAxis2D() || Key.IsAxis3D() || Key.IsButtonAxis())
        {
            return false;
        }
        if (Key.IsGamepadKey() || Key.IsTouch() || Key.IsGesture() || Key.IsVirtual() || Key.IsDeprecated())
        {
            return false;
        }
        return EKeys::GetKeyDetails(Key).IsValid();
    }

    /** Gamepad buttons and button-axes (triggers, stick directions) are
     *  bindable; analog axes (LeftX/RightY/trigger axes) are not. */
    inline bool IsBindableGamepadKey(const FKey& Key)
    {
        if (!Key.IsValid() || Key == EKeys::Invalid)
        {
            return false;
        }
        if (!Key.IsGamepadKey() || Key.IsTouch() || Key.IsGesture() || Key.IsVirtual() || Key.IsDeprecated())
        {
            return false;
        }
        if (Key.IsAxis1D() || Key.IsAxis2D() || Key.IsAxis3D())
        {
            return false;
        }
        return EKeys::GetKeyDetails(Key).IsValid();
    }

    inline TArray<FKey> DefaultGamepadBindings()
    {
        TArray<FKey> Out;
        Out.SetNum(ActionCount);
        auto Set = [&Out](EAction A, const FKey& K) { Out[(int32)A] = K; };
        Set(Forward, EKeys::Gamepad_LeftStick_Up);
        Set(Back, EKeys::Gamepad_LeftStick_Down);
        Set(Left, EKeys::Gamepad_LeftStick_Left);
        Set(Right, EKeys::Gamepad_LeftStick_Right);
        Set(Sprint, EKeys::Gamepad_LeftShoulder);
        Set(Jump, EKeys::Gamepad_FaceButton_Bottom);
        Set(Aim, EKeys::Gamepad_LeftTrigger);
        Set(Fire, EKeys::Gamepad_RightTrigger);
        Set(Melee, EKeys::Gamepad_FaceButton_Right);
        Set(Reload, EKeys::Gamepad_FaceButton_Top);
        Set(NextWeapon, EKeys::Gamepad_RightShoulder);
        Set(Interact, EKeys::Gamepad_FaceButton_Left);
        Set(ExitVehicle, EKeys::Gamepad_RightThumbstick);
        Set(Shop, EKeys::Gamepad_DPad_Left);
        Set(SideJobs, EKeys::Gamepad_DPad_Right);
        Set(CityMap, EKeys::Gamepad_DPad_Up);
        Set(Pause, EKeys::Gamepad_Special_Right);
        Set(Weapon1, EKeys::Gamepad_DPad_Down);
        Set(Weapon2, EKeys::Gamepad_LeftThumbstick);
        Set(Weapon3, EKeys::Gamepad_Special_Left);
        Set(Weapon4, EKeys::Gamepad_RightStick_Up);
        Set(ThrowGrenade, EKeys::Gamepad_RightStick_Down);
        Set(Cover, EKeys::Gamepad_RightStick_Left);
        return Out;
    }

    inline FKey GamepadKeyFor(const TArray<FKey>& Bindings, int32 Action)
    {
        if (Bindings.IsValidIndex(Action) && IsBindableGamepadKey(Bindings[Action]))
        {
            return Bindings[Action];
        }
        const TArray<FKey> Defaults = DefaultGamepadBindings();
        return Defaults.IsValidIndex(Action) ? Defaults[Action] : FKey();
    }

    inline int32 FindActionForGamepadKey(const TArray<FKey>& Bindings, const FKey& Key)
    {
        for (int32 i = 0; i < ActionCount; ++i)
        {
            if (Bindings.IsValidIndex(i) && Bindings[i] == Key)
            {
                return i;
            }
        }
        return INDEX_NONE;
    }

    inline void ResetGamepadBindings(TArray<FKey>& Bindings)
    {
        Bindings = DefaultGamepadBindings();
    }

    inline bool RebindGamepadAction(TArray<FKey>& Bindings, int32 Action, const FKey& NewKey, int32& OutSwappedWith)
    {
        OutSwappedWith = INDEX_NONE;
        if (Action < 0 || Action >= ActionCount || !IsBindableGamepadKey(NewKey))
        {
            return false;
        }
        if (Bindings.Num() != ActionCount)
        {
            ResetGamepadBindings(Bindings);
        }
        const FKey OldKey = Bindings[Action];
        if (OldKey == NewKey)
        {
            return true;
        }
        const int32 Conflict = FindActionForGamepadKey(Bindings, NewKey);
        if (Conflict != INDEX_NONE && Conflict != Action)
        {
            Bindings[Conflict] = OldKey;
            OutSwappedWith = Conflict;
        }
        Bindings[Action] = NewKey;
        return true;
    }

    inline void SanitizeGamepadBindings(TArray<FKey>& Bindings)
    {
        const TArray<FKey> Defaults = DefaultGamepadBindings();
        if (Bindings.Num() != ActionCount)
        {
            Bindings.SetNum(ActionCount);
        }
        for (int32 i = 0; i < ActionCount; ++i)
        {
            if (!IsBindableGamepadKey(Bindings[i]))
            {
                Bindings[i] = Defaults[i];
            }
        }
        TSet<FKey> Used;
        for (int32 i = 0; i < ActionCount; ++i)
        {
            if (Used.Contains(Bindings[i]))
            {
                const FKey Default = Defaults[i];
                if (!Used.Contains(Default))
                {
                    Bindings[i] = Default;
                }
                else
                {
                    for (const FKey& Candidate : Defaults)
                    {
                        if (IsBindableGamepadKey(Candidate) && !Used.Contains(Candidate))
                        {
                            Bindings[i] = Candidate;
                            break;
                        }
                    }
                }
            }
            Used.Add(Bindings[i]);
        }
    }

    inline FString KeyLabel(const FKey& Key)
    {
        if (!Key.IsValid() || Key == EKeys::Invalid)
        {
            return TEXT("-");
        }
        if (Key == EKeys::LeftMouseButton) { return TEXT("LMB"); }
        if (Key == EKeys::RightMouseButton) { return TEXT("RMB"); }
        if (Key == EKeys::MiddleMouseButton) { return TEXT("MMB"); }
        if (Key == EKeys::ThumbMouseButton) { return TEXT("MOUSE4"); }
        if (Key == EKeys::ThumbMouseButton2) { return TEXT("MOUSE5"); }
        if (Key == EKeys::LeftShift) { return TEXT("SHIFT"); }
        if (Key == EKeys::RightShift) { return TEXT("R SHIFT"); }
        if (Key == EKeys::LeftControl) { return TEXT("CTRL"); }
        if (Key == EKeys::RightControl) { return TEXT("R CTRL"); }
        if (Key == EKeys::LeftAlt) { return TEXT("ALT"); }
        if (Key == EKeys::RightAlt) { return TEXT("R ALT"); }
        if (Key == EKeys::SpaceBar) { return TEXT("SPACE"); }
        if (Key == EKeys::Escape) { return TEXT("ESC"); }
        if (Key == EKeys::Enter) { return TEXT("ENTER"); }
        if (Key == EKeys::BackSpace) { return TEXT("BACKSPACE"); }
        if (Key == EKeys::Delete) { return TEXT("DELETE"); }
        if (Key == EKeys::Tab) { return TEXT("TAB"); }
        if (Key == EKeys::Up) { return TEXT("UP"); }
        if (Key == EKeys::Down) { return TEXT("DOWN"); }
        if (Key == EKeys::Left) { return TEXT("LEFT"); }
        if (Key == EKeys::Right) { return TEXT("RIGHT"); }
        if (Key == EKeys::Gamepad_FaceButton_Bottom) { return TEXT("PAD A"); }
        if (Key == EKeys::Gamepad_FaceButton_Right) { return TEXT("PAD B"); }
        if (Key == EKeys::Gamepad_FaceButton_Left) { return TEXT("PAD X"); }
        if (Key == EKeys::Gamepad_FaceButton_Top) { return TEXT("PAD Y"); }
        if (Key == EKeys::Gamepad_LeftShoulder) { return TEXT("LB"); }
        if (Key == EKeys::Gamepad_RightShoulder) { return TEXT("RB"); }
        if (Key == EKeys::Gamepad_LeftTrigger) { return TEXT("LT"); }
        if (Key == EKeys::Gamepad_RightTrigger) { return TEXT("RT"); }
        if (Key == EKeys::Gamepad_LeftThumbstick) { return TEXT("L3"); }
        if (Key == EKeys::Gamepad_RightThumbstick) { return TEXT("R3"); }
        if (Key == EKeys::Gamepad_Special_Left) { return TEXT("VIEW"); }
        if (Key == EKeys::Gamepad_Special_Right) { return TEXT("START"); }
        if (Key == EKeys::Gamepad_DPad_Up) { return TEXT("D-UP"); }
        if (Key == EKeys::Gamepad_DPad_Down) { return TEXT("D-DOWN"); }
        if (Key == EKeys::Gamepad_DPad_Left) { return TEXT("D-LEFT"); }
        if (Key == EKeys::Gamepad_DPad_Right) { return TEXT("D-RIGHT"); }
        if (Key == EKeys::Gamepad_LeftStick_Up) { return TEXT("LS UP"); }
        if (Key == EKeys::Gamepad_LeftStick_Down) { return TEXT("LS DOWN"); }
        if (Key == EKeys::Gamepad_LeftStick_Left) { return TEXT("LS LEFT"); }
        if (Key == EKeys::Gamepad_LeftStick_Right) { return TEXT("LS RIGHT"); }
        if (Key == EKeys::Gamepad_RightStick_Up) { return TEXT("RS UP"); }
        if (Key == EKeys::Gamepad_RightStick_Down) { return TEXT("RS DOWN"); }
        if (Key == EKeys::Gamepad_RightStick_Left) { return TEXT("RS LEFT"); }
        if (Key == EKeys::Gamepad_RightStick_Right) { return TEXT("RS RIGHT"); }
        FString Name = Key.GetDisplayName(false).ToString().ToUpper();
        if (Name.IsEmpty())
        {
            Name = Key.GetFName().ToString().ToUpper();
        }
        return Name;
    }

    inline FKey KeyFor(const TArray<FKey>& Bindings, int32 Action)
    {
        if (Bindings.IsValidIndex(Action) && IsBindableKey(Bindings[Action]))
        {
            return Bindings[Action];
        }
        return DefaultKey(Action);
    }

    inline int32 FindActionForKey(const TArray<FKey>& Bindings, const FKey& Key)
    {
        for (int32 i = 0; i < ActionCount; ++i)
        {
            if (Bindings.IsValidIndex(i) && Bindings[i] == Key)
            {
                return i;
            }
        }
        return INDEX_NONE;
    }

    inline void ResetBindings(TArray<FKey>& Bindings)
    {
        Bindings = DefaultBindings();
    }

    /** Assign NewKey to Action. If another action already uses NewKey the two
     *  bindings swap, keeping every action on a unique key. Returns false for
     *  invalid/reserved keys or out-of-range actions. */
    inline bool RebindAction(TArray<FKey>& Bindings, int32 Action, const FKey& NewKey, int32& OutSwappedWith)
    {
        OutSwappedWith = INDEX_NONE;
        if (Action < 0 || Action >= ActionCount || !IsBindableKey(NewKey))
        {
            return false;
        }
        if (Bindings.Num() != ActionCount)
        {
            ResetBindings(Bindings);
        }
        const FKey OldKey = Bindings[Action];
        if (OldKey == NewKey)
        {
            return true;
        }
        const int32 Conflict = FindActionForKey(Bindings, NewKey);
        if (Conflict != INDEX_NONE && Conflict != Action)
        {
            Bindings[Conflict] = OldKey;
            OutSwappedWith = Conflict;
        }
        Bindings[Action] = NewKey;
        return true;
    }

    /** Repair missing, invalid, reserved or duplicate entries loaded from disk. */
    inline void SanitizeBindings(TArray<FKey>& Bindings)
    {
        if (Bindings.Num() != ActionCount)
        {
            Bindings.SetNum(ActionCount);
        }
        for (int32 i = 0; i < ActionCount; ++i)
        {
            if (!IsBindableKey(Bindings[i]))
            {
                Bindings[i] = DefaultKey(i);
            }
        }
        TSet<FKey> Used;
        for (int32 i = 0; i < ActionCount; ++i)
        {
            if (Used.Contains(Bindings[i]))
            {
                const FKey Default = DefaultKey(i);
                if (!Used.Contains(Default))
                {
                    Bindings[i] = Default;
                }
                else
                {
                    for (TCHAR Ch = TEXT('A'); Ch <= TEXT('Z'); ++Ch)
                    {
                        const FKey Candidate(FName(*FString::Printf(TEXT("%c"), Ch)));
                        if (IsBindableKey(Candidate) && !Used.Contains(Candidate))
                        {
                            Bindings[i] = Candidate;
                            break;
                        }
                    }
                }
            }
            Used.Add(Bindings[i]);
        }
    }
}

/** Accessibility color correction applied to HUD text/colors. */
namespace DemonAccessibility
{
    constexpr int32 ColorblindModeCount = 4;

    inline const TCHAR* ColorblindLabel(int32 Mode)
    {
        switch (FMath::Clamp(Mode, 0, ColorblindModeCount - 1))
        {
        case 1: return TEXT("DEUTERANOPIA");
        case 2: return TEXT("PROTANOPIA");
        case 3: return TEXT("TRITANOPIA");
        default: return TEXT("OFF");
        }
    }

    inline FLinearColor AdjustColor(const FLinearColor& In, int32 Mode)
    {
        if (Mode <= 0)
        {
            return In;
        }
        const float R = In.R, G = In.G, B = In.B;
        float SimR = R, SimG = G, SimB = B;
        if (Mode == 3)
        {
            SimR = 0.95f * R + 0.05f * G;
            SimG = 0.433f * G + 0.567f * B;
            SimB = 0.475f * G + 0.525f * B;
        }
        else if (Mode == 2)
        {
            SimR = 0.567f * R + 0.433f * G;
            SimG = 0.558f * R + 0.442f * G;
            SimB = 0.242f * G + 0.758f * B;
        }
        else
        {
            SimR = 0.625f * R + 0.375f * G;
            SimG = 0.700f * R + 0.300f * G;
            SimB = 0.300f * G + 0.700f * B;
        }
        const float ErrR = R - SimR;
        const float ErrG = G - SimG;
        const float ErrB = B - SimB;
        float OutR = SimR, OutG = SimG, OutB = SimB;
        if (Mode == 3)
        {
            OutR = SimR + ErrB * 0.85f;
            OutG = SimG + ErrB * 0.50f;
        }
        else
        {
            OutR = SimR + ErrR * 0.55f;
            OutG = SimG + ErrG * 0.55f + ErrR * 0.45f;
            OutB = SimB + (ErrR + ErrG) * 0.85f;
        }
        return FLinearColor(FMath::Clamp(OutR, 0.0f, 1.0f), FMath::Clamp(OutG, 0.0f, 1.0f),
                            FMath::Clamp(OutB, 0.0f, 1.0f), In.A);
    }
}

/** Display options (persisted alongside the campaign). */
namespace DemonDisplay
{
    constexpr int32 ResolutionCount = 5;
    constexpr int32 WindowModeCount = 3;
    constexpr int32 QualityCount = 4;
    constexpr float MinFOV = 75.0f;
    constexpr float MaxFOV = 110.0f;
    /** World PPV exposure bias (build_unreal.py); brightness 100% keeps it,
     *  while the in-game Brightness slider offsets it on the active camera. */
    constexpr float BaseExposureBias = -0.90f;

    inline FIntPoint ResolutionAt(int32 Index)
    {
        switch (FMath::Clamp(Index, 0, ResolutionCount - 1))
        {
        case 0: return FIntPoint(1280, 720);
        case 1: return FIntPoint(1600, 900);
        case 2: return FIntPoint(1920, 1080);
        case 3: return FIntPoint(2560, 1440);
        default: return FIntPoint(3840, 2160);
        }
    }

    inline FString ResolutionLabel(int32 Index)
    {
        const FIntPoint R = ResolutionAt(Index);
        return FString::Printf(TEXT("%d x %d"), R.X, R.Y);
    }

    inline const TCHAR* WindowModeLabel(int32 Mode)
    {
        if (Mode <= 0)
        {
            return TEXT("WINDOWED");
        }
        if (Mode == 1)
        {
            return TEXT("BORDERLESS");
        }
        return TEXT("FULLSCREEN");
    }

    inline const TCHAR* QualityLabel(int32 Quality)
    {
        switch (FMath::Clamp(Quality, 0, QualityCount - 1))
        {
        case 0: return TEXT("LOW");
        case 1: return TEXT("MEDIUM");
        case 2: return TEXT("HIGH");
        default: return TEXT("EPIC");
        }
    }
}

/** Neon Neko collectibles: two lucky-cat statues per district (16 total). */
namespace DemonCollectible
{
    inline constexpr int32 Zones = 8;
    inline constexpr int32 PerZone = 2;
    inline constexpr int32 Count = Zones * PerZone;
    inline constexpr int32 RewardMoney = 250;
    inline constexpr int32 RewardXP = 25;
    inline constexpr int32 CompleteBonusMoney = 2000;
    inline constexpr int32 CompleteBonusXP = 500;

    inline FString KeyFor(int32 Zone, int32 Index)
    {
        return FString::Printf(TEXT("%d.%d"), Zone, Index);
    }

    /** Deterministic world offset (cm) from a district centre for a collectible. */
    inline FVector2D OffsetCm(int32 Zone, int32 Index)
    {
        // Slightly different spots per district so the two statues do not sit
        // on top of the fountain, statue, flagship shop or pagoda.
        static const FVector2D Offsets[Zones][PerZone] = {
            {FVector2D(-7600.0f, -5600.0f), FVector2D(9200.0f, 6800.0f)},
            {FVector2D(-9000.0f, 7200.0f), FVector2D(8600.0f, -6200.0f)},
            {FVector2D(-8200.0f, -7000.0f), FVector2D(9400.0f, 5200.0f)},
            {FVector2D(-6800.0f, 6400.0f), FVector2D(7600.0f, -7600.0f)},
            {FVector2D(-9400.0f, 5000.0f), FVector2D(7200.0f, 7400.0f)},
            {FVector2D(-7200.0f, -6800.0f), FVector2D(8800.0f, 5400.0f)},
            {FVector2D(-8600.0f, 6200.0f), FVector2D(9600.0f, -5800.0f)},
            {FVector2D(-7800.0f, 7000.0f), FVector2D(8400.0f, -7000.0f)},
        };
        const int32 Z = FMath::Clamp(Zone - 1, 0, Zones - 1);
        const int32 I = FMath::Clamp(Index, 0, PerZone - 1);
        return Offsets[Z][I];
    }
}

/** Dynamic free-roam street events that appear on a timer while exploring. */
namespace DemonStreetEvent
{
    enum EType : int32
    {
        None = 0,
        Stash = 1,      // reach a glowing stash crate
        Bounty = 2,     // eliminate a hostile target
        NeonRush = 3,   // hit three checkpoints in order
        HotWheels = 4,  // reach the drop-off in a vehicle
        Vault = 5       // hold the zone to crack a vault (6 s)
    };

    inline constexpr int32 TypeCount = 5;
    inline constexpr int32 RushCheckpoints = 3;

    inline const TCHAR* NameForType(int32 Type)
    {
        switch (Type)
        {
        case Stash: return TEXT("STASH DROP");
        case Bounty: return TEXT("BOUNTY");
        case NeonRush: return TEXT("NEON RUSH");
        case HotWheels: return TEXT("HOT WHEELS");
        case Vault: return TEXT("VAULT CRACK");
        default: return TEXT("STREET EVENT");
        }
    }

    inline const TCHAR* TagForType(int32 Type)
    {
        switch (Type)
        {
        case Stash: return TEXT("stash");
        case Bounty: return TEXT("bounty");
        case NeonRush: return TEXT("rush");
        case HotWheels: return TEXT("hotwheels");
        case Vault: return TEXT("vault");
        default: return TEXT("none");
        }
    }

    inline int32 RewardMoney(int32 Type)
    {
        switch (Type)
        {
        case Stash: return 700;
        case Bounty: return 1200;
        case NeonRush: return 1000;
        case HotWheels: return 1100;
        case Vault: return 1400;
        default: return 0;
        }
    }

    inline int32 RewardXP(int32 Type)
    {
        switch (Type)
        {
        case Stash: return 35;
        case Bounty: return 60;
        case NeonRush: return 50;
        case HotWheels: return 55;
        case Vault: return 70;
        default: return 0;
        }
    }

    inline float DurationSeconds(int32 Type)
    {
        switch (Type)
        {
        case Stash: return 55.0f;
        case Bounty: return 90.0f;
        case NeonRush: return 60.0f;
        case HotWheels: return 70.0f;
        case Vault: return 65.0f;
        default: return 0.0f;
        }
    }
}

/** District schedules (v1.27.0): time-of-day nightlife windows and
 *  per-district traffic pace driven by ADemonWeather::GetDayPhase().
 *  Phase 0.00 golden hour, 0.25 night, 0.50 dawn, 0.75 noon. */
namespace DemonDistrictSchedule
{
    inline constexpr int32 Count = 8;

    struct FDef
    {
        const TCHAR* NightlifeName;
        float OpenPhase;
        float ClosePhase;
        float NightTraffic;
        float RushTraffic;
        float NormalTraffic;
    };

    inline const FDef& Def(int32 District)
    {
        static const FDef Defs[Count] = {
            {TEXT("NIGHT MARKET"), 0.18f, 0.34f, 1000.0f, 1300.0f, 1150.0f},
            {TEXT("IZAKAYA ROW"), 0.20f, 0.36f, 900.0f, 1150.0f, 1000.0f},
            {TEXT("STREET MEET"), 0.22f, 0.38f, 1150.0f, 1350.0f, 1200.0f},
            {TEXT("ROOFTOP LOUNGE"), 0.19f, 0.33f, 950.0f, 1250.0f, 1100.0f},
            {TEXT("DOCK PARTY"), 0.18f, 0.35f, 900.0f, 1100.0f, 1000.0f},
            {TEXT("ONSEN HOUR"), 0.17f, 0.32f, 850.0f, 1050.0f, 950.0f},
            {TEXT("SYNTHWAVE CLUB"), 0.21f, 0.39f, 1050.0f, 1300.0f, 1150.0f},
            {TEXT("LAST CALL"), 0.23f, 0.37f, 1000.0f, 1250.0f, 1100.0f},
        };
        return Defs[FMath::Clamp(District - 1, 0, Count - 1)];
    }

    inline bool IsNightPhase(float Phase)
    {
        return Phase >= 0.18f && Phase < 0.36f;
    }

    inline bool IsRushPhase(float Phase)
    {
        return Phase < 0.10f || (Phase >= 0.45f && Phase < 0.55f);
    }

    inline bool NightlifeOpen(int32 District, float Phase)
    {
        const FDef& D = Def(District);
        if (D.OpenPhase <= D.ClosePhase)
        {
            return Phase >= D.OpenPhase && Phase < D.ClosePhase;
        }
        return Phase >= D.OpenPhase || Phase < D.ClosePhase;
    }

    inline float TrafficCapFor(int32 District, float Phase)
    {
        const FDef& D = Def(District);
        if (IsRushPhase(Phase))
        {
            return D.RushTraffic;
        }
        if (IsNightPhase(Phase))
        {
            return D.NightTraffic;
        }
        return D.NormalTraffic;
    }

    inline const TCHAR* PhaseLabel(float Phase)
    {
        if (IsNightPhase(Phase)) return TEXT("NIGHT");
        if (IsRushPhase(Phase)) return TEXT("RUSH HOUR");
        if (Phase >= 0.36f && Phase < 0.45f) return TEXT("DAWN");
        return TEXT("DAY");
    }
}

/** Passive-income properties sold from the Pause -> PROPERTIES screen. */
namespace DemonProperty
{
    inline constexpr int32 Count = 3;
    inline constexpr int32 IncomeIntervalSeconds = 60;

    struct FDef
    {
        const TCHAR* Name;
        const TCHAR* District;
        int32 Price;
        int32 IncomePerMinute;
    };

    inline const FDef& Def(int32 Index)
    {
        static const FDef Defs[Count] = {
            {TEXT("NEON LOFT"), TEXT("NEO-KYOTO"), 4000, 150},
            {TEXT("DOCKSIDE GARAGE"), TEXT("COASTAL HEIST"), 7500, 300},
            {TEXT("SKYLINE PENTHOUSE"), TEXT("CORPORATE ESPIONAGE"), 12000, 550},
        };
        return Defs[FMath::Clamp(Index, 0, Count - 1)];
    }

    inline int32 IncomeForOwned(const TArray<int32>& Owned)
    {
        int32 Total = 0;
        for (int32 Idx : Owned)
        {
            if (Idx >= 0 && Idx < Count)
            {
                Total += Def(Idx).IncomePerMinute;
            }
        }
        return Total;
    }
}

/** Mission replay rules: 50% rewards, S/A/B/C time ranks and best-time records. */
namespace DemonReplay
{
    inline constexpr float RewardScale = 0.5f;

    inline const TCHAR* RankForSeconds(float Seconds)
    {
        if (Seconds <= 90.0f) return TEXT("S");
        if (Seconds <= 180.0f) return TEXT("A");
        if (Seconds <= 360.0f) return TEXT("B");
        return TEXT("C");
    }

    inline int32 RewardMoney(int32 BaseMoney)
    {
        return FMath::Max(100, FMath::RoundToInt(BaseMoney * RewardScale));
    }

    inline int32 RewardXP(int32 BaseXP)
    {
        return FMath::Max(10, FMath::RoundToInt(BaseXP * RewardScale));
    }

    inline FString FormatTime(float Seconds)
    {
        const int32 Mins = (int32)(Seconds / 60.0f);
        const float Rem = Seconds - Mins * 60.0f;
        if (Mins > 0)
        {
            return FString::Printf(TEXT("%d:%04.1f"), Mins, Rem);
        }
        return FString::Printf(TEXT("%.1fs"), Rem);
    }
}

/** Chapter / mission campaign state loaded from Content/Data/chapters.json
 *  (written by unreal/chapter_system_unreal.py) with an embedded fallback. */
struct FDemonCampaign
{
    TArray<FDemonChapter> Chapters;
    int32 Money = 0;
    int32 XP = 0;
    int32 WantedLevel = 0;
    int32 UnlockedChapter = 1;
    int32 CurrentChapter = 1;
    TArray<FString> CompletedMissions;
    bool bLoaded = false;
    // Player options (persisted alongside the campaign save).
    float MouseSensitivity = 1.0f;
    float MasterVolume = 1.0f;
    float MusicVolume = 1.0f;
    float SfxVolume = 1.0f;
    int32 Difficulty = 1;        // 0 easy, 1 normal, 2 hard
    bool bInvertY = false;
    bool bToggleAim = false;
    bool bShowHints = true;
    bool bSubtitles = true;
    // Display options (persisted).
    int32 WindowMode = 1;        // 0 windowed, 1 borderless, 2 fullscreen
    int32 ResolutionIndex = 1;   // index into DemonDisplay::ResolutionAt (1600x900 default)
    bool bVSync = false;
    int32 GraphicsQuality = 3;   // 0 low, 1 medium, 2 high, 3 epic
    float FieldOfView = 90.0f;   // 75..110 degrees
    float Brightness = 1.0f;     // 0.6..1.4
    int32 ColorblindMode = 0;    // DemonAccessibility::ColorblindModeCount
    float UIScale = 1.0f;        // 0.8..1.3
    int32 WeatherMode = 1;       // 0 clear, 1 rain (default rain for wet streets)
    // Remappable gameplay keys (one unique key per DemonInput::EAction).
    TArray<FKey> KeyBindings = DemonInput::DefaultBindings();
    TArray<FKey> GamepadBindings = DemonInput::DefaultGamepadBindings();

    // --- Progression & economy (persisted) ---
    int32 OwnedWeaponMask = 1;                 // bit 0 pistol; bits 1-3 SMG/shotgun/rifle
    int32 EquippedWeapon = 0;                  // active slot on the character
    TArray<int32> WeaponAmmo = {12, 0, 0, 0};
    TArray<int32> WeaponReserve = {60, 0, 0, 0};
    int32 VitalLevel = 0;                      // 0..2 -> +25 max health and +25 max armor per rank
    bool bOwnsGarage = false;                  // unlocks vehicle delivery
    float SavedArmor = 50.0f;                  // armor restored on load
    int32 SideJobsCompleted = 0;               // lifetime count of finished side activities
    TArray<FString> CollectiblesFound;          // Neon Neko keys "zone.index" collected
    int32 VehicleEngineLevel = 0;               // 0..2 -> top speed + acceleration
    int32 VehicleHandlingLevel = 0;             // 0..2 -> steering response
    int32 VehicleArmorLevel = 0;                // 0..2 -> max health + damage resistance
    int32 VehiclePaint = 0;                     // 0..4 -> body paint variant
    TMap<FString, float> MissionBestSeconds;    // key "chapter.mission" -> best replay time
    TMap<FString, FString> MissionBestRanks;    // key -> S/A/B/C best rank
    TArray<int32> OwnedProperties;              // indices into DemonProperty::Def

    void LoadChapters()
    {
        Chapters.Reset();
        const FString Path = FPaths::ProjectContentDir() / TEXT("Data/chapters.json");
        FString Text;
        if (FFileHelper::LoadFileToString(Text, *Path))
        {
            TSharedPtr<FJsonObject> RootObj;
            const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
            if (FJsonSerializer::Deserialize(Reader, RootObj) && RootObj.IsValid())
            {
                const TArray<TSharedPtr<FJsonValue>>* ChapterArr = nullptr;
                if (RootObj->TryGetArrayField(TEXT("chapters"), ChapterArr) && ChapterArr)
                {
                    for (const TSharedPtr<FJsonValue>& CV : *ChapterArr)
                    {
                        const TSharedPtr<FJsonObject>* CObjPtr = nullptr;
                        if (!CV->TryGetObject(CObjPtr) || !CObjPtr)
                        {
                            continue;
                        }
                        const TSharedPtr<FJsonObject>& CObj = *CObjPtr;
                        FDemonChapter Ch;
                        double IdNum = 0.0;
                        CObj->TryGetNumberField(TEXT("id"), IdNum);
                        Ch.Id = (int32)IdNum;
                        CObj->TryGetStringField(TEXT("name"), Ch.Name);
                        const TSharedPtr<FJsonObject>* ZoneObj = nullptr;
                        if (CObj->TryGetObjectField(TEXT("zone"), ZoneObj) && ZoneObj)
                        {
                            double ZX = 0.0, ZY = 0.0;
                            (*ZoneObj)->TryGetNumberField(TEXT("x"), ZX);
                            (*ZoneObj)->TryGetNumberField(TEXT("y"), ZY);
                            Ch.ZoneKm = FVector2D((float)ZX, (float)ZY);
                        }
                        const TArray<TSharedPtr<FJsonValue>>* MissionArr = nullptr;
                        if (CObj->TryGetArrayField(TEXT("missions"), MissionArr) && MissionArr)
                        {
                            for (const TSharedPtr<FJsonValue>& MV : *MissionArr)
                            {
                                const TSharedPtr<FJsonObject>* MObjPtr = nullptr;
                                if (!MV->TryGetObject(MObjPtr) || !MObjPtr)
                                {
                                    continue;
                                }
                                const TSharedPtr<FJsonObject>& MObj = *MObjPtr;
                                FDemonMission M;
                                double MId = 0.0;
                                MObj->TryGetNumberField(TEXT("id"), MId);
                                M.Id = (int32)MId;
                                MObj->TryGetStringField(TEXT("title"), M.Title);
                                MObj->TryGetStringField(TEXT("type"), M.Type);
                                const TSharedPtr<FJsonObject>* TgtObj = nullptr;
                                if (MObj->TryGetObjectField(TEXT("target"), TgtObj) && TgtObj)
                                {
                                    double TX = 0.0, TY = 0.0;
                                    (*TgtObj)->TryGetNumberField(TEXT("x"), TX);
                                    (*TgtObj)->TryGetNumberField(TEXT("y"), TY);
                                    M.TargetKm = FVector2D((float)TX, (float)TY);
                                }
                                const TArray<TSharedPtr<FJsonValue>>* CpArr = nullptr;
                                if (MObj->TryGetArrayField(TEXT("checkpoints"), CpArr) && CpArr)
                                {
                                    for (const TSharedPtr<FJsonValue>& CpV : *CpArr)
                                    {
                                        const TSharedPtr<FJsonObject>* CpObjPtr = nullptr;
                                        if (!CpV->TryGetObject(CpObjPtr) || !CpObjPtr)
                                        {
                                            continue;
                                        }
                                        double CX = 0.0, CY = 0.0;
                                        (*CpObjPtr)->TryGetNumberField(TEXT("x"), CX);
                                        (*CpObjPtr)->TryGetNumberField(TEXT("y"), CY);
                                        M.CheckpointsKm.Add(FVector2D((float)CX, (float)CY));
                                    }
                                }
                                double DCount = 1.0;
                                MObj->TryGetNumberField(TEXT("count"), DCount);
                                M.Count = FMath::Max(1, (int32)DCount);
                                const TSharedPtr<FJsonObject>* RewardsObj = nullptr;
                                if (MObj->TryGetObjectField(TEXT("rewards"), RewardsObj) && RewardsObj)
                                {
                                    double MoneyNum = 0.0, XpNum = 0.0;
                                    (*RewardsObj)->TryGetNumberField(TEXT("money"), MoneyNum);
                                    (*RewardsObj)->TryGetNumberField(TEXT("xp"), XpNum);
                                    M.Money = (int32)MoneyNum;
                                    M.XP = (int32)XpNum;
                                }
                                Ch.Missions.Add(M);
                            }
                        }
                        Chapters.Add(Ch);
                    }
                }
            }
        }
        if (Chapters.Num() < 1)
        {
            BuildFallbackChapters();
        }
        bLoaded = true;
    }

    void BuildFallbackChapters()
    {
        Chapters.Reset();
        const TCHAR* Names[8] = {
            TEXT("Neo-Kyoto"), TEXT("Yakuza_Territory"), TEXT("Underground_Racing"),
            TEXT("Corporate_Espionage"), TEXT("Coastal_Heist"), TEXT("Mountain_Retreat"),
            TEXT("Cyber_District"), TEXT("Final_Confrontation")};
        const FVector2D Zones[8] = {
            FVector2D(0.0f, 0.0f), FVector2D(-2.5f, 1.5f), FVector2D(2.5f, 1.5f),
            FVector2D(-2.5f, -1.5f), FVector2D(2.5f, -1.5f), FVector2D(0.0f, 3.5f),
            FVector2D(-3.5f, 0.0f), FVector2D(3.5f, 0.0f)};
        for (int32 i = 0; i < 8; ++i)
        {
            FDemonChapter Ch;
            Ch.Id = i + 1;
            Ch.Name = Names[i];
            Ch.ZoneKm = Zones[i];
            for (int32 m = 1; m <= 4; ++m)
            {
                FDemonMission M;
                M.Id = m;
                M.Title = FString::Printf(TEXT("%s Mission %d"), Names[i], m);
                M.Type = TEXT("reach_location");
                M.TargetKm = Zones[i];
                M.Money = 5000 * m;
                M.XP = 100 * m;
                Ch.Missions.Add(M);
            }
            Chapters.Add(Ch);
        }
    }

    int32 TotalMissions() const
    {
        int32 Total = 0;
        for (const FDemonChapter& Ch : Chapters)
        {
            Total += Ch.Missions.Num();
        }
        return Total;
    }

    const FDemonChapter* FindChapter(int32 ChapterId) const
    {
        for (const FDemonChapter& Ch : Chapters)
        {
            if (Ch.Id == ChapterId)
            {
                return &Ch;
            }
        }
        return nullptr;
    }

    const FDemonMission* FindMission(int32 ChapterId, int32 MissionId) const
    {
        const FDemonChapter* Ch = FindChapter(ChapterId);
        if (!Ch)
        {
            return nullptr;
        }
        for (const FDemonMission& M : Ch->Missions)
        {
            if (M.Id == MissionId)
            {
                return &M;
            }
        }
        return nullptr;
    }

    bool IsChapterComplete(int32 ChapterId) const
    {
        const FDemonChapter* Ch = FindChapter(ChapterId);
        if (!Ch || Ch->Missions.Num() == 0)
        {
            return false;
        }
        for (const FDemonMission& M : Ch->Missions)
        {
            const FString Key = FString::Printf(TEXT("%d.%d"), ChapterId, M.Id);
            if (!CompletedMissions.Contains(Key))
            {
                return false;
            }
        }
        return true;
    }

    bool CompleteMission(int32 ChapterId, int32 MissionId)
    {
        const FDemonMission* Mission = FindMission(ChapterId, MissionId);
        if (!Mission)
        {
            return false;
        }
        const FString Key = FString::Printf(TEXT("%d.%d"), ChapterId, MissionId);
        if (CompletedMissions.Contains(Key))
        {
            return false;
        }
        CompletedMissions.Add(Key);
        Money += Mission->Money;
        XP += Mission->XP;
        CurrentChapter = ChapterId;
        if (IsChapterComplete(ChapterId) && UnlockedChapter <= ChapterId && ChapterId < Chapters.Num())
        {
            UnlockedChapter = ChapterId + 1;
        }
        return true;
    }

    FString GetChapterName(int32 ChapterId) const
    {
        const FDemonChapter* Ch = FindChapter(ChapterId);
        return Ch ? Ch->Name : FString(TEXT("Unknown"));
    }

    FString CurrentObjectiveText() const
    {
        const FDemonChapter* Ch = FindChapter(CurrentChapter);
        if (!Ch)
        {
            return TEXT("No active chapter");
        }
        for (const FDemonMission& M : Ch->Missions)
        {
            const FString Key = FString::Printf(TEXT("%d.%d"), CurrentChapter, M.Id);
            if (!CompletedMissions.Contains(Key))
            {
                return FString::Printf(TEXT("Mission %d: %s [%s] at (%.2f, %.2f) km x%d"),
                    M.Id, *M.Title, *M.Type, M.TargetKm.X, M.TargetKm.Y, M.Count);
            }
        }
        return FString::Printf(TEXT("Chapter %d complete - unlocked chapter %d"), CurrentChapter, UnlockedChapter);
    }
};

/** Reset a campaign to fresh New Game defaults (loads chapters if needed). */
inline void ResetDemonCampaignToDefaults(FDemonCampaign& C)
{
    C.LoadChapters();
    C.Money = 0;
    C.XP = 0;
    C.WantedLevel = 0;
    C.UnlockedChapter = 1;
    C.CurrentChapter = 1;
    C.CompletedMissions.Reset();
    C.MouseSensitivity = 1.0f;
    C.MasterVolume = 1.0f;
    C.MusicVolume = 1.0f;
    C.SfxVolume = 1.0f;
    C.Difficulty = 1;
    C.bInvertY = false;
    C.bToggleAim = false;
    C.bShowHints = true;
    C.bSubtitles = true;
    C.WindowMode = 1;
    C.ResolutionIndex = 1;
    C.bVSync = false;
    C.GraphicsQuality = 3;
    C.FieldOfView = 90.0f;
    C.Brightness = 1.0f;
    C.ColorblindMode = 0;
    C.UIScale = 1.0f;
    C.WeatherMode = 1;
    C.KeyBindings = DemonInput::DefaultBindings();
    C.GamepadBindings = DemonInput::DefaultGamepadBindings();
    C.OwnedWeaponMask = 1;
    C.EquippedWeapon = 0;
    C.WeaponAmmo = {12, 0, 0, 0};
    C.WeaponReserve = {60, 0, 0, 0};
    C.VitalLevel = 0;
    C.bOwnsGarage = false;
    C.SavedArmor = 50.0f;
    C.SideJobsCompleted = 0;
    C.CollectiblesFound.Reset();
    C.VehicleEngineLevel = 0;
    C.VehicleHandlingLevel = 0;
    C.VehicleArmorLevel = 0;
    C.VehiclePaint = 0;
    C.MissionBestSeconds.Reset();
    C.MissionBestRanks.Reset();
    C.OwnedProperties.Reset();
    C.bLoaded = true;
}

/** Black Market catalog shared by the shop menu, purchase logic and tests. */
namespace DemonShop
{
    enum EShopItem : int32
    {
        BuySmg = 0,
        BuyShotgun = 1,
        BuyRifle = 2,
        AmmoRefill = 3,
        ArmorRefill = 4,
        TraumaKit = 5,
        VitalUpgrade = 6,
        GaragePass = 7,
        RequestCar = 8,
        EngineTune = 9,
        HandlingKit = 10,
        ArmorPlating = 11,
        Respray = 12,
        Back = 13,
        Count = 14
    };

    inline constexpr int32 MaxVitalLevel = 2;
    inline constexpr int32 MaxVehicleLevel = 2;
    inline constexpr int32 VehiclePaintCount = 5;
    inline constexpr int32 ResprayPrice = 800;
    inline constexpr int32 SmgPrice = 2500;
    inline constexpr int32 ShotgunPrice = 3200;
    inline constexpr int32 RiflePrice = 5000;
    inline constexpr int32 AmmoRefillPrice = 450;
    inline constexpr int32 ArmorRefillPrice = 750;
    inline constexpr int32 TraumaKitPrice = 600;
    inline constexpr int32 GaragePassPrice = 3000;
    inline constexpr int32 RequestCarPrice = 250;

    inline int32 MaxHealthForLevel(int32 Level)
    {
        return 100 + 25 * FMath::Clamp(Level, 0, MaxVitalLevel);
    }

    inline int32 MaxArmorForLevel(int32 Level)
    {
        return 50 + 25 * FMath::Clamp(Level, 0, MaxVitalLevel);
    }

    inline const TCHAR* PaintName(int32 Index)
    {
        switch (((Index % VehiclePaintCount) + VehiclePaintCount) % VehiclePaintCount)
        {
        case 0: return TEXT("CRIMSON");
        case 1: return TEXT("MIDNIGHT BLUE");
        case 2: return TEXT("SOLAR YELLOW");
        case 3: return TEXT("PEARL WHITE");
        default: return TEXT("NEON GREEN");
        }
    }

    inline int32 VehicleUpgradePrice(int32 Level, int32 BasePrice)
    {
        return Level >= MaxVehicleLevel ? 0 : BasePrice + FMath::Clamp(Level, 0, MaxVehicleLevel) * 2500;
    }

    inline int32 PriceForItem(int32 Item, const FDemonCampaign& C)
    {
        switch (Item)
        {
        case BuySmg: return SmgPrice;
        case BuyShotgun: return ShotgunPrice;
        case BuyRifle: return RiflePrice;
        case AmmoRefill: return AmmoRefillPrice;
        case ArmorRefill: return ArmorRefillPrice;
        case TraumaKit: return TraumaKitPrice;
        case VitalUpgrade: return C.VitalLevel >= MaxVitalLevel ? 0 : 4000 + C.VitalLevel * 4000;
        case GaragePass: return C.bOwnsGarage ? 0 : GaragePassPrice;
        case RequestCar: return C.bOwnsGarage ? (C.OwnedProperties.Contains(1) ? 0 : RequestCarPrice) : 0;
        case EngineTune: return VehicleUpgradePrice(C.VehicleEngineLevel, 3500);
        case HandlingKit: return VehicleUpgradePrice(C.VehicleHandlingLevel, 3000);
        case ArmorPlating: return VehicleUpgradePrice(C.VehicleArmorLevel, 2500);
        case Respray: return ResprayPrice;
        default: return 0;
        }
    }
}

/** Repeatable side activities catalog shared by the side jobs menu, HUD and tests. */
namespace DemonSideJob
{
    enum EKind : int32
    {
        None = 0,
        Taxi = 1,
        Courier = 2,
        StreetRace = 3,
        HitContract = 4,
        Rampage = 5
    };

    inline constexpr int32 JobCount = 5;

    inline int32 KindForItem(int32 Item)
    {
        return (Item >= 0 && Item < JobCount) ? (Item + 1) : 0;
    }

    inline const TCHAR* NameForKind(int32 Kind)
    {
        switch (Kind)
        {
        case Taxi: return TEXT("TAXI RUN");
        case Courier: return TEXT("COURIER RUN");
        case StreetRace: return TEXT("STREET RACE");
        case HitContract: return TEXT("HIT CONTRACT");
        case Rampage: return TEXT("RAMPAGE");
        default: return TEXT("NONE");
        }
    }

    inline int32 RewardMoney(int32 Kind)
    {
        switch (Kind)
        {
        case Taxi: return 1200;
        case Courier: return 900;
        case StreetRace: return 2500;
        case HitContract: return 3000;
        case Rampage: return 2200;
        default: return 0;
        }
    }

    inline int32 RewardXP(int32 Kind)
    {
        switch (Kind)
        {
        case Taxi: return 80;
        case Courier: return 60;
        case StreetRace: return 150;
        case HitContract: return 200;
        case Rampage: return 180;
        default: return 0;
        }
    }
}

/** Armor absorbs 60% of incoming damage until depleted. */
inline void ApplyDemonDamage(float& Health, float& Armor, float Damage)
{
    const float Absorbed = FMath::Min(Armor, Damage * 0.6f);
    Armor -= Absorbed;
    Health -= (Damage - Absorbed);
}

/** Difficulty tuning applied to incoming player damage and enemy accuracy. */
inline float DemonDifficultyDamageScale(int32 Difficulty)
{
    return Difficulty <= 0 ? 0.65f : (Difficulty >= 2 ? 1.35f : 1.0f);
}

inline float DemonDifficultyAccuracyScale(int32 Difficulty)
{
    return Difficulty <= 0 ? 0.85f : (Difficulty >= 2 ? 1.12f : 1.0f);
}

/** Runtime progress of the active mission, driven by the objective type. */
struct FDemonMissionTracker
{
    FString Type;
    int32 CountNeeded = 1;
    float InteractRange = 350.0f;
    float TimeLimit = 45.0f;   // escape_timer
    float HoldTime = 8.0f;     // defend_area
    float Elapsed = 0.0f;
    float Timer = 0.0f;
    int32 Progress = 0;
    int32 NextCheckpoint = 0;
    bool bStarted = false;
    bool bCompleted = false;
    FVector2D TargetPos = FVector2D(0.0f, 0.0f);
    TArray<FVector2D> Checkpoints;
    TArray<bool> Visited;

    void Configure(const FDemonMission& Mission)
    {
        Type = Mission.Type;
        CountNeeded = FMath::Max(1, Mission.Count);
        Elapsed = 0.0f;
        Timer = 0.0f;
        Progress = 0;
        NextCheckpoint = 0;
        bStarted = false;
        bCompleted = false;
        TargetPos = Mission.TargetKm * DemonWorld::CmPerKm;
        Checkpoints.Reset();
        for (const FVector2D& Km : Mission.CheckpointsKm)
        {
            Checkpoints.Add(Km * DemonWorld::CmPerKm);
        }
        // gather_intel spawns data nodes around the target if the data file has
        // no explicit checkpoint list.
        if (Type == TEXT("gather_intel") && Checkpoints.Num() < CountNeeded)
        {
            static const FVector2D Offsets[4] = {
                FVector2D(0.0f, 0.0f), FVector2D(2200.0f, 1400.0f),
                FVector2D(-1400.0f, 2400.0f), FVector2D(2600.0f, -1800.0f)};
            const int32 Existing = Checkpoints.Num();
            for (int32 i = Existing; i < CountNeeded && i < 4; ++i)
            {
                Checkpoints.Add(TargetPos + Offsets[i]);
            }
        }
        Visited.Init(false, Checkpoints.Num());
    }

    /** Next uncollected gather_intel node (or last known point). */
    FVector2D NextGatherPoint() const
    {
        for (int32 i = 0; i < Checkpoints.Num(); ++i)
        {
            if (!Visited.IsValidIndex(i) || !Visited[i])
            {
                return Checkpoints[i];
            }
        }
        return Checkpoints.Num() > 0 ? Checkpoints.Last() : TargetPos;
    }

    /** Advance one frame; returns true on the frame the mission completes. */
    bool Update(float Dt, const FVector2D& PlayerPos, const FVector2D& MarkerPos,
                bool bInteract, int32 KillsDelta, bool bInVehicle = false)
    {
        if (bCompleted)
        {
            return false;
        }
        Elapsed += Dt;
        const float Dist = FVector2D::Distance(PlayerPos, MarkerPos);

        if (Type == TEXT("reach_location") || Type == TEXT("pickup_item"))
        {
            if (Dist <= InteractRange)
            {
                Progress = CountNeeded;
                bCompleted = true;
            }
        }
        else if (Type == TEXT("deliver_vehicle"))
        {
            if (bInVehicle && Dist <= FMath::Max(InteractRange, 650.0f))
            {
                Progress = CountNeeded;
                bCompleted = true;
            }
            else
            {
                Progress = 0;
            }
        }
        else if (Type == TEXT("gather_intel"))
        {
            if (Visited.Num() != Checkpoints.Num())
            {
                Visited.Init(false, Checkpoints.Num());
            }
            for (int32 i = 0; i < Checkpoints.Num(); ++i)
            {
                if (!Visited[i] && FVector2D::Distance(PlayerPos, Checkpoints[i]) <= InteractRange)
                {
                    Visited[i] = true;
                }
            }
            int32 Got = 0;
            for (bool bSeen : Visited)
            {
                if (bSeen)
                {
                    ++Got;
                }
            }
            Progress = Got;
            if (Checkpoints.Num() > 0 && Got >= Checkpoints.Num())
            {
                Progress = Checkpoints.Num();
                bCompleted = true;
            }
        }
        else if (Type == TEXT("hack_terminal"))
        {
            if (Dist <= InteractRange && bInteract)
            {
                Progress = FMath::Min(CountNeeded, Progress + 1);
                if (Progress >= CountNeeded)
                {
                    bCompleted = true;
                }
            }
        }
        else if (Type == TEXT("race"))
        {
            if (Checkpoints.Num() == 0)
            {
                Checkpoints.Add(MarkerPos);
                Checkpoints.Add(MarkerPos + FVector2D(40000.0f, 0.0f));
                Checkpoints.Add(MarkerPos + FVector2D(0.0f, 40000.0f));
                Checkpoints.Add(MarkerPos);
            }
            if (NextCheckpoint < Checkpoints.Num() &&
                FVector2D::Distance(PlayerPos, Checkpoints[NextCheckpoint]) <= 600.0f)
            {
                ++NextCheckpoint;
                Progress = FMath::Min(NextCheckpoint, CountNeeded);
                if (NextCheckpoint >= Checkpoints.Num())
                {
                    bCompleted = true;
                }
            }
        }
        else if (Type == TEXT("defeat_enemies") || Type == TEXT("defeat_boss"))
        {
            if (KillsDelta > 0)
            {
                Progress = FMath::Min(CountNeeded, Progress + KillsDelta);
                if (Progress >= CountNeeded)
                {
                    bCompleted = true;
                }
            }
        }
        else if (Type == TEXT("escape_timer"))
        {
            if (!bStarted)
            {
                bStarted = true;
                Timer = TimeLimit;
            }
            Timer -= Dt;
            if (Dist <= InteractRange)
            {
                Progress = CountNeeded;
                bCompleted = true;
            }
            else if (Timer <= 0.0f)
            {
                bStarted = false;  // timed out: restart the countdown
                Timer = TimeLimit;
            }
        }
        else if (Type == TEXT("defend_area"))
        {
            if (Dist <= 800.0f)
            {
                Timer += Dt;
            }
            else
            {
                Timer = 0.0f;
            }
            Progress = FMath::Min((int32)Timer, CountNeeded);
            if (Timer >= HoldTime)
            {
                Progress = CountNeeded;
                bCompleted = true;
            }
        }
        else
        {
            if (Dist <= InteractRange)
            {
                bCompleted = true;
            }
        }
        return bCompleted;
    }

    FString ProgressText() const
    {
        if (bCompleted)
        {
            return TEXT("complete");
        }
        if (Type == TEXT("reach_location") || Type == TEXT("pickup_item"))
        {
            return TEXT("travel to the marker");
        }
        if (Type == TEXT("deliver_vehicle"))
        {
            return TEXT("deliver the vehicle to the marker (arrive driving)");
        }
        if (Type == TEXT("gather_intel"))
        {
            return FString::Printf(TEXT("collect intel %d/%d"), Progress, Checkpoints.Num());
        }
        if (Type == TEXT("hack_terminal"))
        {
            return FString::Printf(TEXT("hack %d/%d (press F at the marker)"), Progress, CountNeeded);
        }
        if (Type == TEXT("race"))
        {
            const int32 Total = Checkpoints.Num() > 0 ? Checkpoints.Num() : 4;
            return FString::Printf(TEXT("checkpoints %d/%d"), NextCheckpoint, Total);
        }
        if (Type == TEXT("defeat_enemies") || Type == TEXT("defeat_boss"))
        {
            return FString::Printf(TEXT("eliminate %d/%d"), Progress, CountNeeded);
        }
        if (Type == TEXT("escape_timer"))
        {
            return FString::Printf(TEXT("reach the marker: %.0fs left"), FMath::Max(0.0f, Timer));
        }
        if (Type == TEXT("defend_area"))
        {
            return FString::Printf(TEXT("hold the area %.1f / %.0fs"), Timer, HoldTime);
        }
        return Type;
    }
};

/** Coarse grid navigation with A* pathfinding (obstacle-aware NPC routing). */
struct FDemonNavGrid
{
    int32 Cols = 0;
    int32 Rows = 0;
    float HalfExtentCm = DemonWorld::HalfMapCm;
    TArray<uint8> Blocked;
    int32 BlockedCount = 0;

    void Build(int32 InCols, int32 InRows, float InHalfExtentCm)
    {
        Cols = FMath::Max(1, InCols);
        Rows = FMath::Max(1, InRows);
        HalfExtentCm = InHalfExtentCm;
        Blocked.Init(0, Cols * Rows);
        BlockedCount = 0;
    }

    float CellSizeCm() const
    {
        return (2.0f * HalfExtentCm) / FMath::Max(1, Cols);
    }

    bool WorldToCell(const FVector2D& P, int32& OutX, int32& OutY) const
    {
        const float Cs = CellSizeCm();
        OutX = FMath::Clamp((int32)FMath::FloorToFloat((P.X + HalfExtentCm) / Cs), 0, Cols - 1);
        OutY = FMath::Clamp((int32)FMath::FloorToFloat((P.Y + HalfExtentCm) / Cs), 0, Rows - 1);
        return FMath::Abs(P.X) <= HalfExtentCm && FMath::Abs(P.Y) <= HalfExtentCm;
    }

    FVector2D CellCenter(int32 X, int32 Y) const
    {
        const float Cs = CellSizeCm();
        return FVector2D(-HalfExtentCm + (X + 0.5f) * Cs, -HalfExtentCm + (Y + 0.5f) * Cs);
    }

    void SetBlocked(int32 X, int32 Y, bool bBlocked)
    {
        if (X < 0 || Y < 0 || X >= Cols || Y >= Rows)
        {
            return;
        }
        const int32 I = Y * Cols + X;
        if ((Blocked[I] != 0) != bBlocked)
        {
            Blocked[I] = bBlocked ? 1 : 0;
            BlockedCount += bBlocked ? 1 : -1;
        }
    }

    bool IsBlockedCell(int32 X, int32 Y) const
    {
        if (X < 0 || Y < 0 || X >= Cols || Y >= Rows)
        {
            return true;
        }
        return Blocked[Y * Cols + X] != 0;
    }

    /** True when the straight segment A->B crosses only open cells. */
    bool LineClear(const FVector2D& A, const FVector2D& B) const
    {
        int32 Ax, Ay, Bx, By;
        WorldToCell(A, Ax, Ay);
        WorldToCell(B, Bx, By);
        const int32 Steps = 2 * FMath::Max(FMath::Abs(Bx - Ax), FMath::Abs(By - Ay)) + 1;
        for (int32 i = 1; i < Steps; ++i)
        {
            const float T = (float)i / (float)Steps;
            const FVector2D P = FMath::Lerp(A, B, T);
            int32 Cx, Cy;
            WorldToCell(P, Cx, Cy);
            if ((Cx == Ax && Cy == Ay) || (Cx == Bx && Cy == By))
            {
                continue;
            }
            if (IsBlockedCell(Cx, Cy))
            {
                return false;
            }
        }
        return true;
    }

    /** A* from Start to Goal; OutPath holds waypoints (excluding Start). */
    bool FindPath(const FVector2D& Start, const FVector2D& Goal, TArray<FVector2D>& OutPath) const
    {
        OutPath.Reset();
        if (Cols <= 0 || Rows <= 0 || Blocked.Num() != Cols * Rows)
        {
            return false;
        }
        int32 SX, SY, GX, GY;
        WorldToCell(Start, SX, SY);
        WorldToCell(Goal, GX, GY);
        if (SX == GX && SY == GY)
        {
            OutPath.Add(Goal);
            return true;
        }
        const int32 Num = Cols * Rows;
        TArray<float> GScore;
        GScore.Init(TNumericLimits<float>::Max(), Num);
        TArray<int32> Came;
        Came.Init(-1, Num);
        TArray<float> FScore;
        FScore.Init(TNumericLimits<float>::Max(), Num);
        TArray<uint8> Closed;
        Closed.Init(0, Num);
        TArray<int32> Open;
        const int32 StartIdx = SY * Cols + SX;
        GScore[StartIdx] = 0.0f;
        FScore[StartIdx] = FVector2D::Distance(FVector2D(SX, SY), FVector2D(GX, GY));
        Open.Add(StartIdx);

        auto Passable = [this, SX, SY, GX, GY](int32 X, int32 Y) -> bool
        {
            if (X < 0 || Y < 0 || X >= Cols || Y >= Rows)
            {
                return false;
            }
            if ((X == SX && Y == SY) || (X == GX && Y == GY))
            {
                return true;   // allow start/goal even when their cell is blocked
            }
            return !IsBlockedCell(X, Y);
        };

        static const int32 DX[8] = {1, -1, 0, 0, 1, 1, -1, -1};
        static const int32 DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};

        while (Open.Num() > 0)
        {
            int32 BestPos = 0;
            for (int32 i = 1; i < Open.Num(); ++i)
            {
                if (FScore[Open[i]] < FScore[Open[BestPos]])
                {
                    BestPos = i;
                }
            }
            const int32 Current = Open[BestPos];
            Open.RemoveAtSwap(BestPos);
            if (Closed[Current])
            {
                continue;
            }
            Closed[Current] = 1;
            const int32 CX = Current % Cols;
            const int32 CY = Current / Cols;
            if (CX == GX && CY == GY)
            {
                // Reconstruct the cell chain, then string-pull for smooth moves.
                TArray<int32> Cells;
                for (int32 C = Current; C != -1; C = Came[C])
                {
                    Cells.Add(C);
                }
                TArray<FVector2D> Raw;
                for (int32 i = Cells.Num() - 2; i >= 0; --i)
                {
                    Raw.Add(CellCenter(Cells[i] % Cols, Cells[i] / Cols));
                }
                Raw.Add(Goal);
                FVector2D Anchor = Start;
                int32 Index = 0;
                while (Index < Raw.Num())
                {
                    int32 Farthest = Index;
                    for (int32 j = Raw.Num() - 1; j >= Index; --j)
                    {
                        if (LineClear(Anchor, Raw[j]))
                        {
                            Farthest = j;
                            break;
                        }
                    }
                    OutPath.Add(Raw[Farthest]);
                    Anchor = Raw[Farthest];
                    Index = Farthest + 1;
                }
                return true;
            }
            for (int32 d = 0; d < 8; ++d)
            {
                const int32 NX = CX + DX[d];
                const int32 NY = CY + DY[d];
                if (!Passable(NX, NY))
                {
                    continue;
                }
                if (d >= 4 && (!Passable(CX + DX[d], CY) || !Passable(CX, CY + DY[d])))
                {
                    continue;   // no diagonal corner cutting
                }
                const int32 N = NY * Cols + NX;
                if (Closed[N])
                {
                    continue;
                }
                const float Step = (d < 4) ? 1.0f : 1.41421356f;
                const float Tentative = GScore[Current] + Step;
                if (Tentative < GScore[N])
                {
                    GScore[N] = Tentative;
                    Came[N] = Current;
                    FScore[N] = Tentative + FVector2D::Distance(FVector2D(NX, NY), FVector2D(GX, GY));
                    Open.Add(N);
                }
            }
        }
        return false;
    }
};

/** Per-slot weapon balance table shared by ADemonCharacter, the HUD and tests. */
struct FDemonWeaponSpec
{
    const TCHAR* Name = TEXT("PISTOL");
    int32 MagSize = 12;
    int32 StartReserve = 60;
    int32 MaxReserve = 120;
    float Damage = 35.0f;       // per pellet
    float FireInterval = 0.18f;
    float ReloadTime = 1.2f;
    int32 Pellets = 1;
    float SpreadDeg = 0.35f;
    float MaxRange = 8000.0f;
    bool bAuto = false;
    float VisualScaleX = 0.24f;
    float VisualScaleY = 0.07f;
    float VisualScaleZ = 0.12f;
    const TCHAR* MaterialName = TEXT("M_Shoes");
};

inline int32 DemonWeaponCount()
{
    return 4;
}

inline FDemonWeaponSpec GetDemonWeaponSpec(int32 Index)
{
    FDemonWeaponSpec S;
    if (Index == 1)
    {
        S.Name = TEXT("SMG"); S.MagSize = 30; S.StartReserve = 120; S.MaxReserve = 240;
        S.Damage = 18.0f; S.FireInterval = 0.075f; S.ReloadTime = 1.5f; S.Pellets = 1;
        S.SpreadDeg = 1.55f; S.MaxRange = 7000.0f; S.bAuto = true;
        S.VisualScaleX = 0.40f; S.VisualScaleY = 0.08f; S.VisualScaleZ = 0.15f;
        S.MaterialName = TEXT("M_Metal");
    }
    else if (Index == 2)
    {
        S.Name = TEXT("SHOTGUN"); S.MagSize = 6; S.StartReserve = 24; S.MaxReserve = 48;
        S.Damage = 14.0f; S.FireInterval = 0.72f; S.ReloadTime = 1.9f; S.Pellets = 7;
        S.SpreadDeg = 4.8f; S.MaxRange = 2800.0f; S.bAuto = false;
        S.VisualScaleX = 0.66f; S.VisualScaleY = 0.09f; S.VisualScaleZ = 0.13f;
        S.MaterialName = TEXT("M_Metal");
    }
    else if (Index == 3)
    {
        S.Name = TEXT("RIFLE"); S.MagSize = 5; S.StartReserve = 20; S.MaxReserve = 40;
        S.Damage = 66.0f; S.FireInterval = 0.46f; S.ReloadTime = 2.05f; S.Pellets = 1;
        S.SpreadDeg = 0.5f; S.MaxRange = 14000.0f; S.bAuto = false;
        S.VisualScaleX = 0.88f; S.VisualScaleY = 0.07f; S.VisualScaleZ = 0.10f;
        S.MaterialName = TEXT("M_Metal");
    }
    return S;
}

/** Pistol state shared by ADemonCharacter and the automation tests. */
struct FDemonWeaponState
{
    int32 Ammo = 12;
    int32 MagSize = 12;
    int32 Reserve = 60;
    float FireInterval = 0.18f;
    float ReloadTime = 1.2f;
    float Cooldown = 0.0f;
    float ReloadTimer = 0.0f;
    bool bReloading = false;

    void Tick(float Dt)
    {
        Cooldown = FMath::Max(0.0f, Cooldown - Dt);
        if (bReloading)
        {
            ReloadTimer -= Dt;
            if (ReloadTimer <= 0.0f)
            {
                const int32 Take = FMath::Min(MagSize - Ammo, Reserve);
                Ammo += Take;
                Reserve -= Take;
                bReloading = false;
                ReloadTimer = 0.0f;
            }
        }
    }

    bool CanFire() const
    {
        return !bReloading && Cooldown <= 0.0f && Ammo > 0;
    }

    bool Fire()
    {
        if (!CanFire())
        {
            return false;
        }
        --Ammo;
        Cooldown = FireInterval;
        return true;
    }

    bool StartReload()
    {
        if (bReloading || Ammo >= MagSize || Reserve <= 0)
        {
            return false;
        }
        bReloading = true;
        ReloadTimer = ReloadTime;
        return true;
    }
};

inline void InitDemonWeaponState(FDemonWeaponState& W, const FDemonWeaponSpec& S)
{
    W = FDemonWeaponState();
    W.Ammo = S.MagSize;
    W.MagSize = S.MagSize;
    W.Reserve = S.StartReserve;
    W.FireInterval = S.FireInterval;
    W.ReloadTime = S.ReloadTime;
}

inline int32 DemonWeaponAddAmmo(FDemonWeaponState& W, const FDemonWeaponSpec& S, int32 Amount)
{
    const int32 Before = W.Reserve;
    W.Reserve = FMath::Clamp(W.Reserve + FMath::Max(0, Amount), 0, S.MaxReserve);
    return W.Reserve - Before;
}

/** Lateral grip: keep Forward velocity, keep (1 - Grip) of sideways velocity. */
inline FVector2D DemonGripVelocity(const FVector2D& Velocity, float YawRad, float Grip)
{
    const FVector2D Fwd(FMath::Cos(YawRad), FMath::Sin(YawRad));
    const FVector2D Right(-Fwd.Y, Fwd.X);
    const float Forward = FVector2D::DotProduct(Velocity, Fwd);
    const float Lateral = FVector2D::DotProduct(Velocity, Right);
    return Fwd * Forward + Right * (Lateral * (1.0f - FMath::Clamp(Grip, 0.0f, 1.0f)));
}

/** Persistence: campaign snapshot as JSON (Saved/DemonsSave.json). */
inline constexpr int32 DemonSaveVersion = 11;

inline FString DemonSaveBackupPath(const FString& Path)
{
    return Path + TEXT(".bak");
}

/** Clamp/clean values loaded from disk or passed to save so a corrupt or
 *  hand-edited save can never poison money, unlocks, settings or mission keys. */
inline void SanitizeDemonCampaign(FDemonCampaign& C)
{
    const int32 ChapterCount = FMath::Max(1, C.Chapters.Num() > 0 ? C.Chapters.Num() : 8);
    C.Money = FMath::Clamp(C.Money, 0, 999999999);
    C.XP = FMath::Clamp(C.XP, 0, 999999999);
    C.WantedLevel = FMath::Clamp(C.WantedLevel, 0, 5);
    C.UnlockedChapter = FMath::Clamp(C.UnlockedChapter, 1, ChapterCount);
    C.CurrentChapter = FMath::Clamp(C.CurrentChapter, 1, C.UnlockedChapter);
    C.MouseSensitivity = FMath::Clamp(C.MouseSensitivity, 0.4f, 2.0f);
    C.MasterVolume = FMath::Clamp(C.MasterVolume, 0.0f, 1.0f);
    C.MusicVolume = FMath::Clamp(C.MusicVolume, 0.0f, 1.0f);
    C.SfxVolume = FMath::Clamp(C.SfxVolume, 0.0f, 1.0f);
    C.Difficulty = FMath::Clamp(C.Difficulty, 0, 2);
    C.WindowMode = FMath::Clamp(C.WindowMode, 0, DemonDisplay::WindowModeCount - 1);
    C.ResolutionIndex = FMath::Clamp(C.ResolutionIndex, 0, DemonDisplay::ResolutionCount - 1);
    C.GraphicsQuality = FMath::Clamp(C.GraphicsQuality, 0, DemonDisplay::QualityCount - 1);
    if (!FMath::IsFinite(C.FieldOfView))
    {
        C.FieldOfView = 90.0f;
    }
    C.FieldOfView = FMath::Clamp(C.FieldOfView, DemonDisplay::MinFOV, DemonDisplay::MaxFOV);
    if (!FMath::IsFinite(C.Brightness))
    {
        C.Brightness = 1.0f;
    }
    C.Brightness = FMath::Clamp(C.Brightness, 0.6f, 1.4f);
    C.ColorblindMode = FMath::Clamp(C.ColorblindMode, 0, DemonAccessibility::ColorblindModeCount - 1);
    if (!FMath::IsFinite(C.UIScale))
    {
        C.UIScale = 1.0f;
    }
    C.UIScale = FMath::Clamp(C.UIScale, 0.8f, 1.3f);
    C.WeatherMode = FMath::Clamp(C.WeatherMode, 0, 1);
    DemonInput::SanitizeBindings(C.KeyBindings);
    DemonInput::SanitizeGamepadBindings(C.GamepadBindings);

    // Progression/economy fields.
    C.OwnedWeaponMask = (C.OwnedWeaponMask | 1) & 0xF;
    C.EquippedWeapon = FMath::Clamp(C.EquippedWeapon, 0, 3);
    if ((C.OwnedWeaponMask & (1 << C.EquippedWeapon)) == 0)
    {
        C.EquippedWeapon = 0;
        for (int32 i = 0; i < 4; ++i)
        {
            if (C.OwnedWeaponMask & (1 << i))
            {
                C.EquippedWeapon = i;
                break;
            }
        }
    }
    C.VitalLevel = FMath::Clamp(C.VitalLevel, 0, DemonShop::MaxVitalLevel);
    C.SavedArmor = FMath::Clamp(C.SavedArmor, 0.0f, (float)DemonShop::MaxArmorForLevel(C.VitalLevel));
    C.SideJobsCompleted = FMath::Clamp(C.SideJobsCompleted, 0, 99999);
    C.VehicleEngineLevel = FMath::Clamp(C.VehicleEngineLevel, 0, DemonShop::MaxVehicleLevel);
    C.VehicleHandlingLevel = FMath::Clamp(C.VehicleHandlingLevel, 0, DemonShop::MaxVehicleLevel);
    C.VehicleArmorLevel = FMath::Clamp(C.VehicleArmorLevel, 0, DemonShop::MaxVehicleLevel);
    C.VehiclePaint = FMath::Clamp(C.VehiclePaint, 0, DemonShop::VehiclePaintCount - 1);
    C.WeaponAmmo.SetNum(4);
    C.WeaponReserve.SetNum(4);
    for (int32 i = 0; i < 4; ++i)
    {
        const FDemonWeaponSpec Spec = GetDemonWeaponSpec(i);
        if (C.OwnedWeaponMask & (1 << i))
        {
            C.WeaponAmmo[i] = FMath::Clamp(C.WeaponAmmo[i], 0, Spec.MagSize);
            C.WeaponReserve[i] = FMath::Clamp(C.WeaponReserve[i], 0, Spec.MaxReserve);
        }
        else
        {
            C.WeaponAmmo[i] = 0;
            C.WeaponReserve[i] = 0;
        }
    }

    TSet<FString> ValidKeys;
    for (const FDemonChapter& Ch : C.Chapters)
    {
        for (const FDemonMission& M : Ch.Missions)
        {
            ValidKeys.Add(FString::Printf(TEXT("%d.%d"), Ch.Id, M.Id));
        }
    }
    TArray<FString> Clean;
    TSet<FString> Seen;
    for (FString Key : C.CompletedMissions)
    {
        Key.TrimStartAndEndInline();
        if (Key.IsEmpty() || Key.Len() > 16 || Seen.Contains(Key))
        {
            continue;
        }
        if (ValidKeys.Num() > 0 && !ValidKeys.Contains(Key))
        {
            continue;
        }
        Seen.Add(Key);
        Clean.Add(Key);
        if (Clean.Num() >= 64)
        {
            break;
        }
    }
    C.CompletedMissions = MoveTemp(Clean);

    // Neon Neko collectibles: keep only known "zone.index" keys, deduped.
    {
        TSet<FString> ValidNeko;
        for (int32 Zone = 1; Zone <= DemonCollectible::Zones; ++Zone)
        {
            for (int32 Idx = 0; Idx < DemonCollectible::PerZone; ++Idx)
            {
                ValidNeko.Add(DemonCollectible::KeyFor(Zone, Idx));
            }
        }
        TSet<FString> SeenNeko;
        TArray<FString> CleanNeko;
        for (FString Key : C.CollectiblesFound)
        {
            Key.TrimStartAndEndInline();
            if (ValidNeko.Contains(Key) && !SeenNeko.Contains(Key))
            {
                SeenNeko.Add(Key);
                CleanNeko.Add(Key);
            }
        }
        C.CollectiblesFound = MoveTemp(CleanNeko);
    }

    // Mission replay records: keep only valid mission keys, finite times, S/A/B/C ranks.
    for (auto It = C.MissionBestSeconds.CreateIterator(); It; ++It)
    {
        if (!ValidKeys.Contains(It.Key()) || !FMath::IsFinite(It.Value()) || It.Value() <= 0.0f)
        {
            It.RemoveCurrent();
        }
        else
        {
            It.Value() = FMath::Clamp(It.Value(), 0.1f, 100000.0f);
        }
    }
    for (auto It = C.MissionBestRanks.CreateIterator(); It; ++It)
    {
        if (!C.MissionBestSeconds.Contains(It.Key()))
        {
            It.RemoveCurrent();
            continue;
        }
        FString Rank = It.Value().ToUpper();
        if (Rank != TEXT("S") && Rank != TEXT("A") && Rank != TEXT("B") && Rank != TEXT("C"))
        {
            Rank = DemonReplay::RankForSeconds(C.MissionBestSeconds[It.Key()]);
        }
        It.Value() = Rank;
    }
    {
        TArray<FString> MissingRanks;
        for (const auto& Pair : C.MissionBestSeconds)
        {
            if (!C.MissionBestRanks.Contains(Pair.Key))
            {
                MissingRanks.Add(Pair.Key);
            }
        }
        for (const FString& Key : MissingRanks)
        {
            C.MissionBestRanks.Add(Key, DemonReplay::RankForSeconds(C.MissionBestSeconds[Key]));
        }
    }

    // Owned properties: valid 0..Count-1, deduped.
    {
        TArray<int32> CleanProps;
        for (int32 Idx : C.OwnedProperties)
        {
            if (Idx >= 0 && Idx < DemonProperty::Count && !CleanProps.Contains(Idx))
            {
                CleanProps.Add(Idx);
            }
        }
        CleanProps.Sort();
        C.OwnedProperties = MoveTemp(CleanProps);
    }
}

inline FString SerializeDemonSave(const FDemonCampaign& C)
{
    TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
    Obj->SetNumberField(TEXT("save_version"), DemonSaveVersion);
    Obj->SetNumberField(TEXT("money"), C.Money);
    Obj->SetNumberField(TEXT("xp"), C.XP);
    Obj->SetNumberField(TEXT("wanted"), C.WantedLevel);
    Obj->SetNumberField(TEXT("unlocked_chapter"), C.UnlockedChapter);
    Obj->SetNumberField(TEXT("current_chapter"), C.CurrentChapter);
    Obj->SetNumberField(TEXT("mouse_sensitivity"), C.MouseSensitivity);
    Obj->SetNumberField(TEXT("master_volume"), C.MasterVolume);
    Obj->SetNumberField(TEXT("music_volume"), C.MusicVolume);
    Obj->SetNumberField(TEXT("sfx_volume"), C.SfxVolume);
    Obj->SetNumberField(TEXT("difficulty"), C.Difficulty);
    Obj->SetBoolField(TEXT("invert_y"), C.bInvertY);
    Obj->SetBoolField(TEXT("toggle_aim"), C.bToggleAim);
    Obj->SetBoolField(TEXT("show_hints"), C.bShowHints);
    Obj->SetBoolField(TEXT("subtitles"), C.bSubtitles);
    Obj->SetNumberField(TEXT("window_mode"), C.WindowMode);
    Obj->SetNumberField(TEXT("resolution_index"), C.ResolutionIndex);
    Obj->SetBoolField(TEXT("vsync"), C.bVSync);
    Obj->SetNumberField(TEXT("graphics_quality"), C.GraphicsQuality);
    Obj->SetNumberField(TEXT("field_of_view"), C.FieldOfView);
    Obj->SetNumberField(TEXT("brightness"), C.Brightness);
    Obj->SetNumberField(TEXT("colorblind_mode"), C.ColorblindMode);
    Obj->SetNumberField(TEXT("ui_scale"), C.UIScale);
    Obj->SetNumberField(TEXT("weather_mode"), C.WeatherMode);
    TArray<TSharedPtr<FJsonValue>> BindingsArr;
    for (int32 i = 0; i < DemonInput::ActionCount; ++i)
    {
        const FKey K = DemonInput::KeyFor(C.KeyBindings, i);
        BindingsArr.Add(MakeShared<FJsonValueString>(K.GetFName().ToString()));
    }
    Obj->SetArrayField(TEXT("key_bindings"), BindingsArr);
    TArray<TSharedPtr<FJsonValue>> GamepadArr;
    for (int32 i = 0; i < DemonInput::ActionCount; ++i)
    {
        const FKey K = DemonInput::GamepadKeyFor(C.GamepadBindings, i);
        GamepadArr.Add(MakeShared<FJsonValueString>(K.GetFName().ToString()));
    }
    Obj->SetArrayField(TEXT("gamepad_bindings"), GamepadArr);
    TArray<TSharedPtr<FJsonValue>> OwnedArr;
    for (int32 i = 0; i < 4; ++i)
    {
        if (C.OwnedWeaponMask & (1 << i))
        {
            OwnedArr.Add(MakeShared<FJsonValueNumber>(i));
        }
    }
    Obj->SetArrayField(TEXT("owned_weapons"), OwnedArr);
    Obj->SetNumberField(TEXT("equipped_weapon"), C.EquippedWeapon);
    TArray<TSharedPtr<FJsonValue>> AmmoArr;
    TArray<TSharedPtr<FJsonValue>> ReserveArr;
    for (int32 i = 0; i < 4; ++i)
    {
        AmmoArr.Add(MakeShared<FJsonValueNumber>(C.WeaponAmmo.IsValidIndex(i) ? C.WeaponAmmo[i] : 0));
        ReserveArr.Add(MakeShared<FJsonValueNumber>(C.WeaponReserve.IsValidIndex(i) ? C.WeaponReserve[i] : 0));
    }
    Obj->SetArrayField(TEXT("weapon_ammo"), AmmoArr);
    Obj->SetArrayField(TEXT("weapon_reserve"), ReserveArr);
    Obj->SetNumberField(TEXT("vital_level"), C.VitalLevel);
    Obj->SetBoolField(TEXT("owns_garage"), C.bOwnsGarage);
    Obj->SetNumberField(TEXT("saved_armor"), C.SavedArmor);
    Obj->SetNumberField(TEXT("side_jobs_completed"), C.SideJobsCompleted);
    TArray<TSharedPtr<FJsonValue>> NekoArr;
    for (const FString& Key : C.CollectiblesFound)
    {
        NekoArr.Add(MakeShared<FJsonValueString>(Key));
    }
    Obj->SetArrayField(TEXT("collectibles_found"), NekoArr);
    Obj->SetNumberField(TEXT("vehicle_engine"), C.VehicleEngineLevel);
    Obj->SetNumberField(TEXT("vehicle_handling"), C.VehicleHandlingLevel);
    Obj->SetNumberField(TEXT("vehicle_armor"), C.VehicleArmorLevel);
    Obj->SetNumberField(TEXT("vehicle_paint"), C.VehiclePaint);
    {
        TSharedRef<FJsonObject> SecObj = MakeShared<FJsonObject>();
        for (const auto& Pair : C.MissionBestSeconds)
        {
            SecObj->SetNumberField(Pair.Key, Pair.Value);
        }
        Obj->SetObjectField(TEXT("mission_best_seconds"), SecObj);
        TSharedRef<FJsonObject> RankObj = MakeShared<FJsonObject>();
        for (const auto& Pair : C.MissionBestRanks)
        {
            RankObj->SetStringField(Pair.Key, Pair.Value);
        }
        Obj->SetObjectField(TEXT("mission_best_ranks"), RankObj);
    }
    {
        TArray<TSharedPtr<FJsonValue>> PropArr;
        for (int32 Idx : C.OwnedProperties)
        {
            PropArr.Add(MakeShared<FJsonValueNumber>(Idx));
        }
        Obj->SetArrayField(TEXT("owned_properties"), PropArr);
    }
    TArray<TSharedPtr<FJsonValue>> Arr;
    for (const FString& Key : C.CompletedMissions)
    {
        Arr.Add(MakeShared<FJsonValueString>(Key));
    }
    Obj->SetArrayField(TEXT("completed_missions"), Arr);
    FString Out;
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
    FJsonSerializer::Serialize(Obj, Writer);
    return Out;
}

inline bool ApplyDemonSave(const FString& Text, FDemonCampaign& C)
{
    TSharedPtr<FJsonObject> Obj;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
    if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
    {
        return false;
    }
    double SaveVersionNum = 0.0;
    Obj->TryGetNumberField(TEXT("save_version"), SaveVersionNum);
    const int32 SaveVersion = FMath::IsFinite(SaveVersionNum)
                                  ? (int32)FMath::Clamp(SaveVersionNum, 0.0, 1000.0)
                                  : 0;
    const int32 ChapterCount = FMath::Max(1, C.Chapters.Num() > 0 ? C.Chapters.Num() : 8);
    auto ReadClampedInt = [&Obj](const TCHAR* Field, int32& Out, int32 Lo, int32 Hi)
    {
        double Num = 0.0;
        if (Obj->TryGetNumberField(Field, Num) && FMath::IsFinite(Num))
        {
            Out = (int32)FMath::Clamp(Num, (double)Lo, (double)Hi);
        }
    };
    ReadClampedInt(TEXT("money"), C.Money, 0, 999999999);
    ReadClampedInt(TEXT("xp"), C.XP, 0, 999999999);
    ReadClampedInt(TEXT("wanted"), C.WantedLevel, 0, 5);
    ReadClampedInt(TEXT("unlocked_chapter"), C.UnlockedChapter, 1, ChapterCount);
    ReadClampedInt(TEXT("current_chapter"), C.CurrentChapter, 1, ChapterCount);
    double FNum = 0.0;
    if (Obj->TryGetNumberField(TEXT("mouse_sensitivity"), FNum) && FMath::IsFinite(FNum))
    {
        C.MouseSensitivity = FMath::Clamp((float)FNum, 0.4f, 2.0f);
    }
    if (Obj->TryGetNumberField(TEXT("master_volume"), FNum) && FMath::IsFinite(FNum))
    {
        C.MasterVolume = FMath::Clamp((float)FNum, 0.0f, 1.0f);
    }
    if (Obj->TryGetNumberField(TEXT("music_volume"), FNum) && FMath::IsFinite(FNum))
    {
        C.MusicVolume = FMath::Clamp((float)FNum, 0.0f, 1.0f);
    }
    if (Obj->TryGetNumberField(TEXT("sfx_volume"), FNum) && FMath::IsFinite(FNum))
    {
        C.SfxVolume = FMath::Clamp((float)FNum, 0.0f, 1.0f);
    }
    ReadClampedInt(TEXT("difficulty"), C.Difficulty, 0, 2);
    bool bFlag = false;
    if (Obj->TryGetBoolField(TEXT("invert_y"), bFlag)) { C.bInvertY = bFlag; }
    if (Obj->TryGetBoolField(TEXT("toggle_aim"), bFlag)) { C.bToggleAim = bFlag; }
    if (Obj->TryGetBoolField(TEXT("show_hints"), bFlag)) { C.bShowHints = bFlag; }
    if (Obj->TryGetBoolField(TEXT("subtitles"), bFlag)) { C.bSubtitles = bFlag; }
    ReadClampedInt(TEXT("window_mode"), C.WindowMode, 0, DemonDisplay::WindowModeCount - 1);
    ReadClampedInt(TEXT("resolution_index"), C.ResolutionIndex, 0, DemonDisplay::ResolutionCount - 1);
    if (Obj->TryGetBoolField(TEXT("vsync"), bFlag)) { C.bVSync = bFlag; }
    ReadClampedInt(TEXT("graphics_quality"), C.GraphicsQuality, 0, DemonDisplay::QualityCount - 1);
    if (Obj->TryGetNumberField(TEXT("field_of_view"), FNum) && FMath::IsFinite(FNum))
    {
        C.FieldOfView = FMath::Clamp((float)FNum, DemonDisplay::MinFOV, DemonDisplay::MaxFOV);
    }
    if (Obj->TryGetNumberField(TEXT("brightness"), FNum) && FMath::IsFinite(FNum))
    {
        C.Brightness = FMath::Clamp((float)FNum, 0.6f, 1.4f);
    }
    ReadClampedInt(TEXT("colorblind_mode"), C.ColorblindMode, 0, DemonAccessibility::ColorblindModeCount - 1);
    if (Obj->TryGetNumberField(TEXT("ui_scale"), FNum) && FMath::IsFinite(FNum))
    {
        C.UIScale = FMath::Clamp((float)FNum, 0.8f, 1.3f);
    }
    ReadClampedInt(TEXT("weather_mode"), C.WeatherMode, 0, 1);
    const TArray<TSharedPtr<FJsonValue>>* BindingsArr = nullptr;
    if (Obj->TryGetArrayField(TEXT("key_bindings"), BindingsArr) && BindingsArr)
    {
        C.KeyBindings.Reset();
        C.KeyBindings.Reserve(DemonInput::ActionCount);
        for (int32 i = 0; i < DemonInput::ActionCount; ++i)
        {
            FString KeyName;
            if (i < BindingsArr->Num() && (*BindingsArr)[i].IsValid() && (*BindingsArr)[i]->TryGetString(KeyName) && !KeyName.IsEmpty())
            {
                C.KeyBindings.Add(FKey(FName(*KeyName)));
            }
            else
            {
                C.KeyBindings.Add(FKey());
            }
        }
    }
    const TArray<TSharedPtr<FJsonValue>>* GamepadArr = nullptr;
    if (Obj->TryGetArrayField(TEXT("gamepad_bindings"), GamepadArr) && GamepadArr)
    {
        C.GamepadBindings.Reset();
        C.GamepadBindings.Reserve(DemonInput::ActionCount);
        for (int32 i = 0; i < DemonInput::ActionCount; ++i)
        {
            FString KeyName;
            if (i < GamepadArr->Num() && (*GamepadArr)[i].IsValid() && (*GamepadArr)[i]->TryGetString(KeyName) && !KeyName.IsEmpty())
            {
                C.GamepadBindings.Add(FKey(FName(*KeyName)));
            }
            else
            {
                C.GamepadBindings.Add(FKey());
            }
        }
    }

    // Progression & economy fields. Saves written before v3 owned every weapon
    // unconditionally, so migrate them to the full arsenal + full ammo.
    bool bHasOwnedField = false;
    const TArray<TSharedPtr<FJsonValue>>* OwnedArr = nullptr;
    if (Obj->TryGetArrayField(TEXT("owned_weapons"), OwnedArr) && OwnedArr)
    {
        bHasOwnedField = true;
        int32 Mask = 1;
        for (const TSharedPtr<FJsonValue>& V : *OwnedArr)
        {
            double WNum = 0.0;
            if (V.IsValid() && V->TryGetNumber(WNum) && FMath::IsFinite(WNum))
            {
                const int32 Idx = (int32)FMath::Clamp(WNum, 0.0, 3.0);
                Mask |= (1 << Idx);
            }
        }
        C.OwnedWeaponMask = Mask;
    }
    ReadClampedInt(TEXT("equipped_weapon"), C.EquippedWeapon, 0, 3);
    ReadClampedInt(TEXT("vital_level"), C.VitalLevel, 0, DemonShop::MaxVitalLevel);
    ReadClampedInt(TEXT("side_jobs_completed"), C.SideJobsCompleted, 0, 99999);
    ReadClampedInt(TEXT("vehicle_engine"), C.VehicleEngineLevel, 0, DemonShop::MaxVehicleLevel);
    ReadClampedInt(TEXT("vehicle_handling"), C.VehicleHandlingLevel, 0, DemonShop::MaxVehicleLevel);
    ReadClampedInt(TEXT("vehicle_armor"), C.VehicleArmorLevel, 0, DemonShop::MaxVehicleLevel);
    ReadClampedInt(TEXT("vehicle_paint"), C.VehiclePaint, 0, DemonShop::VehiclePaintCount - 1);
    bool bGarageFlag = false;
    if (Obj->TryGetBoolField(TEXT("owns_garage"), bGarageFlag))
    {
        C.bOwnsGarage = bGarageFlag;
    }
    if (Obj->TryGetNumberField(TEXT("saved_armor"), FNum) && FMath::IsFinite(FNum))
    {
        C.SavedArmor = FMath::Clamp((float)FNum, 0.0f, (float)DemonShop::MaxArmorForLevel(C.VitalLevel));
    }
    bool bHasAmmoField = false;
    bool bHasReserveField = false;
    const TArray<TSharedPtr<FJsonValue>>* AmmoArr = nullptr;
    if (Obj->TryGetArrayField(TEXT("weapon_ammo"), AmmoArr) && AmmoArr)
    {
        bHasAmmoField = true;
        C.WeaponAmmo.SetNum(4);
        for (int32 i = 0; i < 4 && i < AmmoArr->Num(); ++i)
        {
            double N = 0.0;
            if ((*AmmoArr)[i].IsValid() && (*AmmoArr)[i]->TryGetNumber(N) && FMath::IsFinite(N))
            {
                C.WeaponAmmo[i] = (int32)FMath::Clamp(N, 0.0, 100000.0);
            }
        }
    }
    const TArray<TSharedPtr<FJsonValue>>* ReserveField = nullptr;
    if (Obj->TryGetArrayField(TEXT("weapon_reserve"), ReserveField) && ReserveField)
    {
        bHasReserveField = true;
        C.WeaponReserve.SetNum(4);
        for (int32 i = 0; i < 4 && i < ReserveField->Num(); ++i)
        {
            double N = 0.0;
            if ((*ReserveField)[i].IsValid() && (*ReserveField)[i]->TryGetNumber(N) && FMath::IsFinite(N))
            {
                C.WeaponReserve[i] = (int32)FMath::Clamp(N, 0.0, 100000.0);
            }
        }
    }
    if (SaveVersion < 3 && !bHasOwnedField)
    {
        C.OwnedWeaponMask = 0xF;
        if (!bHasAmmoField)
        {
            C.WeaponAmmo.SetNum(4);
            for (int32 i = 0; i < 4; ++i)
            {
                C.WeaponAmmo[i] = GetDemonWeaponSpec(i).MagSize;
            }
        }
        if (!bHasReserveField)
        {
            C.WeaponReserve.SetNum(4);
            for (int32 i = 0; i < 4; ++i)
            {
                C.WeaponReserve[i] = GetDemonWeaponSpec(i).StartReserve;
            }
        }
    }

    const TSharedPtr<FJsonObject>* SecObjPtr = nullptr;
    if (Obj->TryGetObjectField(TEXT("mission_best_seconds"), SecObjPtr) && SecObjPtr)
    {
        C.MissionBestSeconds.Reset();
        for (const auto& Pair : (*SecObjPtr)->Values)
        {
            double N = 0.0;
            if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(N) && FMath::IsFinite(N))
            {
                C.MissionBestSeconds.Add(FString(*Pair.Key), (float)FMath::Clamp(N, 0.0, 100000.0));
            }
        }
    }
    const TSharedPtr<FJsonObject>* RankObjPtr = nullptr;
    if (Obj->TryGetObjectField(TEXT("mission_best_ranks"), RankObjPtr) && RankObjPtr)
    {
        C.MissionBestRanks.Reset();
        for (const auto& Pair : (*RankObjPtr)->Values)
        {
            FString Rank;
            if (Pair.Value.IsValid() && Pair.Value->TryGetString(Rank))
            {
                C.MissionBestRanks.Add(FString(*Pair.Key), Rank);
            }
        }
    }
    const TArray<TSharedPtr<FJsonValue>>* PropField = nullptr;
    if (Obj->TryGetArrayField(TEXT("owned_properties"), PropField) && PropField)
    {
        C.OwnedProperties.Reset();
        for (const TSharedPtr<FJsonValue>& V : *PropField)
        {
            double N = 0.0;
            if (V.IsValid() && V->TryGetNumber(N) && FMath::IsFinite(N))
            {
                C.OwnedProperties.Add((int32)FMath::Clamp(N, 0.0, 99.0));
            }
        }
    }
    const TArray<TSharedPtr<FJsonValue>>* NekoField = nullptr;
    if (Obj->TryGetArrayField(TEXT("collectibles_found"), NekoField) && NekoField)
    {
        C.CollectiblesFound.Reset();
        int32 AddedNeko = 0;
        for (const TSharedPtr<FJsonValue>& V : *NekoField)
        {
            FString Key;
            if (V.IsValid() && V->TryGetString(Key))
            {
                C.CollectiblesFound.Add(Key);
                if (++AddedNeko >= 64)
                {
                    break;
                }
            }
        }
    }
    const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
    if (Obj->TryGetArrayField(TEXT("completed_missions"), Arr) && Arr)
    {
        C.CompletedMissions.Reset();
        int32 Added = 0;
        for (const TSharedPtr<FJsonValue>& V : *Arr)
        {
            FString Key;
            if (V.IsValid() && V->TryGetString(Key))
            {
                C.CompletedMissions.Add(Key);
                if (++Added >= 256)
                {
                    break;
                }
            }
        }
    }
    SanitizeDemonCampaign(C);
    return true;
}

/** Atomic save: serialize -> write + verify .tmp -> rotate a valid previous
 *  primary to .bak -> atomically replace primary. A crash or disk error can
 *  never leave a half-written primary or destroy the last valid backup. */
inline bool SaveDemonToFile(const FString& Path, const FDemonCampaign& C)
{
    if (Path.IsEmpty())
    {
        return false;
    }
    IFileManager& FM = IFileManager::Get();
    const FString Dir = FPaths::GetPath(Path);
    if (!Dir.IsEmpty())
    {
        FM.MakeDirectory(*Dir, true);
    }
    FDemonCampaign Safe = C;
    SanitizeDemonCampaign(Safe);
    const FString Text = SerializeDemonSave(Safe);
    const FString Temp = Path + TEXT(".tmp");
    if (!FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        FM.Delete(*Temp, false, true, true);
        return false;
    }
    // Verify the temp file loads before touching the existing save.
    {
        FString Verify;
        FDemonCampaign Check;
        if (!FFileHelper::LoadFileToString(Verify, *Temp) || !ApplyDemonSave(Verify, Check))
        {
            FM.Delete(*Temp, false, true, true);
            return false;
        }
    }
    const FString Bak = DemonSaveBackupPath(Path);
    if (FM.FileExists(*Path))
    {
        FString Existing;
        FDemonCampaign Prev;
        if (FFileHelper::LoadFileToString(Existing, *Path) && ApplyDemonSave(Existing, Prev))
        {
            const FString BakTemp = Bak + TEXT(".tmp");
            if (FFileHelper::SaveStringToFile(Existing, *BakTemp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
            {
                if (!FM.Move(*Bak, *BakTemp, true, true))
                {
                    FM.Delete(*BakTemp, false, true, true);
                }
            }
        }
    }
    if (!FM.Move(*Path, *Temp, true, true))
    {
        FM.Delete(*Temp, false, true, true);
        return false;
    }
    return true;
}

/** Load primary; if it is missing/corrupt, fall back to the .bak snapshot.
 *  bOutUsedBackup / bOutPrimaryCorrupt let callers log recovery and self-heal. */
inline bool LoadDemonFromFile(const FString& Path, FDemonCampaign& C,
                              bool* bOutUsedBackup = nullptr, bool* bOutPrimaryCorrupt = nullptr)
{
    if (bOutUsedBackup)
    {
        *bOutUsedBackup = false;
    }
    if (bOutPrimaryCorrupt)
    {
        *bOutPrimaryCorrupt = false;
    }
    IFileManager& FM = IFileManager::Get();
    if (FM.FileExists(*Path))
    {
        FString Text;
        if (FFileHelper::LoadFileToString(Text, *Path) && ApplyDemonSave(Text, C))
        {
            return true;
        }
        if (bOutPrimaryCorrupt)
        {
            *bOutPrimaryCorrupt = true;
        }
    }
    const FString Bak = DemonSaveBackupPath(Path);
    if (FM.FileExists(*Bak))
    {
        FString BText;
        if (FFileHelper::LoadFileToString(BText, *Bak) && ApplyDemonSave(BText, C))
        {
            if (bOutUsedBackup)
            {
                *bOutUsedBackup = true;
            }
            return true;
        }
    }
    return false;
}

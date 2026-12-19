#pragma once

#include "CoreMinimal.h"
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

    void Step(float Throttle, float Steer, float Brake, float Handbrake, float Dt)
    {
        const float MaxSpeed = 2000.0f;
        const float MaxReverseSpeed = 500.0f;
        const float Accel = 800.0f;
        const float BrakeDecel = 1200.0f;
        const float Friction = 300.0f;
        const float SteerRate = 180.0f;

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
    int32 Difficulty = 1;        // 0 easy, 1 normal, 2 hard
    bool bInvertY = false;
    bool bShowHints = true;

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
    TArray<FVector2D> Checkpoints;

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
        Checkpoints.Reset();
        for (const FVector2D& Km : Mission.CheckpointsKm)
        {
            Checkpoints.Add(Km * DemonWorld::CmPerKm);
        }
    }

    /** Advance one frame; returns true on the frame the mission completes. */
    bool Update(float Dt, const FVector2D& PlayerPos, const FVector2D& MarkerPos,
                bool bInteract, int32 KillsDelta)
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
inline constexpr int32 DemonSaveVersion = 2;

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
    C.Difficulty = FMath::Clamp(C.Difficulty, 0, 2);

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
    Obj->SetNumberField(TEXT("difficulty"), C.Difficulty);
    Obj->SetBoolField(TEXT("invert_y"), C.bInvertY);
    Obj->SetBoolField(TEXT("show_hints"), C.bShowHints);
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
    ReadClampedInt(TEXT("difficulty"), C.Difficulty, 0, 2);
    bool bFlag = false;
    if (Obj->TryGetBoolField(TEXT("invert_y"), bFlag)) { C.bInvertY = bFlag; }
    if (Obj->TryGetBoolField(TEXT("show_hints"), bFlag)) { C.bShowHints = bFlag; }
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

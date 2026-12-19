#include "DemonGameState.h"

void ADemonGameState::EnsureLoaded()
{
    if (!Campaign.bLoaded)
    {
        Campaign.LoadChapters();
        // Isolated campaign test runs: ignore any existing save and start fresh
        // (writes go to DEMON_SAVE_PATH so the real save is never touched).
        if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_TEST_FRESH_SAVE")).Len() > 0)
        {
            Campaign.Money = 0;
            Campaign.XP = 0;
            Campaign.WantedLevel = 0;
            Campaign.UnlockedChapter = 1;
            Campaign.CurrentChapter = 1;
            Campaign.CompletedMissions.Reset();
            Campaign.MouseSensitivity = 1.0f;
            Campaign.MasterVolume = 1.0f;
            Campaign.Difficulty = 1;
            Campaign.bInvertY = false;
            Campaign.bShowHints = true;
            Campaign.WindowMode = 1;
            Campaign.ResolutionIndex = 1;
            Campaign.bVSync = false;
            Campaign.GraphicsQuality = 3;
            Campaign.FieldOfView = 90.0f;
            Campaign.KeyBindings = DemonInput::DefaultBindings();
            Campaign.OwnedWeaponMask = 1;
            Campaign.EquippedWeapon = 0;
            Campaign.WeaponAmmo = {12, 0, 0, 0};
            Campaign.WeaponReserve = {60, 0, 0, 0};
            Campaign.VitalLevel = 0;
            Campaign.bOwnsGarage = false;
            Campaign.SavedArmor = 50.0f;
            Campaign.SideJobsCompleted = 0;
            bHasWaypoint = false;
            WaypointWorld = FVector2D(0.0f, 0.0f);
            WaypointName.Reset();
            UE_LOG(LogTemp, Display, TEXT("DEMON SAVE test-fresh: fresh campaign (completed=0 unlocked=1)"));
            return;
        }
        // Resume a previous session when a save exists.
        const FString SavePath = DefaultSavePath();
        bool bUsedBackup = false;
        bool bPrimaryCorrupt = false;
        if (LoadDemonFromFile(SavePath, Campaign, &bUsedBackup, &bPrimaryCorrupt))
        {
            if (bUsedBackup)
            {
                UE_LOG(LogTemp, Warning,
                       TEXT("DEMON SAVE recovery: primary corrupt/unreadable; loaded backup %s (money=%d completed=%d unlocked_chapter=%d)"),
                       *DemonSaveBackupPath(SavePath), Campaign.Money, Campaign.CompletedMissions.Num(),
                       Campaign.UnlockedChapter);
                if (SaveDemonToFile(SavePath, Campaign))
                {
                    UE_LOG(LogTemp, Display, TEXT("DEMON SAVE recovery: rebuilt primary %s from backup"), *SavePath);
                }
                else
                {
                    UE_LOG(LogTemp, Warning, TEXT("DEMON SAVE recovery: could not rebuild primary %s"), *SavePath);
                }
            }
            else
            {
                UE_LOG(LogTemp, Display,
                       TEXT("DEMON SAVE loaded: money=%d xp=%d completed=%d unlocked_chapter=%d"),
                       Campaign.Money, Campaign.XP, Campaign.CompletedMissions.Num(),
                       Campaign.UnlockedChapter);
            }
        }
        else if (bPrimaryCorrupt)
        {
            UE_LOG(LogTemp, Warning,
                   TEXT("DEMON SAVE corrupt and no valid backup at %s; starting fresh campaign"), *SavePath);
        }
    }
}

bool ADemonGameState::SaveCampaign()
{
    const FString SavePath = DefaultSavePath();
    const bool bSaved = SaveDemonToFile(SavePath, Campaign);
    UE_LOG(LogTemp, Display, TEXT("DEMON SAVE %s: %s (completed=%d)"),
           bSaved ? TEXT("written") : TEXT("write failed"), *SavePath,
           Campaign.CompletedMissions.Num());
    return bSaved;
}

bool ADemonGameState::VisitMission(int32 ChapterId, int32 MissionId)
{
    EnsureLoaded();
    const bool bCompleted = Campaign.CompleteMission(ChapterId, MissionId);
    if (bCompleted)
    {
        UE_LOG(LogTemp, Display,
               TEXT("DEMON MISSION COMPLETE: chapter=%d mission=%d money=%d xp=%d unlocked_chapter=%d"),
               ChapterId, MissionId, Campaign.Money, Campaign.XP, Campaign.UnlockedChapter);
        SaveCampaign();
    }
    return bCompleted;
}

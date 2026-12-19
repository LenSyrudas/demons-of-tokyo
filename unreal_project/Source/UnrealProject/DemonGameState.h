#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "DemonTypes.h"
#include "DemonGameState.generated.h"

/** Game state holding the campaign (chapters, missions, money, XP, unlocks). */
UCLASS()
class UNREALPROJECT_API ADemonGameState : public AGameStateBase
{
    GENERATED_BODY()

public:
    FDemonCampaign Campaign;

    /** Runtime overlay for the active mission (updated by ADemonGameMode). */
    FString ActiveMissionText;
    FVector2D ActiveMarkerWorld = FVector2D(0.0f, 0.0f);
    TArray<FVector2D> MinimapMarkers;
    TArray<FVector2D> ActiveCheckpoints;

    /** Runtime overlay for the active repeatable side job. */
    FString SideJobText;
    FVector2D SideJobMarkerWorld = FVector2D(0.0f, 0.0f);

    /** World-map waypoint (runtime only; shown on map, radar and HUD). */
    bool bHasWaypoint = false;
    FVector2D WaypointWorld = FVector2D(0.0f, 0.0f);
    FString WaypointName;

    /** GTA-style centre-screen banner ("MISSION PASSED!", "WASTED", "BUSTED"). */
    FString BannerText;
    int32 BannerStyle = 0;   // 0 = gold, 1 = red (wasted), 2 = blue (busted)
    float BannerTimer = 0.0f;

    /** Combat feedback: crosshair hit marker + red hurt vignette. */
    float HitMarkerTimer = 0.0f;
    bool bHitMarkerKill = false;
    float HurtFlashTimer = 0.0f;

    /** Pause/settings menu state (0 = gameplay, 1 = pause, 2 = settings, 3 = controls). */
    int32 MenuScreen = 0;
    int32 MenuIndex = 0;
    bool bSettingsDirty = false;
    bool bRebinding = false;
    int32 RebindAction = -1;
    FString MenuNotice;
    float MenuNoticeUntil = 0.0f;

    bool IsMenuOpen() const { return MenuScreen != 0; }

    void ShowMenuNotice(const FString& InText, float NowSeconds, float Seconds = 2.5f)
    {
        MenuNotice = InText;
        MenuNoticeUntil = NowSeconds + Seconds;
    }

    void ShowHitMarker(bool bKill)
    {
        HitMarkerTimer = 0.22f;
        bHitMarkerKill = bKill;
    }

    void ShowBanner(const FString& InText, int32 InStyle, float Seconds)
    {
        BannerText = InText;
        BannerStyle = InStyle;
        BannerTimer = Seconds;
    }

    void AddWanted(int32 Amount)
    {
        Campaign.WantedLevel = FMath::Clamp(Campaign.WantedLevel + Amount, 0, 5);
    }

    /** Save file path: <Project>/Saved/DemonsSave.json (DEMON_SAVE_PATH env
     *  overrides it for isolated test runs). */
    static FString DefaultSavePath()
    {
        const FString Override = FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_SAVE_PATH"));
        if (!Override.IsEmpty())
        {
            return Override;
        }
        return FPaths::ProjectSavedDir() / TEXT("DemonsSave.json");
    }

    UFUNCTION(BlueprintCallable, Category = "Demons")
    void EnsureLoaded();

    UFUNCTION(BlueprintCallable, Category = "Demons")
    bool VisitMission(int32 ChapterId, int32 MissionId);

    /** Write the campaign snapshot to DefaultSavePath(). */
    UFUNCTION(BlueprintCallable, Category = "Demons")
    bool SaveCampaign();

    UFUNCTION(BlueprintCallable, Category = "Demons")
    int32 GetMoney() const { return Campaign.Money; }

    UFUNCTION(BlueprintCallable, Category = "Demons")
    FString GetObjectiveText() const { return Campaign.CurrentObjectiveText(); }
};

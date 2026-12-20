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
    /** Uncollected Neon Neko statues (radar gold blips). */
    TArray<FVector2D> CollectibleMarkers;

    /** Runtime overlay for the active dynamic street event. */
    FString StreetEventText;
    FVector2D StreetEventMarkerWorld = FVector2D(0.0f, 0.0f);

    /** Photo mode runtime state (free camera, hidden HUD, capture notice). */
    bool bPhotoMode = false;
    bool bPhotoHud = true;
    float PhotoFov = 60.0f;
    float PhotoHideHudUntil = 0.0f;
    FString PhotoNotice;
    float PhotoNoticeUntil = 0.0f;

    /** District schedule HUD line (phase + nightlife open/closed). */
    FString ScheduleText;
    bool bNightlifeOpen = false;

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

    /** Menu transition animation timer (seconds since the screen changed). */
    float MenuAnimTime = 1.0f;
    int32 PrevMenuScreen = 0;
    /** Pause/settings menu state (0 = gameplay, 1 = pause, 2 = settings, 3 = controls). */
    int32 MenuScreen = 0;
    int32 MenuIndex = 0;
    int32 MenuParent = 1;        // screen to return to from Settings/Controls (Pause=1, Title=7)
    int32 ControlsPage = 0;      // 0 keyboard/mouse, 1 gamepad
    bool bSettingsDirty = false;
    /** True when the active menu screen is rendered by the Slate widget
     *  (SDemonMenuWidget) instead of the canvas HUD overlay. */
    bool bSlateMenuActive = false;
    bool bRebinding = false;
    int32 RebindAction = -1;
    FString MenuNotice;
    float MenuNoticeUntil = 0.0f;

    /** Save slots: 1 = DemonsSave.json (legacy), 2/3 = DemonsSave_SlotN.json. */
    int32 ActiveSaveSlot = 1;
    FString SaveSlotSummaries[3];
    void RefreshSaveSlotSummaries();

    /** Runtime input/accessibility helpers (not persisted). */
    bool bUsingGamepad = false;
    FString SubtitleText;
    float SubtitleUntil = 0.0f;

    /** Cinematic mission intro card (letterbox + title/reward). */
    FString MissionIntroTitle;
    FString MissionIntroSub;
    float MissionIntroTimer = 0.0f;

    void ShowSubtitle(const FString& InText, float NowSeconds, float Seconds = 4.0f)
    {
        SubtitleText = InText;
        SubtitleUntil = NowSeconds + Seconds;
    }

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

    /** Save file path for a slot (1..3). Slot 1 keeps the legacy
     *  DemonsSave.json name; DEMON_SAVE_PATH overrides every slot for tests. */
    static FString SavePathForSlot(int32 Slot)
    {
        const FString Override = FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_SAVE_PATH"));
        if (!Override.IsEmpty())
        {
            return Override;
        }
        const int32 Clamped = FMath::Clamp(Slot, 1, 3);
        if (Clamped == 1)
        {
            return FPaths::ProjectSavedDir() / TEXT("DemonsSave.json");
        }
        return FPaths::ProjectSavedDir() / FString::Printf(TEXT("DemonsSave_Slot%d.json"), Clamped);
    }

    static FString DefaultSavePath()
    {
        return SavePathForSlot(1);
    }

    FString CurrentSavePath() const
    {
        return SavePathForSlot(ActiveSaveSlot);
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

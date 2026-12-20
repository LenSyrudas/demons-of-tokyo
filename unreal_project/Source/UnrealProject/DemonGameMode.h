#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "InputCoreTypes.h"
#include "DemonTypes.h"
#include "DemonGameMode.generated.h"

/** Game mode: binds the chapter/mission campaign to the actors placed by
 *  build_unreal.py, spawns runtime cars/NPCs (with the imported meshes),
 *  drives the active mission tracker, combat kills, wanted level and NPC
 *  respawns, and completes missions as their objectives are met. */
UCLASS()
class UNREALPROJECT_API ADemonGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    ADemonGameMode();

    /** Stable logical label for a level actor. Packaged builds have no editor
     *  labels, so build_unreal.py also stores the label in an actor tag. */
    static FString ActorLabel(const AActor* Actor);

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    /** Called by ADemonNPC::TakeHit on a kill. */
    void NotifyNPCKilled(int32 ChapterId, const FString& Archetype, const FVector2D& HomePos);

    /** Combat telemetry + boss phase called by ADemonNPC. */
    void NotifyNpcShot(bool bHit);
    void NotifyBossEnraged(class ADemonNPC* Boss);
    int32 GetNpcShots() const { return NpcShots; }
    int32 GetNpcHits() const { return NpcHits; }

    /** Called by ADemonCharacter::Respawn. */
    void NotifyPlayerDied();

    bool IsNavReady() const { return bNavReady; }
    bool FindNavPath(const FVector2D& From, const FVector2D& To, TArray<FVector2D>& OutPath) const;
    int32 NavBlockedCells() const { return NavGrid.BlockedCount; }
    int32 GetActiveZones() const { return ActiveZones; }
    bool IsMenuOpen() const;
    /** Slate menu widget: activate the currently highlighted item (mouse click). */
    void SlateActivateMenuItem();

    UPROPERTY(BlueprintReadOnly, Category = "Demons")
    int32 SpawnedNpcs = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Demons")
    int32 SpawnedCars = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Demons")
    int32 ActiveChapter = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Demons")
    int32 ActiveMission = 0;

protected:
    struct FPendingRespawn
    {
        int32 Chapter = 1;
        FString Archetype;
        FVector Loc = FVector::ZeroVector;
        float TimeLeft = 12.0f;
    };

    TMap<FString, FVector> MissionMarkers;
    TSet<FString> VisitedMarkers;
    FDemonMissionTracker Tracker;
    FDemonNavGrid NavGrid;
    bool bNavReady = false;
    FVector2D ActiveMarker = FVector2D(0.0f, 0.0f);
    bool bHasActiveMission = false;
    int32 KillsThisTick = 0;
    int32 LastWantedAnnounced = 0;
    int32 LastRadioStation = -1;
    float RadioCaptionTimer = 0.0f;
    float RadioDJTimer = 0.0f;
    int32 RadioDJIndex = 0;
    float WantedDecayTimer = 0.0f;
    /** Runtime Neon Neko collectible actors/locations/keys (2 per district). */
    UPROPERTY()
    TArray<TObjectPtr<AActor>> CollectibleActors;
    TArray<FVector> CollectibleLocations;
    TArray<FString> CollectibleKeys;
    /** Dynamic street event state (free-roam timed encounters). */
    int32 ActiveStreetEvent = 0;
    int32 StreetEventDistrict = 1;
    TArray<FVector2D> StreetEventPoints;
    int32 StreetEventStage = 0;
    float StreetEventTimeLeft = 0.0f;
    float StreetEventCooldown = 15.0f;
    float StreetEventLogTimer = 0.0f;
    float StreetEventHold = 0.0f;
    UPROPERTY()
    TObjectPtr<class ADemonNPC> StreetEventTarget;
    UPROPERTY()
    TObjectPtr<class AActor> StreetEventProp;
    /** Wanted 2.0: stationary police roadblock cars spawned at wanted 3+. */
    UPROPERTY()
    TArray<TObjectPtr<class ADemonCar>> RoadblockCars;
    float RoadblockTimer = 2.0f;
    /** Wanted 4+ assets: SWAT van mesh + orbiting helicopter. */
    UPROPERTY()
    TObjectPtr<class UStaticMesh> SwatMesh;
    UPROPERTY()
    TObjectPtr<class UStaticMesh> HeliMesh;
    UPROPERTY()
    TObjectPtr<class ADemonHeli> Heli;
    bool bHeliAnnounced = false;
    /** Mission replay state: active replay chapter/mission + gameplay timer. */
    bool bReplayingMission = false;
    int32 ReplayChapterId = 0;
    int32 ReplayMissionId = 0;
    float ReplayElapsed = 0.0f;
    int32 ReplayBaseMoney = 0;
    int32 ReplayBaseXP = 0;
    /** Photo mode free camera actor + enter timestamp. */
    UPROPERTY()
    TObjectPtr<class ACameraActor> PhotoCamera;
    float PhotoModeStartReal = 0.0f;
    /** Passive property income timer (seconds until next payout). */
    float PropertyIncomeTimer = 60.0f;
    /** Street-race rival car + time-of-day traffic schedule timer. */
    UPROPERTY()
    TObjectPtr<class ADemonCar> SideJobRivalCar;
    float TrafficScheduleTimer = 3.0f;
    /** Nightlife-only pedestrians (2 per district), toggled by district hours. */
    UPROPERTY()
    TArray<TObjectPtr<class ADemonNPC>> NightlifeNpcs;
    int32 NightlifeActiveCount = -1;
    int32 LastScheduleDistrict = 0;
    bool bLastNightlifeOpen = false;
    TArray<FPendingRespawn> PendingRespawns;
    UPROPERTY()
    TObjectPtr<class ADemonCar> FirstCar;

    UPROPERTY()
    TObjectPtr<class ADemonCar> DriveTestCar;
    int32 DriveTestPhase = 0;
    float DriveTestTimer = 0.0f;
    float DriveTestLogTimer = 0.0f;
    FVector DriveTestStart = FVector::ZeroVector;
    int32 StreamTestPhase = 0;
    float StreamTestTimer = 0.0f;

    /** Wanted-level police response. */
    UPROPERTY()
    TObjectPtr<class UStaticMesh> PoliceMesh;
    UPROPERTY()
    TArray<TObjectPtr<class ADemonCar>> PoliceCars;
    FVector FirstPoliceSpawn = FVector::ZeroVector;
    int32 PoliceTestPhase = 0;
    float PoliceTestTimer = 0.0f;
    float BustTimer = 0.0f;
    int32 BustedCount = 0;
    int32 CarBombTestPhase = 0;
    float CarBombTestTimer = 0.0f;
    int32 CarAudioTestPhase = 0;
    float CarAudioTestTimer = 0.0f;

    /** Combat depth self-test (env DEMON_COMBAT_TEST): spawns a mixed squad
     *  including an enraging boss and reports real AI shot/hit telemetry. */
    int32 CombatTestPhase = 0;
    float CombatTestTimer = 0.0f;
    TArray<TObjectPtr<class ADemonNPC>> CombatTestNpcs;
    TObjectPtr<class ADemonNPC> CombatTestBoss;
    void DriveCombatTest(APawn* Player, float Dt);
    int32 NpcShots = 0;
    int32 NpcHits = 0;

    /** Drive-by self-test (env DEMON_DRIVEBY_TEST): enters the first car,
     *  spawns two yakuza ahead and fires the SMG through the real car path. */
    int32 DriveByTestPhase = 0;
    float DriveByTestTimer = 0.0f;
    float DriveByTestFireTimer = 0.0f;
    TArray<TObjectPtr<class ADemonNPC>> DriveByTestNpcs;
    void DriveDriveByTest(APawn* Player, APlayerController* PC, float Dt);

    /** Performance telemetry (env DEMON_PERF_TEST): logs real frame time/FPS
     *  plus visible actor counts at the spawn plaza and a second district. */
    int32 PerfPhase = 0;
    double PerfStartReal = 0.0;
    double PerfLastReal = 0.0;
    int32 PerfFrames = 0;
    double PerfSumMs = 0.0;
    double PerfMinMs = 1.0e9;
    double PerfMaxMs = 0.0;
    void DrivePerfTest(APawn* Player, APlayerController* PC);
    void LogPerfSegment(const TCHAR* Segment);

    /** Audio: looping city ambience + mission progress blips. */
    UPROPERTY()
    TObjectPtr<class UAudioComponent> AmbienceAudio;
    TObjectPtr<class AActor> SkyDomeActor;
    int32 PrevMissionProgress = 0;

    /** Enemies spawned for the active defeat_enemies / defeat_boss mission. */
    UPROPERTY()
    TArray<TObjectPtr<class ADemonNPC>> MissionSpawnedNpcs;
    UPROPERTY()
    TObjectPtr<class ADemonNPC> ActiveBoss;
    UPROPERTY()
    TObjectPtr<class UStaticMesh> DefaultNpcMesh;
    UPROPERTY()
    TObjectPtr<class UStaticMesh> FinalBossMesh;
    UPROPERTY()
    TMap<FString, TObjectPtr<class UStaticMesh>> ArchetypeMesh;
    TMap<int32, FString> ChapterArchetype;

    /** Headless campaign audit (env DEMON_CAMPAIGN_TEST): auto-plays all 32
     *  missions through the real mission tracker / kill / visit flow. */
    int32 CampaignTestPhase = 0;
    float CampaignTestTimer = 0.0f;
    FString CampaignTestKey;
    void PrepareMissionContent(int32 ChapterId, const FDemonMission& Mission);
    void CleanupMissionContent();
    void DriveCampaignTest(APawn* Player, APlayerController* PC, float Dt);

    /** Runtime zone streaming: building actors and zone centres per chapter. */
    TMap<int32, TArray<AActor*>> ZoneBuildings;
    TMap<int32, TArray<AActor*>> ZoneRuntimeActors;
    TMap<int32, FVector> ZoneCenters;
    TMap<int32, bool> ZoneActiveCache;
    TArray<AActor*> CentralWorldActors;
    bool bCentralWorldActive = true;
    float StreamTimer = 0.0f;
    int32 ActiveZones = 0;

    /** Progression & economy: apply persisted loadout once the player exists,
     *  sync character state into the campaign before saves, and run the shop. */
    bool bPlayerProgressionApplied = false;
    UPROPERTY()
    TObjectPtr<class UStaticMesh> DeliveryCarMesh;
    UPROPERTY()
    TObjectPtr<class ADemonCar> GarageCar;
    class ADemonCharacter* GetShopCharacter(class APlayerController* PC) const;
    void ApplyPlayerProgressionIfNeeded(class APawn* Player, class ADemonGameState* GS);
    void SyncProgression(class ADemonCharacter* Ch, class ADemonGameState* GS);
    bool AttemptShopPurchase(int32 ItemIndex, class APlayerController* PC);
    class ADemonCar* DeliverGarageCar(class APlayerController* PC, class ADemonCharacter* Ch);
    /** Black Market self-test (env DEMON_SHOP_TEST): verifies locked weapons,
     *  purchases, denials, upgrades, garage delivery and persistence. */
    int32 ShopTestPhase = 0;
    float ShopTestTimer = 0.0f;
    int32 ShopTestChecks = 0;
    FString ShopTestFail;
    void DriveShopTest(class APawn* Player, class APlayerController* PC, float Dt);

    /** Repeatable side activities (Taxi, Courier, Street Race, Hit Contract, Rampage). */
    int32 ActiveSideJob = 0;
    int32 SideJobStage = 0;
    int32 SideJobKills = 0;
    float SideJobTimeLeft = 0.0f;
    FVector2D SideJobBase = FVector2D(0.0f, 0.0f);
    TArray<FVector2D> SideJobPoints;
    UPROPERTY()
    TArray<TObjectPtr<class ADemonNPC>> SideJobNpcs;
    UPROPERTY()
    TObjectPtr<class ADemonNPC> SideJobTargetNpc;
    float SideJobLogTimer = 0.0f;
    bool StartSideJob(int32 Kind, class APlayerController* PC);
    void UpdateSideJob(class APawn* Player, class APlayerController* PC, float Dt);
    void CompleteSideJob(class APlayerController* PC);
    void FailSideJob(const TCHAR* Reason);
    /** Play the mission-type-appropriate recorded dispatch briefing line. */
    void PlayMissionDispatchVoice(const FString& MissionType);
    /** Animate and collect Neon Neko statues near the player. */
    void UpdateCollectibles(class APawn* Player, class ADemonGameState* GS, float Dt);
    /** Dynamic free-roam street events: spawn timer, objective tracking, cleanup. */
    void TryStartStreetEvent(class APlayerController* PC);
    void UpdateStreetEvent(class APawn* Player, class APlayerController* PC, float Dt);
    void CompleteStreetEvent(class APlayerController* PC);
    void FailStreetEvent(const TCHAR* Reason);
    void CleanupStreetEventActors();
    /** Re-apply Black Market vehicle tuning to all player-accessible cars. */
    void ApplyVehicleTuningToCars(bool bRepair);
    /** Start a completed mission as a replay (50% rewards, best time/rank). */
    bool StartMissionReplay(int32 ChapterId, int32 MissionId, class APlayerController* PC);
    /** Photo mode: free-fly paused camera, FOV zoom, HUD toggle and PNG capture. */
    void TogglePhotoMode(class APlayerController* PC);
    void UpdatePhotoMode(class APlayerController* PC, float Dt);
    void CapturePhotoScreenshot(class APlayerController* PC);
    /** Properties: buy from the Pause -> PROPERTIES screen; pay passive income. */
    bool TryBuyProperty(int32 Index, class APlayerController* PC);
    void UpdatePropertyIncome(class APlayerController* PC, float Dt);
    void CleanupSideJobNpcs();
    FVector2D SideJobClamp(const FVector2D& P) const;
    class ADemonNPC* SpawnSideJobNpc(int32 Chapter, const FString& Arch, const FVector2D& Pos);
    /** Side-activity self-test (env DEMON_SIDEJOB_TEST): runs every job through
     *  the real start/update/complete flow, then verifies timeout failure + save. */
    int32 SideJobTestPhase = 0;
    int32 SideJobTestIndex = 0;
    int32 SideJobTestChecks = 0;
    FString SideJobTestFail;
    float SideJobTestTimer = 0.0f;
    float SideJobTestStepTimer = 0.0f;
    int32 SideJobTestStepCount = 0;
    int32 SideJobTestMoneyBefore = 0;
    int32 SideJobTestDoneBefore = 0;
    void DriveSideJobTest(class APawn* Player, class APlayerController* PC, float Dt);

    /** World map / fast travel: district selection, waypoint + transit. */
    bool ToggleWaypointDistrict(int32 DistrictIndex, FString& OutMessage);
    bool TryFastTravelDistrict(int32 DistrictIndex, class APlayerController* PC, FString& OutMessage);
    /** World-traversal self-test (env DEMON_TRAVEL_TEST). */
    int32 TravelTestPhase = 0;
    float TravelTestTimer = 0.0f;
    void DriveTravelTest(class APawn* Player, class APlayerController* PC, float Dt);

    void SpawnRuntimeActors();
    void BuildNavGrid();
    void PrepareActiveMission();
    void UpdateWanted(float Dt);
    void UpdatePolice(APawn* Player, float Dt);
    void UpdateRespawns(float Dt);
    void UpdateZoneStreaming(float Dt, const FVector& PlayerPos);

    /** Pause / settings menu. The game mode ticks while paused so it can read
     *  keyboard + mouse input; once open, regular gameplay updates are skipped. */
    void HandleMenuInput(class APlayerController* PC, float Dt);
    void OpenPauseMenu(class APlayerController* PC);
    void ClosePauseMenu(class APlayerController* PC);
    void SetMenuScreen(class APlayerController* PC, int32 Screen);
    void AdjustMenuValue(int32 Direction, class APlayerController* PC);
    void ActivateMenuItem(class APlayerController* PC);
    /** Apply persisted display options (window mode/resolution/vsync/quality)
     *  through UGameUserSettings; skipped for nullrhi/unattended test runs. */
    void ApplyDisplaySettings(const FDemonCampaign& Campaign, bool bWindowChanged);
    /** Apply master/music/sfx volumes and update live ambience volume. */
    void ApplyAudioSettings(const FDemonCampaign& Campaign);
    /** Apply rain/clear weather to the weather actor and rain loop volume. */
    void ApplyWeatherSettings(const FDemonCampaign& Campaign);
    UPROPERTY()
    TObjectPtr<class ADemonWeather> WeatherActor;
    UPROPERTY()
    TObjectPtr<class UAudioComponent> RainAudio;
    UPROPERTY()
    TObjectPtr<class UAudioComponent> CombatAudio;
    float CombatMusicVol = 0.0f;
    /** Persist settings/progression when leaving settings or closing pause. */
    void SaveSettingsIfDirty(class APlayerController* PC, class ADemonGameState* GS);
    /** Rebind one action to NewKey (swapping on conflict), update notices + save flag. */
    bool TryRebindAction(class APlayerController* PC, class ADemonGameState* GS, int32 Action, const FKey& NewKey);
    bool TryRebindGamepadAction(class APlayerController* PC, class ADemonGameState* GS, int32 Action, const FKey& NewKey);
    void PrimeMenuKeyStates(class APlayerController* PC);
    void HandleRebindInput(class APlayerController* PC, class ADemonGameState* GS);

    /** Title screen + save slots. */
    bool bTitlePending = false;
    void OpenTitleMenu(class APlayerController* PC);
    void OpenSaveSlots(class APlayerController* PC);
    void LoadSlotAndStart(int32 Slot, class APawn* Player, class APlayerController* PC);
    void StartNewGameInSlot(int32 Slot, class APawn* Player, class APlayerController* PC);
    bool SaveSlotExists(int32 Slot) const;
    FString DescribeSaveSlot(int32 Slot) const;
    int32 TitleTestPhase = 0;
    float TitleTestTimer = 0.0f;
    int32 TitleTestChecks = 0;
    FString TitleTestFail;
    void DriveTitleTest(class APawn* Player, class APlayerController* PC, float Dt);
    /** Edge-detected key polling (works while the world is paused, unlike
     *  PlayerController::WasInputKeyJustPressed which can stick during pause). */
    bool MenuKeyJustPressed(class APlayerController* PC, const FKey& Key);
    bool ActionKeyJustPressed(class APlayerController* PC, const FKey& Key);
    TMap<FKey, bool> PrevMenuKeys;
    TMap<FKey, bool> PrevActionKeys;
    float LastMenuMouseX = -1.0f;
    float LastMenuMouseY = -1.0f;
    /** Slate menu shell (v1.26.0) shown above the canvas HUD. */
    TSharedPtr<class SDemonMenuWidget> MenuWidget;

    /** Controls/display settings self-test (env DEMON_SETTINGS_TEST). */
    int32 SettingsTestPhase = 0;
    float SettingsTestTimer = 0.0f;
    int32 SettingsTestChecks = 0;
    FString SettingsTestFail;
    void DriveSettingsTest(class APawn* Player, class APlayerController* PC, float Dt);
};

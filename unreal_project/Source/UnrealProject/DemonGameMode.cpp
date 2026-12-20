#include "DemonGameMode.h"
#include "DemonGameState.h"
#include "DemonCharacter.h"
#include "DemonCar.h"
#include "DemonNPC.h"
#include "DemonHUD.h"
#include "DemonAudio.h"
#include "DemonMenu.h"
#include "DemonMenuWidget.h"
#include "DemonInput.h"
#include "DemonWeather.h"
#include "DemonHeli.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraActor.h"
#include "UnrealClient.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "HAL/FileManager.h"
#include "GameFramework/GameUserSettings.h"
#include "Components/AudioComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Materials/MaterialInterface.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"

FString ADemonGameMode::ActorLabel(const AActor* Actor)
{
    if (!Actor)
    {
        return FString();
    }
    for (const FName& Tag : Actor->Tags)
    {
        const FString TagText = Tag.ToString();
        if (TagText.StartsWith(TEXT("DemonLabel:")))
        {
            return TagText.RightChop(11);
        }
    }
#if WITH_EDITOR
    return Actor->GetActorLabel();
#else
    return Actor->GetName();
#endif
}

namespace
{
    UStaticMesh* DemonMarkerMesh(AActor* Actor)
    {
        if (AStaticMeshActor* SMA = Cast<AStaticMeshActor>(Actor))
        {
            if (UStaticMeshComponent* Comp = SMA->GetStaticMeshComponent())
            {
                return Comp->GetStaticMesh();
            }
        }
        return nullptr;
    }

    bool DemonShouldShowTitle()
    {
        if (FParse::Param(FCommandLine::Get(), TEXT("nullrhi")) ||
            FParse::Param(FCommandLine::Get(), TEXT("unattended")) ||
            FParse::Param(FCommandLine::Get(), TEXT("DEMON_SKIP_TITLE")))
        {
            return false;
        }
        const TCHAR* SkipEnvs[] = {
            TEXT("DEMON_SKIP_TITLE"), TEXT("DEMON_SAVE_PATH"), TEXT("DEMON_TEST_FRESH_SAVE"),
            TEXT("DEMON_CAMPAIGN_TEST"), TEXT("DEMON_COMBAT_TEST"), TEXT("DEMON_DRIVEBY_TEST"),
            TEXT("DEMON_PERF_TEST"), TEXT("DEMON_SHOP_TEST"), TEXT("DEMON_SIDEJOB_TEST"),
            TEXT("DEMON_TRAVEL_TEST"), TEXT("DEMON_SETTINGS_TEST"), TEXT("DEMON_TITLE_TEST"),
            TEXT("DEMON_DRIVE_TEST"), TEXT("DEMON_STREAM_TEST"), TEXT("DEMON_POLICE_TEST"),
            TEXT("DEMON_CARBOMB_TEST"), TEXT("DEMON_CAR_AUDIO_TEST")};
        for (const TCHAR* Env : SkipEnvs)
        {
            if (FPlatformMisc::GetEnvironmentVariable(Env).Len() > 0)
            {
                return false;
            }
        }
        return true;
    }

    FKey DemonGamepadKeyAt(int32 Action)
    {
        const TArray<FKey> Defaults = DemonInput::DefaultGamepadBindings();
        return Defaults.IsValidIndex(Action) ? Defaults[Action] : FKey();
    }
}

ADemonGameMode::ADemonGameMode()
{
    PrimaryActorTick.bCanEverTick = true;
    // Tick while paused so the pause/settings menu can read menu input.
    PrimaryActorTick.bTickEvenWhenPaused = true;
    GameStateClass = ADemonGameState::StaticClass();
    DefaultPawnClass = ADemonCharacter::StaticClass();
    HUDClass = ADemonHUD::StaticClass();
}

bool ADemonGameMode::IsMenuOpen() const
{
    const ADemonGameState* GS = GetGameState<ADemonGameState>();
    return GS && GS->MenuScreen != DemonMenu::None;
}

void ADemonGameMode::BeginPlay()
{
    Super::BeginPlay();
    if (ADemonGameState* GS = GetGameState<ADemonGameState>())
    {
        GS->EnsureLoaded();
        ApplyAudioSettings(GS->Campaign);
        ApplyDisplaySettings(GS->Campaign, true);
        bTitlePending = DemonShouldShowTitle();
        // Create the Slate menu shell (v1.26.0) once the viewport exists.
        if (GEngine && GEngine->GameViewport)
        {
            SAssignNew(MenuWidget, SDemonMenuWidget)
                .GameState(GS)
                .GameMode(this);
            if (MenuWidget.IsValid())
            {
                GEngine->GameViewport->AddViewportWidgetContent(MenuWidget.ToSharedRef(), 100);
                GS->bSlateMenuActive = SDemonMenuWidget::IsSlateScreen(GS->MenuScreen);
                UE_LOG(LogTemp, Display, TEXT("DEMON MENU: slate widget attached=1"));
            }
        }
        else
        {
            UE_LOG(LogTemp, Display, TEXT("DEMON MENU: slate widget attached=0 (no viewport)"));
        }
        // Dev hooks for verification: DEMON_WANTED_LEVEL=1..5, DEMON_VEHICLE_TUNE=paint(0..4).
        const FString WantedEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_WANTED_LEVEL"));
        if (!WantedEnv.IsEmpty())
        {
            GS->Campaign.WantedLevel = FMath::Clamp(FCString::Atoi(*WantedEnv), 0, 5);
            WantedDecayTimer = -20.0f;   // hold heat through the first photo window
        }
        const FString TuneEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_VEHICLE_TUNE"));
        if (!TuneEnv.IsEmpty())
        {
            GS->Campaign.VehicleEngineLevel = 2;
            GS->Campaign.VehicleHandlingLevel = 2;
            GS->Campaign.VehicleArmorLevel = 2;
            GS->Campaign.VehiclePaint = FMath::Clamp(FCString::Atoi(*TuneEnv), 0, DemonShop::VehiclePaintCount - 1);
        }
    }
    BuildNavGrid();
    SpawnRuntimeActors();
    if (UWorld* W = GetWorld())
    {
        WeatherActor = W->SpawnActor<ADemonWeather>(ADemonWeather::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
    }
    // Looping city ambience bed (low traffic/wind hum).
    AmbienceAudio = NewObject<UAudioComponent>(this);
    if (AmbienceAudio)
    {
        AmbienceAudio->bAutoActivate = false;
        AmbienceAudio->SetSound(DemonAudio::Get(TEXT("SW_AmbCity")));
        AmbienceAudio->RegisterComponent();
        AmbienceAudio->SetVolumeMultiplier(0.26f * DemonAudio::GetMusicVolume());
        if (AmbienceAudio->Sound)
        {
            AmbienceAudio->Play();
            UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO loop_start=ambient"));
        }
    }
    // Looping rain bed (silent in clear weather).
    RainAudio = NewObject<UAudioComponent>(this);
    if (RainAudio)
    {
        RainAudio->bAutoActivate = false;
        RainAudio->SetSound(DemonAudio::Get(TEXT("SW_Rain")));
        RainAudio->RegisterComponent();
        RainAudio->SetVolumeMultiplier(0.0f);
        if (RainAudio->Sound)
        {
            RainAudio->Play();
            UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO loop_start=rain"));
        }
    }
    // Adaptive combat score (fades in while wanted/in combat).
    CombatAudio = NewObject<UAudioComponent>(this);
    if (CombatAudio)
    {
        CombatAudio->bAutoActivate = false;
        CombatAudio->SetSound(DemonAudio::Get(TEXT("SW_Combat")));
        CombatAudio->RegisterComponent();
        CombatAudio->SetVolumeMultiplier(0.0f);
        if (CombatAudio->Sound)
        {
            CombatAudio->Play();
            UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO loop_start=combat"));
        }
    }
    if (ADemonGameState* GS = GetGameState<ADemonGameState>())
    {
        ApplyWeatherSettings(GS->Campaign);
    }
    const FString DriveFlag = FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_DRIVE_TEST"));
    if (DriveFlag.Len() > 0)
    {
        DriveTestPhase = 1;   // headless physics self-test
        DriveTestTimer = 2.0f;
        UE_LOG(LogTemp, Display, TEXT("DEMON DRIVE TEST: armed (env=%s)"), *DriveFlag);
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_STREAM_TEST")).Len() > 0)
    {
        StreamTestPhase = 1;   // headless two-way streaming self-test
        StreamTestTimer = 2.5f;
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_POLICE_TEST")).Len() > 0)
    {
        PoliceTestPhase = 1;   // headless wanted-level police response test
        PoliceTestTimer = 3.0f;
        UE_LOG(LogTemp, Display, TEXT("DEMON POLICE TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_CARBOMB_TEST")).Len() > 0)
    {
        CarBombTestPhase = 1;  // headless car-damage/explosion self-test
        CarBombTestTimer = 3.0f;
        UE_LOG(LogTemp, Display, TEXT("DEMON CARBOMB TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_CAR_AUDIO_TEST")).Len() > 0)
    {
        CarAudioTestPhase = 1;  // headless player-car audio (engine + radio loops)
        CarAudioTestTimer = 2.5f;
        UE_LOG(LogTemp, Display, TEXT("DEMON CAR AUDIO TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_COMBAT_TEST")).Len() > 0)
    {
        CombatTestPhase = 1;   // headless combat depth: mixed squad + boss enrage
        CombatTestTimer = 2.5f;
        UE_LOG(LogTemp, Display, TEXT("DEMON COMBAT TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_DRIVEBY_TEST")).Len() > 0)
    {
        DriveByTestPhase = 1;   // headless drive-by self-test
        DriveByTestTimer = 2.0f;
        UE_LOG(LogTemp, Display, TEXT("DEMON DRIVEBY TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_PERF_TEST")).Len() > 0)
    {
        PerfPhase = 1;
        PerfStartReal = FPlatformTime::Seconds();
        PerfLastReal = PerfStartReal;
        UE_LOG(LogTemp, Display, TEXT("DEMON PERF TEST: armed (warmup 2s, zone1 6s, zone5 5s)"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_CAMPAIGN_TEST")).Len() > 0)
    {
        CampaignTestPhase = 1;  // headless 32-mission campaign playthrough audit
        CampaignTestTimer = 2.0f;
        UE_LOG(LogTemp, Display, TEXT("DEMON CAMPAIGN TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_SHOP_TEST")).Len() > 0)
    {
        ShopTestPhase = 1;      // headless Black Market / progression self-test
        ShopTestTimer = 2.5f;
        UE_LOG(LogTemp, Display, TEXT("DEMON SHOP TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_SIDEJOB_TEST")).Len() > 0)
    {
        SideJobTestPhase = 1;   // headless side-activity self-test
        SideJobTestTimer = 2.5f;
        UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_TRAVEL_TEST")).Len() > 0)
    {
        TravelTestPhase = 1;    // headless map / fast-travel self-test
        TravelTestTimer = 2.5f;
        UE_LOG(LogTemp, Display, TEXT("DEMON TRAVEL TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_SETTINGS_TEST")).Len() > 0)
    {
        SettingsTestPhase = 1;  // headless controls/display settings self-test
        SettingsTestTimer = 2.5f;
        UE_LOG(LogTemp, Display, TEXT("DEMON SETTINGS TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_TITLE_TEST")).Len() > 0)
    {
        TitleTestPhase = 1;     // headless title/save-slot self-test
        TitleTestTimer = 2.5f;
        UE_LOG(LogTemp, Display, TEXT("DEMON TITLE TEST: armed"));
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_STREET_EVENT_NOW")).Len() > 0)
    {
        StreetEventCooldown = 0.5f;   // dev hook: trigger a street event quickly
    }
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_OWN_ALL_PROPERTIES")).Len() > 0)
    {
        if (ADemonGameState* PropGS = GetGameState<ADemonGameState>())
        {
            PropGS->Campaign.OwnedProperties = {0, 1, 2};
            PropertyIncomeTimer = 2.0f;   // dev hook: quick passive-income payout
        }
    }
}

void ADemonGameMode::BuildNavGrid()
{
    const int32 Res = 256;   // 2,097,152 cm / 256 = 8,192 cm (82 m) cells
    NavGrid.Build(Res, Res, DemonWorld::HalfMapCm);
    const FString NavDataPath = FPaths::ProjectContentDir() / TEXT("Data/nav_obstacles.json");
    FString NavText;
    if (FFileHelper::LoadFileToString(NavText, *NavDataPath))
    {
        TSharedPtr<FJsonObject> RootObj;
        const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(NavText);
        if (FJsonSerializer::Deserialize(Reader, RootObj) && RootObj.IsValid())
        {
            const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
            if (RootObj->TryGetArrayField(TEXT("obstacles"), Arr) && Arr)
            {
                for (const TSharedPtr<FJsonValue>& BV : *Arr)
                {
                    const TSharedPtr<FJsonObject>* BObjPtr = nullptr;
                    if (!BV->TryGetObject(BObjPtr) || !BObjPtr)
                    {
                        continue;
                    }
                    const TSharedPtr<FJsonObject>* MinObj = nullptr;
                    const TSharedPtr<FJsonObject>* MaxObj = nullptr;
                    if (!(*BObjPtr)->TryGetObjectField(TEXT("min"), MinObj) || !MinObj)
                    {
                        continue;
                    }
                    if (!(*BObjPtr)->TryGetObjectField(TEXT("max"), MaxObj) || !MaxObj)
                    {
                        continue;
                    }
                    double MinX = 0.0, MinY = 0.0, MaxX = 0.0, MaxY = 0.0;
                    (*MinObj)->TryGetNumberField(TEXT("x"), MinX);
                    (*MinObj)->TryGetNumberField(TEXT("y"), MinY);
                    (*MaxObj)->TryGetNumberField(TEXT("x"), MaxX);
                    (*MaxObj)->TryGetNumberField(TEXT("y"), MaxY);
                    const float PadKm = 0.02f;   // 20 m clearance
                    const FVector2D Lo((float)MinX - PadKm, (float)MinY - PadKm);
                    const FVector2D Hi((float)MaxX + PadKm, (float)MaxY + PadKm);
                    const float HalfCellKm = NavGrid.CellSizeCm() * 0.5f / DemonWorld::CmPerKm;
                    int32 X0, Y0, X1, Y1;
                    NavGrid.WorldToCell(Lo * DemonWorld::CmPerKm, X0, Y0);
                    NavGrid.WorldToCell(Hi * DemonWorld::CmPerKm, X1, Y1);
                    for (int32 CY = FMath::Max(0, Y0 - 1); CY <= FMath::Min(Res - 1, Y1 + 1); ++CY)
                    {
                        for (int32 CX = FMath::Max(0, X0 - 1); CX <= FMath::Min(Res - 1, X1 + 1); ++CX)
                        {
                            const FVector2D C = NavGrid.CellCenter(CX, CY) / DemonWorld::CmPerKm;
                            // Mark every cell whose footprint overlaps the padded box.
                            if (C.X + HalfCellKm >= Lo.X && C.X - HalfCellKm <= Hi.X &&
                                C.Y + HalfCellKm >= Lo.Y && C.Y - HalfCellKm <= Hi.Y)
                            {
                                NavGrid.SetBlocked(CX, CY, true);
                            }
                        }
                    }
                }
            }
        }
    }
    bNavReady = true;
    UE_LOG(LogTemp, Display, TEXT("DEMON NAV: grid=%dx%d cell_cm=%.0f blocked=%d"),
           Res, Res, NavGrid.CellSizeCm(), NavGrid.BlockedCount);
}

bool ADemonGameMode::FindNavPath(const FVector2D& From, const FVector2D& To, TArray<FVector2D>& OutPath) const
{
    if (!bNavReady)
    {
        OutPath.Reset();
        return false;
    }
    return NavGrid.FindPath(From, To, OutPath);
}

void ADemonGameMode::SpawnRuntimeActors()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }

    struct FNpcDef
    {
        FVector Loc;
        int32 Chapter;
        FString Archetype;
        UStaticMesh* Mesh;
    };
    struct FCarDef
    {
        FVector Loc;
        UStaticMesh* Mesh;
        int32 Chapter;
    };
    TArray<FNpcDef> NpcDefs;
    TArray<FCarDef> CarDefs;
    MissionMarkers.Reset();
    ZoneBuildings.Reset();
    ZoneRuntimeActors.Reset();
    CentralWorldActors.Reset();
    bCentralWorldActive = true;

    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        if (!Actor)
        {
            continue;
        }
        const FString Label = ActorLabel(Actor);
        if (Label.StartsWith(TEXT("Vehicle_")))
        {
            TArray<FString> Parts;
            Label.ParseIntoArray(Parts, TEXT("_"));
            const int32 Chapter = Parts.Num() >= 2 ? FCString::Atoi(*Parts[1]) : 1;
            CarDefs.Add({Actor->GetActorLocation(), DemonMarkerMesh(Actor), Chapter});
            Actor->SetActorHiddenInGame(true);
            Actor->SetActorEnableCollision(false);   // hidden markers must not block the runtime car
        }
        else if (Label.StartsWith(TEXT("Mission_")))
        {
            MissionMarkers.Add(Label, Actor->GetActorLocation());
        }
        else if (Label.StartsWith(TEXT("Building_")))
        {
            TArray<FString> Parts;
            Label.ParseIntoArray(Parts, TEXT("_"));
            const int32 Zone = Parts.Num() >= 2 ? FCString::Atoi(*Parts[1]) : 0;
            ZoneBuildings.FindOrAdd(Zone).Add(Actor);
        }
        else if (Label.StartsWith(TEXT("World_")))
        {
            // Storefront/blade signs and torii gates belong to their district
            // (streamed with its buildings); the rest of the promenade art is
            // only streamed while the player is near the central plaza.
            if (Label.StartsWith(TEXT("World_ShopSign_")) || Label.StartsWith(TEXT("World_BladeSign_")) ||
                Label.StartsWith(TEXT("World_Torii_")) || Label.StartsWith(TEXT("World_DistrictTree_")) ||
                Label.StartsWith(TEXT("World_DistrictProp_")) || Label.StartsWith(TEXT("World_RoofUnit_")) ||
                Label.StartsWith(TEXT("World_DistrictShop_")))
            {
                TArray<FString> Parts;
                Label.ParseIntoArray(Parts, TEXT("_"));
                const int32 Zone = Parts.Num() >= 3 ? FCString::Atoi(*Parts[2]) : 0;
                if (Zone >= 1 && Zone <= 8)
                {
                    ZoneBuildings.FindOrAdd(Zone).Add(Actor);
                }
            }
            else if (Label.StartsWith(TEXT("World_City_")) || Label.StartsWith(TEXT("World_Promenade")) ||
                     Label.StartsWith(TEXT("World_Crosswalk_")) || Label.StartsWith(TEXT("World_RealTree_")) ||
                     Label.StartsWith(TEXT("World_RealProp_")) || Label.StartsWith(TEXT("World_Park")) ||
                     Label.StartsWith(TEXT("World_Kiosk_")) || Label.StartsWith(TEXT("World_NeonArch_")) ||
                     Label.StartsWith(TEXT("World_Flagship_")) || Label.StartsWith(TEXT("World_Cyber_")))
            {
                CentralWorldActors.Add(Actor);
            }
        }
        else if (Label.StartsWith(TEXT("Chapter_")))
        {
            TArray<FString> Parts;
            Label.ParseIntoArray(Parts, TEXT("_"));
            const int32 Zone = Parts.Num() >= 2 ? FCString::Atoi(*Parts[1]) : 0;
            ZoneCenters.Add(Zone, Actor->GetActorLocation());
        }
        else if (Label.StartsWith(TEXT("NPC_")))
        {
            TArray<FString> Parts;
            Label.ParseIntoArray(Parts, TEXT("_"));
            const int32 Chapter = Parts.Num() >= 2 ? FCString::Atoi(*Parts[1]) : 1;
            // Archetype may contain underscores (final_boss, corporate_spy...):
            // it is everything between the chapter id and the trailing index.
            FString Archetype;
            for (int32 i = 2; i < Parts.Num() - 1; ++i)
            {
                if (i > 2)
                {
                    Archetype += TEXT("_");
                }
                Archetype += Parts[i];
            }
            if (Archetype.IsEmpty())
            {
                Archetype = TEXT("civilian");
            }
            NpcDefs.Add({Actor->GetActorLocation(), Chapter, Archetype, DemonMarkerMesh(Actor)});
            Actor->SetActorHiddenInGame(true);
            Actor->SetActorEnableCollision(false);   // hidden markers must not collide with gameplay
        }
    }

    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (GS)
    {
        GS->MinimapMarkers.Reset();
        for (const TPair<FString, FVector>& Pair : MissionMarkers)
        {
            GS->MinimapMarkers.Add(FVector2D(Pair.Value.X, Pair.Value.Y));
        }
    }

    SpawnedNpcs = 0;
    SpawnedCars = 0;

    // Remember chapter NPC archetypes + meshes for mission enemy spawns.
    for (const FNpcDef& Def : NpcDefs)
    {
        if (Def.Mesh && !DefaultNpcMesh)
        {
            DefaultNpcMesh = Def.Mesh;
        }
        if (Def.Mesh && Def.Archetype == TEXT("final_boss"))
        {
            FinalBossMesh = Def.Mesh;
        }
        if (Def.Mesh && !Def.Archetype.IsEmpty() && !ArchetypeMesh.Contains(Def.Archetype))
        {
            ArchetypeMesh.Add(Def.Archetype, Def.Mesh);
        }
        if (!Def.Archetype.IsEmpty() && !ChapterArchetype.Contains(Def.Chapter))
        {
            ChapterArchetype.Add(Def.Chapter, Def.Archetype);
        }
    }

    for (const FNpcDef& Def : NpcDefs)
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ADemonNPC* Npc = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(),
                                                       FVector(Def.Loc.X, Def.Loc.Y, 2.0f),
                                                       FRotator::ZeroRotator, Params);
        if (Npc)
        {
            const FVector GroundLoc(Def.Loc.X, Def.Loc.Y, 2.0f);
            Npc->InitFromMarker(Def.Chapter, Def.Archetype, GroundLoc);
            Npc->SetBodyMesh(Def.Mesh);   // imported FBX mesh from the marker
            ZoneRuntimeActors.FindOrAdd(Def.Chapter).Add(Npc);
            ++SpawnedNpcs;
        }
    }

    for (const FCarDef& Def : CarDefs)
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ADemonCar* Car = World->SpawnActor<ADemonCar>(ADemonCar::StaticClass(),
                                                       FVector(Def.Loc.X, Def.Loc.Y, 50.0f),
                                                       FRotator::ZeroRotator, Params);
        if (Car)
        {
            Car->SetBodyMesh(Def.Mesh);   // imported FBX mesh from the marker
        if (GS)
        {
            Car->ApplyVehicleTuning(GS->Campaign.VehicleEngineLevel, GS->Campaign.VehicleHandlingLevel,
                                    GS->Campaign.VehicleArmorLevel, GS->Campaign.VehiclePaint, false);
        }
            if (!DeliveryCarMesh)
            {
                DeliveryCarMesh = Def.Mesh;
            }
            if (!FirstCar)
            {
                FirstCar = Car;
            }
            if (Def.Chapter == 1)
            {
                UE_LOG(LogTemp, Display, TEXT("DEMON CAR SPAWN: %s at (%.0f, %.0f) mesh=%s"),
                       *Car->GetName(), Def.Loc.X, Def.Loc.Y,
                       Def.Mesh ? *Def.Mesh->GetName() : TEXT("none"));
            }
            ZoneRuntimeActors.FindOrAdd(Def.Chapter).Add(Car);
            ++SpawnedCars;
        }
    }

    // --- Ambient pedestrians around every chapter zone (GTA-style crowds):
    // civilians wander near their homes, flee if attacked, never aggro.
    // District 1 (spawn) gets 16; the other seven districts get 8 each.
    {
        UStaticMesh* CivilianMesh = nullptr;
        for (const FNpcDef& D : NpcDefs)
        {
            if (D.Chapter == 1 && D.Archetype == TEXT("civilian"))
            {
                CivilianMesh = D.Mesh;
                break;
            }
        }
        if (!CivilianMesh && NpcDefs.Num() > 0)
        {
            CivilianMesh = NpcDefs[0].Mesh;
        }
        int32 AmbientPeds = 0;
        int32 AmbientZones = 0;
        for (int32 Zone = 1; Zone <= 8; ++Zone)
        {
            const FVector* ZoneLoc = ZoneCenters.Find(Zone);
            if (!ZoneLoc)
            {
                continue;
            }
            const int32 Count = (Zone == 1) ? 26 : 8;
            int32 SpawnedHere = 0;
            for (int32 i = 0; i < Count; ++i)
            {
                const float Ang = i * 2.39996f;   // golden angle scatter
                const float R = 2600.0f + (i % 6) * 1300.0f;
                const float OX = FMath::Cos(Ang) * R;
                const float OY = FMath::Sin(Ang) * R;
                // Keep clear of the zone's fountain (-130 m, -30 m) and statue.
                float AdjX = OX;
                float AdjY = OY;
                if (FVector2D::Distance(FVector2D(OX, OY), FVector2D(-13000.0f, -3000.0f)) < 1800.0f)
                {
                    AdjX += 2200.0f; AdjY += 1600.0f;
                }
                if (FVector2D::Distance(FVector2D(OX, OY), FVector2D(18500.0f, 5500.0f)) < 1200.0f)
                {
                    AdjX -= 1500.0f; AdjY -= 1800.0f;
                }
                const FVector Loc(ZoneLoc->X + AdjX, ZoneLoc->Y + AdjY, 2.0f);
                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                ADemonNPC* Npc = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(), Loc, FRotator::ZeroRotator, Params);
                if (Npc)
                {
                    Npc->InitFromMarker(Zone, TEXT("civilian"), Loc);
                    Npc->SetBodyMesh(CivilianMesh);
                    ZoneRuntimeActors.FindOrAdd(Zone).Add(Npc);
                    ++AmbientPeds;
                    ++SpawnedHere;
                    ++SpawnedNpcs;
                }
            }
            if (SpawnedHere > 0)
            {
                ++AmbientZones;
            }
        }
        // Bespoke-pipeline showcase pedestrians in Neo-Kyoto: a shopkeeper
        // behind the night-market counter and a street dancer by the promenade.
        if (const FVector* Zone1 = ZoneCenters.Find(1))
        {
            struct FBespokePed { FVector Loc; float Yaw; const TCHAR* Clip; };
            const FBespokePed Extras[] = {
                {FVector(Zone1->X + 8200.0f, Zone1->Y + 2530.0f, 22.0f), -90.0f, TEXT("Bespoke_Shopkeeper_Loop")},
                {FVector(Zone1->X - 4300.0f, Zone1->Y + 640.0f, 2.0f), 0.0f, TEXT("Bespoke_Dance_Loop")},
            };
            for (const FBespokePed& E : Extras)
            {
                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                ADemonNPC* Npc = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(), E.Loc,
                                                              FRotator(0.0f, E.Yaw, 0.0f), Params);
                if (Npc)
                {
                    Npc->InitFromMarker(1, TEXT("civilian"), E.Loc);
                    Npc->SetBodyMesh(CivilianMesh);
                    Npc->SetBespokeIdle(E.Clip);
                    ZoneRuntimeActors.FindOrAdd(1).Add(Npc);
                    ++AmbientPeds;
                    ++SpawnedNpcs;
                }
            }
        }
        // District nightlife crowd: two extra pedestrians per district that
        // only appear while that district's nightlife window is open.
        int32 NightlifeSpawned = 0;
        for (int32 Zone = 1; Zone <= 8; ++Zone)
        {
            const FVector* ZoneLoc = ZoneCenters.Find(Zone);
            if (!ZoneLoc)
            {
                continue;
            }
            for (int32 i = 0; i < 2; ++i)
            {
                const float Ang = (Zone * 1.7f) + i * PI;
                const float R = 3400.0f + i * 1500.0f;
                const FVector Loc(ZoneLoc->X + FMath::Cos(Ang) * R, ZoneLoc->Y + FMath::Sin(Ang) * R, 2.0f);
                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                ADemonNPC* Npc = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(), Loc, FRotator::ZeroRotator, Params);
                if (Npc)
                {
                    Npc->InitFromMarker(Zone, TEXT("civilian"), Loc);
                    Npc->SetBodyMesh(CivilianMesh);
                    Npc->SetNightlifeActive(false);
                    NightlifeNpcs.Add(Npc);
                    ++NightlifeSpawned;
                    ++SpawnedNpcs;
                }
            }
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON AMBIENT: peds=%d zones=%d bespoke=2"), AmbientPeds, AmbientZones);
        UE_LOG(LogTemp, Display, TEXT("DEMON SCHEDULE: nightlife_peds=%d districts=8"), NightlifeSpawned);
    }

    // --- Ambient traffic: two cars cruising the central plaza promenade in
    // opposite lanes (zone 1) plus one looping car per other district. They
    // auto-drive, loop every 240 m, and can be carjacked by the player (F).
    UStaticMesh* TrafficMeshA = nullptr;
    UStaticMesh* TrafficMeshB = nullptr;
    {
        for (const FCarDef& D : CarDefs)
        {
            if (D.Chapter == 1)
            {
                if (!TrafficMeshA) { TrafficMeshA = D.Mesh; }
                else if (!TrafficMeshB) { TrafficMeshB = D.Mesh; break; }
            }
        }
        if (!TrafficMeshA && CarDefs.Num() > 0) { TrafficMeshA = CarDefs[0].Mesh; }
        if (!TrafficMeshB) { TrafficMeshB = TrafficMeshA; }
        int32 Traffic = 0;
        auto SpawnTraffic = [&](const FVector& Home, float YawDeg, UStaticMesh* Mesh, int32 Zone)
        {
            FActorSpawnParameters Params;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            ADemonCar* Car = World->SpawnActor<ADemonCar>(ADemonCar::StaticClass(), Home, FRotator(0.0f, YawDeg, 0.0f), Params);
            if (Car)
            {
                Car->SetBodyMesh(Mesh);
                Car->ConfigureTraffic(Home, YawDeg, 24000.0f);
                Car->SetActorHiddenInGame(false);
                ZoneRuntimeActors.FindOrAdd(Zone).Add(Car);
                ++Traffic;
            }
        };
        // Lanes at y = +-240 cm keep clear of the parked car at (+1500, 0)
        // and of the player standing at the circle centre.
        SpawnTraffic(FVector(-12000.0f, -240.0f, 90.0f), 0.0f, TrafficMeshA, 1);
        SpawnTraffic(FVector(12000.0f, 240.0f, 90.0f), 180.0f, TrafficMeshB, 1);
        for (int32 Zone = 2; Zone <= 8; ++Zone)
        {
            const FVector* ZoneLoc = ZoneCenters.Find(Zone);
            if (!ZoneLoc)
            {
                continue;
            }
            SpawnTraffic(FVector(ZoneLoc->X - 12000.0f, ZoneLoc->Y - 240.0f, 90.0f), 0.0f,
                         (Zone % 2 == 0) ? TrafficMeshB : TrafficMeshA, Zone);
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON AMBIENT: traffic=%d zones=%d"), Traffic, FMath::Min(Traffic, 9));
    }

    // --- Neon Neko collectibles: 2 lucky-cat statues per district (16 total) ---
    CollectibleActors.Reset();
    CollectibleLocations.Reset();
    CollectibleKeys.Reset();
    {
        UStaticMesh* NekoMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Bespoke/hero_neko.hero_neko"));
        if (!NekoMesh)
        {
            NekoMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
        }
        int32 SpawnedNeko = 0;
        for (int32 Zone = 1; Zone <= DemonCollectible::Zones; ++Zone)
        {
            const FVector* ZoneLoc = ZoneCenters.Find(Zone);
            if (!ZoneLoc)
            {
                continue;
            }
            for (int32 Idx = 0; Idx < DemonCollectible::PerZone; ++Idx)
            {
                const FString Key = DemonCollectible::KeyFor(Zone, Idx);
                const FVector2D Off = DemonCollectible::OffsetCm(Zone, Idx);
                const FVector Loc(ZoneLoc->X + Off.X, ZoneLoc->Y + Off.Y, 16.0f);
                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                AStaticMeshActor* Neko = World->SpawnActor<AStaticMeshActor>(
                    AStaticMeshActor::StaticClass(), Loc, FRotator(0.0f, Idx * 90.0f, 0.0f), Params);
                if (!Neko)
                {
                    continue;
                }
                if (UStaticMeshComponent* SM = Neko->GetStaticMeshComponent())
                {
                    SM->SetMobility(EComponentMobility::Movable);
                    SM->SetStaticMesh(NekoMesh);
                    SM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    SM->SetCastShadow(true);
                }
                const bool bAlready = GS && GS->Campaign.CollectiblesFound.Contains(Key);
                Neko->SetActorHiddenInGame(bAlready);
                CollectibleActors.Add(Neko);
                CollectibleLocations.Add(Loc);
                CollectibleKeys.Add(Key);
                ++SpawnedNeko;
            }
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON COLLECTIBLES: spawned=%d mesh=%s"),
               SpawnedNeko, NekoMesh ? *NekoMesh->GetName() : TEXT("none"));
    }

    // Police car mesh: prefer the bespoke interceptor, else pick a Vehicle_
    // marker whose mesh name contains "police".
    PoliceMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Bespoke/hero_police.hero_police"));
    if (!PoliceMesh)
    {
        for (const FCarDef& D : CarDefs)
        {
            if (D.Mesh && D.Mesh->GetName().ToLower().Contains(TEXT("police")))
            {
                PoliceMesh = D.Mesh;
                break;
            }
        }
    }
    if (!PoliceMesh && CarDefs.Num() > 0)
    {
        PoliceMesh = CarDefs[CarDefs.Num() - 1].Mesh;
    }
    SwatMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Bespoke/hero_swat.hero_swat"));
    HeliMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Bespoke/hero_heli.hero_heli"));
    UE_LOG(LogTemp, Display, TEXT("DEMON POLICE: mesh=%s swat=%s heli=%s"),
           PoliceMesh ? *PoliceMesh->GetName() : TEXT("none"),
           SwatMesh ? *SwatMesh->GetName() : TEXT("none"),
           HeliMesh ? *HeliMesh->GetName() : TEXT("none"));

    UE_LOG(LogTemp, Display,
           TEXT("DEMON GAMEPLAY: chapters=%d missions=%d npc_markers=%d vehicle_markers=%d spawned_npcs=%d spawned_cars=%d"),
           GS ? GS->Campaign.Chapters.Num() : 0,
           GS ? GS->Campaign.TotalMissions() : 0,
           NpcDefs.Num(), CarDefs.Num(), SpawnedNpcs, SpawnedCars);
}

void ADemonGameMode::PlayMissionDispatchVoice(const FString& MissionType)
{
    const TCHAR* Voice = TEXT("VO_Dispatch_Start");
    if (MissionType == TEXT("defeat_boss"))
    {
        Voice = TEXT("VO_Dispatch_Boss");
    }
    else if (MissionType == TEXT("defeat_enemies") ||
        MissionType == TEXT("defend_area") || MissionType == TEXT("escape_timer"))
    {
        Voice = TEXT("VO_Dispatch_Combat");
    }
    else if (MissionType == TEXT("deliver_vehicle") || MissionType == TEXT("race"))
    {
        Voice = TEXT("VO_Dispatch_Drive");
    }
    else if (MissionType == TEXT("hack_terminal") || MissionType == TEXT("gather_intel"))
    {
        Voice = TEXT("VO_Dispatch_Tech");
    }
    DemonAudio::Play(this, Voice, 0.95f);
}

void ADemonGameMode::CapturePhotoScreenshot(APlayerController* PC)
{
    UWorld* World = GetWorld();
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!World || !GS)
    {
        return;
    }
    const float Now = World->GetRealTimeSeconds();
    const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots");
    IFileManager::Get().MakeDirectory(*Dir, true);
    const FString File = Dir / FString::Printf(TEXT("DemonsPhoto_%s.png"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
    FScreenshotRequest::RequestScreenshot(File, false, false);
    GS->PhotoHideHudUntil = Now + 0.35f;
    GS->PhotoNotice = FString::Printf(TEXT("PHOTO SAVED: %s"), *File);
    GS->PhotoNoticeUntil = Now + 5.0f;
    UE_LOG(LogTemp, Display, TEXT("DEMON PHOTO: screenshot=%s"), *File);
}

void ADemonGameMode::TogglePhotoMode(APlayerController* PC)
{
    UWorld* World = GetWorld();
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!World || !GS || !PC)
    {
        return;
    }
    if (!GS->bPhotoMode)
    {
        APawn* Pawn = PC->GetPawn();
        if (!Pawn)
        {
            return;
        }
        FVector CamLoc = Pawn->GetActorLocation();
        FRotator CamRot = PC->GetControlRotation();
        if (PC->PlayerCameraManager)
        {
            CamLoc = PC->PlayerCameraManager->GetCameraLocation();
            CamRot = PC->PlayerCameraManager->GetCameraRotation();
        }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        PhotoCamera = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), CamLoc, CamRot, Params);
        if (!PhotoCamera)
        {
            return;
        }
        if (UCameraComponent* Cam = PhotoCamera->GetCameraComponent())
        {
            Cam->SetFieldOfView(60.0f);
            Cam->SetConstraintAspectRatio(false);
            // Clean still frames: no motion blur from the paused frame history.
            Cam->PostProcessBlendWeight = 1.0f;
            Cam->PostProcessSettings.bOverride_MotionBlurAmount = true;
            Cam->PostProcessSettings.MotionBlurAmount = 0.0f;
            Cam->PostProcessSettings.bOverride_MotionBlurMax = true;
            Cam->PostProcessSettings.MotionBlurMax = 0.0f;
            Cam->PostProcessSettings.bOverride_MotionBlurPerObjectSize = true;
            Cam->PostProcessSettings.MotionBlurPerObjectSize = 0.0f;
        }
        GS->bPhotoMode = true;
        GS->bPhotoHud = true;
        GS->PhotoFov = 60.0f;
        GS->PhotoNotice.Reset();
        GS->PhotoNoticeUntil = 0.0f;
        PhotoModeStartReal = World->GetRealTimeSeconds();
        UGameplayStatics::SetGamePaused(World, true);
        PC->SetViewTargetWithBlend(PhotoCamera, 0.0f);
        PC->bShowMouseCursor = false;
        FInputModeGameOnly InputMode;
        PC->SetInputMode(InputMode);
        UE_LOG(LogTemp, Display, TEXT("DEMON PHOTO: enter fov=60 loc=(%.0f, %.0f, %.0f) rot=(%.1f, %.1f)"),
               CamLoc.X, CamLoc.Y, CamLoc.Z, CamRot.Pitch, CamRot.Yaw);
    }
    else
    {
        if (PhotoCamera)
        {
            PhotoCamera->Destroy();
            PhotoCamera = nullptr;
        }
        GS->bPhotoMode = false;
        GS->bPhotoHud = true;
        GS->PhotoNotice.Reset();
        UGameplayStatics::SetGamePaused(World, false);
        if (APawn* Pawn = PC->GetPawn())
        {
            PC->SetViewTargetWithBlend(Pawn, 0.0f);
        }
        PC->bShowMouseCursor = false;
        FInputModeGameOnly InputMode;
        PC->SetInputMode(InputMode);
        UE_LOG(LogTemp, Display, TEXT("DEMON PHOTO: exit"));
    }
}

void ADemonGameMode::UpdatePhotoMode(APlayerController* PC, float Dt)
{
    UWorld* World = GetWorld();
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!World || !GS || !PC || !PhotoCamera)
    {
        return;
    }
    const float Now = World->GetRealTimeSeconds();
    if (PC->WasInputKeyJustPressed(EKeys::F9) || PC->WasInputKeyJustPressed(EKeys::Escape) ||
        PC->WasInputKeyJustPressed(EKeys::P))
    {
        TogglePhotoMode(PC);
        return;
    }
    if (PC->WasInputKeyJustPressed(EKeys::H))
    {
        GS->bPhotoHud = !GS->bPhotoHud;
        UE_LOG(LogTemp, Display, TEXT("DEMON PHOTO: hud=%d"), GS->bPhotoHud ? 1 : 0);
    }
    FRotator Rot = PhotoCamera->GetActorRotation();
    FVector Loc = PhotoCamera->GetActorLocation();
    const float KeyLook = 70.0f * Dt;
    if (PC->IsInputKeyDown(EKeys::Left)) { Rot.Yaw -= KeyLook; }
    if (PC->IsInputKeyDown(EKeys::Right)) { Rot.Yaw += KeyLook; }
    if (PC->IsInputKeyDown(EKeys::Up)) { Rot.Pitch += KeyLook; }
    if (PC->IsInputKeyDown(EKeys::Down)) { Rot.Pitch -= KeyLook; }
    const float MX = PC->GetInputAnalogKeyState(EKeys::MouseX);
    const float MY = PC->GetInputAnalogKeyState(EKeys::MouseY);
    if (FMath::Abs(MX) < 35.0f && FMath::Abs(MY) < 35.0f)
    {
        Rot.Yaw += MX * 1.2f;
        Rot.Pitch = FMath::Clamp(Rot.Pitch + MY * 1.2f, -80.0f, 80.0f);
    }
    Rot.Pitch = FMath::Clamp(Rot.Pitch, -80.0f, 80.0f);
    Rot.Roll = 0.0f;
    const FRotationMatrix RM(Rot);
    const FVector Fwd = RM.GetUnitAxis(EAxis::X);
    const FVector Right = RM.GetUnitAxis(EAxis::Y);
    const float Speed = 1200.0f * Dt * (PC->IsInputKeyDown(EKeys::LeftShift) ? 2.5f : 1.0f);
    FVector Move = FVector::ZeroVector;
    if (PC->IsInputKeyDown(EKeys::W)) { Move += Fwd; }
    if (PC->IsInputKeyDown(EKeys::S)) { Move -= Fwd; }
    if (PC->IsInputKeyDown(EKeys::D)) { Move += Right; }
    if (PC->IsInputKeyDown(EKeys::A)) { Move -= Right; }
    if (PC->IsInputKeyDown(EKeys::E) || PC->IsInputKeyDown(EKeys::SpaceBar)) { Move += FVector::UpVector; }
    if (PC->IsInputKeyDown(EKeys::Q) || PC->IsInputKeyDown(EKeys::LeftControl)) { Move -= FVector::UpVector; }
    if (!Move.IsNearlyZero())
    {
        Loc += Move.GetSafeNormal() * Speed;
    }
    const float Lim = DemonWorld::HalfMapCm - 100.0f;
    Loc.X = FMath::Clamp(Loc.X, -Lim, Lim);
    Loc.Y = FMath::Clamp(Loc.Y, -Lim, Lim);
    Loc.Z = FMath::Clamp(Loc.Z, -500.0f, 50000.0f);
    float Fov = GS->PhotoFov;
    const float Wheel = PC->GetInputAnalogKeyState(EKeys::MouseWheelAxis);
    if (!FMath::IsNearlyZero(Wheel))
    {
        Fov -= Wheel * 4.0f;
    }
    if (PC->IsInputKeyDown(EKeys::Z)) { Fov -= 40.0f * Dt; }
    if (PC->IsInputKeyDown(EKeys::X)) { Fov += 40.0f * Dt; }
    Fov = FMath::Clamp(Fov, 25.0f, 110.0f);
    GS->PhotoFov = Fov;
    PhotoCamera->SetActorLocationAndRotation(Loc, Rot);
    if (UCameraComponent* Cam = PhotoCamera->GetCameraComponent())
    {
        Cam->SetFieldOfView(Fov);
    }
    if (PC->WasInputKeyJustPressed(EKeys::Enter) || PC->WasInputKeyJustPressed(EKeys::F12))
    {
        CapturePhotoScreenshot(PC);
    }
    // Dev hook: DEMON_PHOTO_AUTOSHOT=1 captures one clean frame after entering.
    {
        static bool bAutoShot = false;
        if (!bAutoShot && Now - PhotoModeStartReal > 0.75f &&
            !FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_PHOTO_AUTOSHOT")).IsEmpty())
        {
            bAutoShot = true;
            CapturePhotoScreenshot(PC);
        }
    }
    if (!GS->PhotoNotice.IsEmpty() && Now > GS->PhotoNoticeUntil)
    {
        GS->PhotoNotice.Reset();
    }
}

bool ADemonGameMode::TryBuyProperty(int32 Index, APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    UWorld* World = GetWorld();
    if (!GS || !World || Index < 0 || Index >= DemonProperty::Count)
    {
        return false;
    }
    const float Now = World->GetRealTimeSeconds();
    FDemonCampaign& C = GS->Campaign;
    const DemonProperty::FDef& Def = DemonProperty::Def(Index);
    if (C.OwnedProperties.Contains(Index))
    {
        GS->ShowMenuNotice(TEXT("ALREADY OWNED"), Now, 2.5f);
        DemonAudio::Play(this, TEXT("SW_Interact"), 0.4f, 0.6f);
        return false;
    }
    if (C.Money < Def.Price)
    {
        GS->ShowMenuNotice(TEXT("NOT ENOUGH CASH"), Now, 2.5f);
        DemonAudio::Play(this, TEXT("SW_Interact"), 0.4f, 0.6f);
        DemonAudio::Play(this, TEXT("VO_Shop_Deny"), 0.85f);
        return false;
    }
    C.Money -= Def.Price;
    C.OwnedProperties.Add(Index);
    C.OwnedProperties.Sort();
    if (Index == 1)
    {
        C.bOwnsGarage = true;   // Dockside Garage perk: includes the Garage Pass
    }
    if (ADemonCharacter* Ch = GetShopCharacter(PC))
    {
        SyncProgression(Ch, GS);
    }
    const bool bSaved = GS->SaveCampaign();
    GS->ShowMenuNotice(FString::Printf(TEXT("BOUGHT %s  +$%d/MIN"), Def.Name, Def.IncomePerMinute), Now, 3.0f);
    DemonAudio::Play(this, TEXT("SW_Cash"), 0.5f, 1.05f);
    DemonAudio::Play(this, TEXT("VO_Shop_Buy"), 0.85f);
    UE_LOG(LogTemp, Display, TEXT("DEMON PROPERTY: bought index=%d name=%s price=%d income=%d owned=%d money=%d saved=%d"),
           Index, Def.Name, Def.Price, Def.IncomePerMinute, C.OwnedProperties.Num(), C.Money, bSaved ? 1 : 0);
    return true;
}

void ADemonGameMode::UpdatePropertyIncome(APlayerController* PC, float Dt)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    UWorld* World = GetWorld();
    if (!GS || !World)
    {
        return;
    }
    const bool bTestRunning = DriveTestPhase || StreamTestPhase || PoliceTestPhase || CarBombTestPhase ||
        CarAudioTestPhase || CombatTestPhase || DriveByTestPhase || CampaignTestPhase || ShopTestPhase ||
        SideJobTestPhase || TravelTestPhase || TitleTestPhase || SettingsTestPhase || PerfPhase != 0;
    if (bTestRunning)
    {
        return;
    }
    PropertyIncomeTimer -= Dt;
    if (PropertyIncomeTimer > 0.0f)
    {
        return;
    }
    PropertyIncomeTimer = (float)DemonProperty::IncomeIntervalSeconds;
    const int32 Income = DemonProperty::IncomeForOwned(GS->Campaign.OwnedProperties);
    if (Income <= 0)
    {
        return;
    }
    GS->Campaign.Money += Income;
    if (ADemonCharacter* Ch = GetShopCharacter(PC))
    {
        SyncProgression(Ch, GS);
    }
    const bool bSaved = GS->SaveCampaign();
    GS->ShowBanner(FString::Printf(TEXT("PROPERTY INCOME  +$%d"), Income), 0, 2.8f);
    GS->ShowSubtitle(FString::Printf(TEXT("[PROPERTY] Passive income +$%d"), Income),
                     World->GetRealTimeSeconds(), 4.0f);
    UE_LOG(LogTemp, Display, TEXT("DEMON PROPERTY: income +$%d owned=%d money=%d saved=%d"),
           Income, GS->Campaign.OwnedProperties.Num(), GS->Campaign.Money, bSaved ? 1 : 0);
}

void ADemonGameMode::UpdateCollectibles(APawn* Player, ADemonGameState* GS, float Dt)
{
    UWorld* World = GetWorld();
    if (!World || !GS || CollectibleActors.Num() == 0)
    {
        return;
    }
    const float Now = World->GetTimeSeconds();
    const FVector PlayerLoc = Player ? Player->GetActorLocation() : FVector::ZeroVector;
    for (int32 i = 0; i < CollectibleActors.Num(); ++i)
    {
        AActor* A = CollectibleActors[i];
        if (!A || A->IsHidden() || !CollectibleLocations.IsValidIndex(i) || !CollectibleKeys.IsValidIndex(i))
        {
            continue;
        }
        const FVector Base = CollectibleLocations[i];
        // Gentle bob + spin so the gold statues read as collectibles.
        if (FVector::DistSquared2D(PlayerLoc, Base) < 12000.0f * 12000.0f)
        {
            A->SetActorLocation(FVector(Base.X, Base.Y, Base.Z + 8.0f + 7.0f * FMath::Sin(Now * 2.0f + i * 0.9f)));
            A->SetActorRotation(FRotator(0.0f, Now * 55.0f + i * 37.0f, 0.0f));
        }
        if (!Player)
        {
            continue;
        }
        const float Dist2D = FVector2D::Distance(FVector2D(PlayerLoc.X, PlayerLoc.Y), FVector2D(Base.X, Base.Y));
        if (Dist2D > 240.0f || FMath::Abs(PlayerLoc.Z - Base.Z) > 350.0f)
        {
            continue;
        }
        const FString Key = CollectibleKeys[i];
        if (GS->Campaign.CollectiblesFound.Contains(Key))
        {
            continue;
        }
        GS->Campaign.CollectiblesFound.Add(Key);
        // Skyline Penthouse perk: +10% cash and XP from Neon Neko finds.
        const float NekoPerk = GS->Campaign.OwnedProperties.Contains(2) ? 1.10f : 1.0f;
        const int32 NekoMoney = FMath::RoundToInt(DemonCollectible::RewardMoney * NekoPerk);
        const int32 NekoXP = FMath::RoundToInt(DemonCollectible::RewardXP * NekoPerk);
        GS->Campaign.Money += NekoMoney;
        GS->Campaign.XP += NekoXP;
        const int32 Total = GS->Campaign.CollectiblesFound.Num();
        const bool bAll = Total >= DemonCollectible::Count;
        if (bAll)
        {
            GS->Campaign.Money += FMath::RoundToInt(DemonCollectible::CompleteBonusMoney * NekoPerk);
            GS->Campaign.XP += FMath::RoundToInt(DemonCollectible::CompleteBonusXP * NekoPerk);
        }
        if (ADemonCharacter* Ch = GetShopCharacter(World->GetFirstPlayerController()))
        {
            SyncProgression(Ch, GS);
        }
        A->SetActorHiddenInGame(true);
        GS->SaveCampaign();
        GS->ShowBanner(bAll
            ? FString::Printf(TEXT("ALL NEON NEKO FOUND!   +$%d   +%d XP"),
                              DemonCollectible::CompleteBonusMoney, DemonCollectible::CompleteBonusXP)
            : FString::Printf(TEXT("NEON NEKO %d/%d   +$%d   +%d XP"), Total, DemonCollectible::Count,
                              NekoMoney, NekoXP), 0, 3.2f);
        DemonAudio::Play(this, TEXT("SW_Pickup"), 0.85f);
        DemonAudio::Play(this, TEXT("SW_Cash"), 0.5f);
        DemonAudio::Play(this, bAll ? TEXT("VO_Collectible_All") : TEXT("VO_Collectible"), 0.95f);
        GS->ShowSubtitle(FString::Printf(TEXT("[NEKO] Lucky cat recovered (%d/%d)"), Total, DemonCollectible::Count),
                         World->GetRealTimeSeconds(), 4.5f);
        UE_LOG(LogTemp, Display, TEXT("DEMON COLLECTIBLE: picked key=%s total=%d money=%d xp=%d all=%d"),
               *Key, Total, GS->Campaign.Money, GS->Campaign.XP, bAll ? 1 : 0);
    }
    GS->CollectibleMarkers.Reset();
    for (int32 i = 0; i < CollectibleActors.Num(); ++i)
    {
        const AActor* A = CollectibleActors[i];
        if (A && !A->IsHidden() && CollectibleLocations.IsValidIndex(i))
        {
            GS->CollectibleMarkers.Add(FVector2D(CollectibleLocations[i].X, CollectibleLocations[i].Y));
        }
    }
}

void ADemonGameMode::CleanupStreetEventActors()
{
    if (StreetEventProp)
    {
        StreetEventProp->Destroy();
        StreetEventProp = nullptr;
    }
    if (StreetEventTarget)
    {
        if (!StreetEventTarget->bDead)
        {
            StreetEventTarget->SetActorHiddenInGame(true);
            StreetEventTarget->SetActorTickEnabled(false);
            StreetEventTarget->SetActorEnableCollision(false);
            StreetEventTarget->bDead = true;
        }
        StreetEventTarget = nullptr;
    }
}

void ADemonGameMode::TryStartStreetEvent(APlayerController* PC)
{
    UWorld* World = GetWorld();
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!World || !GS || !Pawn || ActiveStreetEvent != DemonStreetEvent::None)
    {
        return;
    }
    if (ActiveSideJob != DemonSideJob::None)
    {
        return;
    }
    int32 Type = FMath::RandRange(1, DemonStreetEvent::TypeCount);
    const FString TypeEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_STREET_EVENT_TYPE"));
    if (!TypeEnv.IsEmpty())
    {
        Type = FMath::Clamp(FCString::Atoi(*TypeEnv), 1, DemonStreetEvent::TypeCount);
    }
    // Pick the nearest unlocked district, with a 30% chance of another district.
    const FVector PLoc = Pawn->GetActorLocation();
    const FVector2D P2D(PLoc.X, PLoc.Y);
    int32 NearestZone = 1;
    float BestDist = 1.0e12f;
    TArray<int32> UnlockedZones;
    for (const auto& Pair : ZoneCenters)
    {
        if (Pair.Key > GS->Campaign.UnlockedChapter)
        {
            continue;
        }
        UnlockedZones.Add(Pair.Key);
        const float D = FVector2D::Distance(P2D, FVector2D(Pair.Value.X, Pair.Value.Y));
        if (D < BestDist)
        {
            BestDist = D;
            NearestZone = Pair.Key;
        }
    }
    int32 Zone = NearestZone;
    if (UnlockedZones.Num() > 1 && FMath::FRand() < 0.30f)
    {
        Zone = UnlockedZones[FMath::RandRange(0, UnlockedZones.Num() - 1)];
    }
    const FVector* ZoneLoc = ZoneCenters.Find(Zone);
    if (!ZoneLoc)
    {
        Zone = 1;
        ZoneLoc = ZoneCenters.Find(1);
    }
    if (!ZoneLoc)
    {
        return;
    }
    FVector Fwd = Pawn->GetActorForwardVector();
    Fwd.Z = 0.0f;
    if (!Fwd.Normalize())
    {
        Fwd = FVector(1.0f, 0.0f, 0.0f);
    }
    const FVector2D F2D(Fwd.X, Fwd.Y);
    const bool bNear = !FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_STREET_EVENT_NEAR")).IsEmpty();
    const bool bClose = !FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_STREET_EVENT_CLOSE")).IsEmpty();
    const float NearDist = bClose ? 150.0f : 480.0f;
    FVector2D Origin;
    if (bNear)
    {
        Origin = P2D + F2D * NearDist;
    }
    else
    {
        const float Ang = FMath::FRandRange(0.0f, 2.0f * PI);
        const float Rad = FMath::FRandRange(2600.0f, 9000.0f);
        Origin = FVector2D(ZoneLoc->X + FMath::Cos(Ang) * Rad, ZoneLoc->Y + FMath::Sin(Ang) * Rad);
    }

    CleanupStreetEventActors();
    ActiveStreetEvent = Type;
    StreetEventDistrict = Zone;
    StreetEventStage = 0;
    StreetEventTimeLeft = DemonStreetEvent::DurationSeconds(Type);
    StreetEventLogTimer = 0.0f;
    StreetEventHold = 0.0f;
    StreetEventPoints.Reset();

    if (Type == DemonStreetEvent::Stash || Type == DemonStreetEvent::HotWheels || Type == DemonStreetEvent::Vault)
    {
        StreetEventPoints.Add(Origin);
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        if (Cube)
        {
            FActorSpawnParameters Params;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            AStaticMeshActor* Prop = World->SpawnActor<AStaticMeshActor>(
                AStaticMeshActor::StaticClass(), FVector(Origin.X, Origin.Y, 85.0f), FRotator(0.0f, 45.0f, 0.0f), Params);
            if (Prop)
            {
                if (UStaticMeshComponent* SM = Prop->GetStaticMeshComponent())
                {
                    SM->SetMobility(EComponentMobility::Movable);
                    SM->SetStaticMesh(Cube);
                    SM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    SM->SetRelativeScale3D(FVector(0.65f, 0.65f, 0.65f));
                    if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(
                            nullptr, TEXT("/Game/Materials/M_NeonAmber.M_NeonAmber")))
                    {
                        SM->SetMaterial(0, Mat);
                    }
                }
                StreetEventProp = Prop;
            }
        }
    }
    else if (Type == DemonStreetEvent::Bounty)
    {
        const TCHAR* Arch = (Zone % 3 == 1) ? TEXT("yakuza") : ((Zone % 3 == 2) ? TEXT("racer") : TEXT("corporate_spy"));
        ADemonNPC* Target = SpawnSideJobNpc(Zone, Arch, Origin);
        if (!Target)
        {
            ActiveStreetEvent = DemonStreetEvent::None;
            return;
        }
        Target->MaxHealth = 160.0f;
        Target->Health = 160.0f;
        Target->bIsBoss = false;
        StreetEventTarget = Target;
        StreetEventPoints.Add(Origin);
    }
    else if (Type == DemonStreetEvent::NeonRush)
    {
        if (bNear)
        {
            StreetEventPoints.Add(Origin);
            StreetEventPoints.Add(Origin + F2D * 900.0f);
            StreetEventPoints.Add(Origin + F2D * 1800.0f);
        }
        else
        {
            StreetEventPoints.Add(Origin);
            StreetEventPoints.Add(Origin + FVector2D(4200.0f, 2600.0f));
            StreetEventPoints.Add(Origin + FVector2D(-1800.0f, 6200.0f));
        }
    }

    if (StreetEventPoints.Num() == 0)
    {
        ActiveStreetEvent = DemonStreetEvent::None;
        CleanupStreetEventActors();
        return;
    }
    GS->StreetEventMarkerWorld = StreetEventPoints[0];
    const float Dist = FVector2D::Distance(P2D, StreetEventPoints[0]);
    const TCHAR* Name = DemonStreetEvent::NameForType(Type);
    GS->StreetEventText = FString::Printf(TEXT("STREET EVENT: %s  %.0f m  %.0fs"),
                                          Name, Dist / 100.0f, FMath::Max(0.0f, StreetEventTimeLeft));
    GS->ShowBanner(FString::Printf(TEXT("STREET EVENT: %s"), Name), 0, 2.6f);
    GS->ShowSubtitle(FString::Printf(TEXT("[SCANNER] Street event: %s"), Name),
                     World->GetRealTimeSeconds(), 4.5f);
    DemonAudio::Play(this, TEXT("VO_Event_Start"), 0.9f);
    UE_LOG(LogTemp, Display, TEXT("DEMON EVENT: started type=%d name=%s district=%d at (%.0f, %.0f) time=%.0f reward=%d xp=%d"),
           Type, DemonStreetEvent::TagForType(Type), Zone, Origin.X, Origin.Y,
           StreetEventTimeLeft, DemonStreetEvent::RewardMoney(Type), DemonStreetEvent::RewardXP(Type));
}

void ADemonGameMode::UpdateStreetEvent(APawn* Player, APlayerController* PC, float Dt)
{
    UWorld* World = GetWorld();
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!World || !GS)
    {
        return;
    }
    // Never auto-spawn events during scripted headless self-tests or perf runs.
    const bool bTestRunning = DriveTestPhase || StreamTestPhase || PoliceTestPhase || CarBombTestPhase ||
        CarAudioTestPhase || CombatTestPhase || DriveByTestPhase || CampaignTestPhase || ShopTestPhase ||
        SideJobTestPhase || TravelTestPhase || TitleTestPhase || SettingsTestPhase || PerfPhase != 0;
    if (bTestRunning)
    {
        return;
    }
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn)
    {
        Pawn = Player;
    }
    if (ActiveStreetEvent == DemonStreetEvent::None)
    {
        GS->StreetEventText.Reset();
        GS->StreetEventMarkerWorld = FVector2D(0.0f, 0.0f);
        if (Pawn && ActiveSideJob == DemonSideJob::None)
        {
            StreetEventCooldown -= Dt;
            if (StreetEventCooldown <= 0.0f)
            {
                StreetEventCooldown = FMath::FRandRange(26.0f, 42.0f);
                TryStartStreetEvent(PC);
            }
        }
        return;
    }
    if (!Pawn)
    {
        return;
    }
    StreetEventTimeLeft -= Dt;
    StreetEventLogTimer -= Dt;
    if (StreetEventTimeLeft <= 0.0f)
    {
        FailStreetEvent(TEXT("time expired"));
        return;
    }
    const FVector PLoc = Pawn->GetActorLocation();
    const FVector2D P2D(PLoc.X, PLoc.Y);
    const int32 Type = ActiveStreetEvent;
    const float Now = World->GetTimeSeconds();

    if (Type == DemonStreetEvent::Stash || Type == DemonStreetEvent::HotWheels || Type == DemonStreetEvent::Vault)
    {
        const FVector2D P = StreetEventPoints[0];
        if (StreetEventProp)
        {
            StreetEventProp->SetActorLocation(FVector(P.X, P.Y, 90.0f + 12.0f * FMath::Sin(Now * 3.0f)));
            StreetEventProp->SetActorRotation(FRotator(0.0f, Now * 80.0f, 45.0f));
        }
        const float Dist = FVector2D::Distance(P2D, P);
        const bool bNeedVehicle = Type == DemonStreetEvent::HotWheels;
        const bool bVault = Type == DemonStreetEvent::Vault;
        const bool bInVehicle = Cast<ADemonCar>(Pawn) != nullptr;
        if (bVault)
        {
            if (Dist <= 320.0f)
            {
                StreetEventHold += Dt;
                if (StreetEventHold >= 6.0f)
                {
                    CompleteStreetEvent(PC);
                    return;
                }
            }
            else
            {
                StreetEventHold = FMath::Max(0.0f, StreetEventHold - Dt * 0.5f);
            }
            GS->StreetEventMarkerWorld = P;
            GS->StreetEventText = FString::Printf(TEXT("STREET EVENT: VAULT CRACK - hold zone  %.0f m  %.0fs  %.0f%%"),
                                                  Dist / 100.0f, FMath::Max(0.0f, StreetEventTimeLeft),
                                                  FMath::Clamp(StreetEventHold / 6.0f, 0.0f, 1.0f) * 100.0f);
        }
        else
        {
            if (Dist <= (bNeedVehicle ? 340.0f : 280.0f) && (!bNeedVehicle || bInVehicle))
            {
                CompleteStreetEvent(PC);
                return;
            }
            GS->StreetEventMarkerWorld = P;
            GS->StreetEventText = bNeedVehicle
                ? FString::Printf(TEXT("STREET EVENT: HOT WHEELS - drop  %.0f m  %.0fs (vehicle)"),
                                  Dist / 100.0f, FMath::Max(0.0f, StreetEventTimeLeft))
                : FString::Printf(TEXT("STREET EVENT: STASH DROP  %.0f m  %.0fs"),
                                  Dist / 100.0f, FMath::Max(0.0f, StreetEventTimeLeft));
        }
    }
    else if (Type == DemonStreetEvent::Bounty)
    {
        if (!StreetEventTarget || StreetEventTarget->bDead)
        {
            CompleteStreetEvent(PC);
            return;
        }
        const FVector TL = StreetEventTarget->GetActorLocation();
        const FVector2D P(TL.X, TL.Y);
        const float Dist = FVector2D::Distance(P2D, P);
        GS->StreetEventMarkerWorld = P;
        GS->StreetEventText = FString::Printf(TEXT("STREET EVENT: BOUNTY  %.0f m  %.0fs"),
                                              Dist / 100.0f, FMath::Max(0.0f, StreetEventTimeLeft));
    }
    else if (Type == DemonStreetEvent::NeonRush)
    {
        if (!StreetEventPoints.IsValidIndex(StreetEventStage))
        {
            FailStreetEvent(TEXT("bad route"));
            return;
        }
        if (FVector2D::Distance(P2D, StreetEventPoints[StreetEventStage]) <= 600.0f)
        {
            ++StreetEventStage;
            if (StreetEventStage >= StreetEventPoints.Num())
            {
                CompleteStreetEvent(PC);
                return;
            }
            GS->StreetEventMarkerWorld = StreetEventPoints[StreetEventStage];
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.15f);
            UE_LOG(LogTemp, Display, TEXT("DEMON EVENT: rush checkpoint=%d/%d at (%.0f, %.0f)"),
                   StreetEventStage, StreetEventPoints.Num(), PLoc.X, PLoc.Y);
        }
        const FVector2D Cur = StreetEventPoints[StreetEventStage];
        const float Dist = FVector2D::Distance(P2D, Cur);
        GS->StreetEventMarkerWorld = Cur;
        GS->StreetEventText = FString::Printf(TEXT("STREET EVENT: NEON RUSH - checkpoint %d/%d  %.0f m  %.0fs"),
                                              StreetEventStage + 1, StreetEventPoints.Num(),
                                              Dist / 100.0f, FMath::Max(0.0f, StreetEventTimeLeft));
    }
    if (StreetEventLogTimer <= 0.0f)
    {
        StreetEventLogTimer = 2.0f;
        UE_LOG(LogTemp, Display, TEXT("DEMON EVENT: progress type=%d stage=%d time=%.1f text=%s"),
               Type, StreetEventStage, StreetEventTimeLeft, *GS->StreetEventText);
    }
}

void ADemonGameMode::CompleteStreetEvent(APlayerController* PC)
{
    if (ActiveStreetEvent == DemonStreetEvent::None)
    {
        return;
    }
    const int32 Type = ActiveStreetEvent;
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    // Skyline Penthouse perk: +10% cash and XP from street events.
    const float PerkScale = (GS && GS->Campaign.OwnedProperties.Contains(2)) ? 1.10f : 1.0f;
    const int32 Reward = FMath::RoundToInt(DemonStreetEvent::RewardMoney(Type) * PerkScale);
    const int32 RewardXP = FMath::RoundToInt(DemonStreetEvent::RewardXP(Type) * PerkScale);
    const TCHAR* Tag = DemonStreetEvent::TagForType(Type);
    CleanupStreetEventActors();
    StreetEventHold = 0.0f;
    if (GS)
    {
        GS->Campaign.Money += Reward;
        GS->Campaign.XP += RewardXP;
        if (ADemonCharacter* Ch = GetShopCharacter(PC))
        {
            SyncProgression(Ch, GS);
        }
        const bool bSaved = GS->SaveCampaign();
        GS->StreetEventText.Reset();
        GS->StreetEventMarkerWorld = FVector2D(0.0f, 0.0f);
        GS->ShowBanner(FString::Printf(TEXT("STREET EVENT COMPLETE!   +$%d   +%d XP"), Reward, RewardXP), 0, 3.0f);
        if (GetWorld())
        {
            GS->ShowSubtitle(FString::Printf(TEXT("[SCANNER] %s complete. +$%d"),
                                             DemonStreetEvent::NameForType(Type), Reward),
                             GetWorld()->GetRealTimeSeconds(), 4.5f);
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON EVENT: complete type=%d name=%s district=%d reward=%d xp=%d money=%d saved=%d"),
               Type, Tag, StreetEventDistrict, Reward, RewardXP, GS->Campaign.Money, bSaved ? 1 : 0);
    }
    DemonAudio::Play(this, TEXT("SW_MissionPass"), 0.8f);
    DemonAudio::Play(this, TEXT("SW_Cash"), 0.45f);
    DemonAudio::Play(this, TEXT("VO_Event_Pass"), 0.95f);
    ActiveStreetEvent = DemonStreetEvent::None;
    StreetEventStage = 0;
    StreetEventTimeLeft = 0.0f;
    StreetEventHold = 0.0f;
    StreetEventPoints.Reset();
    StreetEventCooldown = FMath::FRandRange(28.0f, 42.0f);
}

void ADemonGameMode::FailStreetEvent(const TCHAR* Reason)
{
    if (ActiveStreetEvent == DemonStreetEvent::None)
    {
        return;
    }
    const int32 Type = ActiveStreetEvent;
    const int32 District = StreetEventDistrict;
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    CleanupStreetEventActors();
    if (GS)
    {
        GS->StreetEventText.Reset();
        GS->StreetEventMarkerWorld = FVector2D(0.0f, 0.0f);
        GS->ShowBanner(TEXT("STREET EVENT FAILED"), 1, 2.5f);
        if (GetWorld())
        {
            GS->ShowSubtitle(TEXT("[SCANNER] Street event expired."), GetWorld()->GetRealTimeSeconds(), 4.0f);
        }
    }
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.4f, 0.55f);
    DemonAudio::Play(this, TEXT("VO_Event_Fail"), 0.9f);
    UE_LOG(LogTemp, Display, TEXT("DEMON EVENT: failed type=%d name=%s district=%d reason=%s"),
           Type, DemonStreetEvent::TagForType(Type), District, Reason);
    ActiveStreetEvent = DemonStreetEvent::None;
    StreetEventStage = 0;
    StreetEventTimeLeft = 0.0f;
    StreetEventHold = 0.0f;
    StreetEventPoints.Reset();
    StreetEventCooldown = FMath::FRandRange(22.0f, 32.0f);
}

bool ADemonGameMode::StartMissionReplay(int32 ChapterId, int32 MissionId, APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC)
    {
        return false;
    }
    GS->EnsureLoaded();
    FDemonCampaign& C = GS->Campaign;
    const FDemonChapter* FoundCh = nullptr;
    const FDemonMission* FoundM = nullptr;
    for (const FDemonChapter& Ch : C.Chapters)
    {
        if (Ch.Id != ChapterId)
        {
            continue;
        }
        for (const FDemonMission& M : Ch.Missions)
        {
            if (M.Id == MissionId)
            {
                FoundCh = &Ch;
                FoundM = &M;
                break;
            }
        }
        break;
    }
    if (!FoundCh || !FoundM)
    {
        return false;
    }
    const FString Key = FString::Printf(TEXT("%d.%d"), ChapterId, MissionId);
    if (!C.CompletedMissions.Contains(Key))
    {
        return false;
    }
    const FString MarkerKey = FString::Printf(TEXT("Mission_%d_%d"), ChapterId, MissionId);
    const FVector* Loc = MissionMarkers.Find(MarkerKey);
    if (!Loc)
    {
        return false;
    }
    ActiveChapter = ChapterId;
    ActiveMission = MissionId;
    ActiveMarker = FVector2D(Loc->X, Loc->Y);
    Tracker.Configure(*FoundM);
    if (FoundM->Type == TEXT("race") && Tracker.Checkpoints.Num() > 0)
    {
        ActiveMarker = Tracker.Checkpoints[0];
    }
    else if (FoundM->Type == TEXT("gather_intel"))
    {
        ActiveMarker = Tracker.NextGatherPoint();
    }
    PrevMissionProgress = 0;
    PrepareMissionContent(ChapterId, *FoundM);
    bHasActiveMission = true;
    bReplayingMission = true;
    ReplayChapterId = ChapterId;
    ReplayMissionId = MissionId;
    ReplayElapsed = 0.0f;
    ReplayBaseMoney = FoundM->Money;
    ReplayBaseXP = FoundM->XP;
    GS->ActiveMissionText = FString::Printf(TEXT("REPLAY - %s"), *Tracker.ProgressText());
    GS->ActiveMarkerWorld = ActiveMarker;
    const int32 RewardMoney = DemonReplay::RewardMoney(ReplayBaseMoney);
    const int32 RewardXP = DemonReplay::RewardXP(ReplayBaseXP);
    GS->MissionIntroTitle = FoundM->Title;
    GS->MissionIntroSub = FString::Printf(TEXT("REPLAY  -  CHAPTER %d  -  REWARD $%d  +%d XP  (50%%)"),
                                          ChapterId, RewardMoney, RewardXP);
    GS->MissionIntroTimer = 4.0f;
    if (GetWorld())
    {
        GS->ShowSubtitle(FString::Printf(TEXT("[DISPATCH] Replay: %s"), *FoundM->Title),
                         GetWorld()->GetRealTimeSeconds(), 4.5f);
    }
    PlayMissionDispatchVoice(FoundM->Type);
    ClosePauseMenu(PC);
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.1f);
    UE_LOG(LogTemp, Display, TEXT("DEMON REPLAY: started chapter=%d mission=%d key=%s title=%s reward=%d xp=%d"),
           ChapterId, MissionId, *Key, *FoundM->Title, RewardMoney, RewardXP);
    return true;
}

void ADemonGameMode::PrepareActiveMission()
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS)
    {
        return;
    }
    GS->EnsureLoaded();
    bHasActiveMission = false;
    const FDemonCampaign& C = GS->Campaign;
    for (int32 ci = 0; ci < C.Chapters.Num(); ++ci)
    {
        const FDemonChapter& Ch = C.Chapters[ci];
        if (Ch.Id > C.UnlockedChapter)
        {
            continue;
        }
        for (const FDemonMission& M : Ch.Missions)
        {
            const FString Key = FString::Printf(TEXT("%d.%d"), Ch.Id, M.Id);
            if (C.CompletedMissions.Contains(Key))
            {
                continue;
            }
            const FString MarkerKey = FString::Printf(TEXT("Mission_%d_%d"), Ch.Id, M.Id);
            const FVector* Loc = MissionMarkers.Find(MarkerKey);
            if (!Loc)
            {
                continue;  // no marker for this mission in this level
            }
            ActiveChapter = Ch.Id;
            ActiveMission = M.Id;
            ActiveMarker = FVector2D(Loc->X, Loc->Y);
            Tracker.Configure(M);
            // Race missions route through their data-driven checkpoints: the
            // first checkpoint (absolute km) replaces the generic marker so the
            // HUD arrow/marker starts on the actual route.
            if (M.Type == TEXT("race") && Tracker.Checkpoints.Num() > 0)
            {
                ActiveMarker = Tracker.Checkpoints[0];
            }
            else if (M.Type == TEXT("gather_intel"))
            {
                ActiveMarker = Tracker.NextGatherPoint();
            }
            PrevMissionProgress = 0;
            PrepareMissionContent(Ch.Id, M);
            bHasActiveMission = true;
            GS->ActiveMissionText = Tracker.ProgressText();
            GS->ActiveMarkerWorld = ActiveMarker;
            // Cinematic mission briefing card + dispatch subtitle.
            GS->MissionIntroTitle = M.Title;
            GS->MissionIntroSub = FString::Printf(TEXT("CHAPTER %d  -  %s    [%s]    REWARD $%d  +%d XP"),
                                                  Ch.Id, *Ch.Name.Replace(TEXT("_"), TEXT(" ")).ToUpper(),
                                                  *M.Type.ToUpper(), M.Money, M.XP);
            GS->MissionIntroTimer = 4.8f;
            if (GetWorld())
            {
                GS->ShowSubtitle(FString::Printf(TEXT("[DISPATCH] %s"), *M.Title),
                                 GetWorld()->GetRealTimeSeconds(), 5.0f);
            }
            PlayMissionDispatchVoice(M.Type);
            return;
        }
    }
    GS->ActiveMissionText = TEXT("All available missions complete");
    GS->ActiveMarkerWorld = FVector2D(0.0f, 0.0f);
}

void ADemonGameMode::PrepareMissionContent(int32 ChapterId, const FDemonMission& Mission)
{
    CleanupMissionContent();
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    const bool bBoss = Mission.Type == TEXT("defeat_boss");
    const bool bDefend = Mission.Type == TEXT("defend_area");
    if (!bBoss && Mission.Type != TEXT("defeat_enemies") && !bDefend)
    {
        return;
    }
    // Only aggressive, combat-capable archetypes: "yakuza" (ranged),
    // "racer" (fast melee chaser) and "corporate_spy" (ranged). Passive crowd
    // archetypes (civilian/monk/dock_worker/cyber_punk) never fight back, so a
    // "defeat enemies" mission must not spawn those. Chapter 8's boss is the
    // final_boss (the 15-strong enemy squad stays yakuza, not 15 bosses).
    FString Arch = TEXT("yakuza");
    if (bBoss && ChapterId == 8)
    {
        Arch = TEXT("final_boss");
    }
    else if (ChapterId == 3)
    {
        Arch = TEXT("racer");
    }
    else if (ChapterId == 4)
    {
        Arch = TEXT("corporate_spy");
    }
    UStaticMesh* Mesh = DefaultNpcMesh;
    if (Arch == TEXT("final_boss") && FinalBossMesh)
    {
        Mesh = FinalBossMesh;
    }
    else if (TObjectPtr<UStaticMesh>* Found = ArchetypeMesh.Find(Arch))
    {
        Mesh = *Found;
    }
    const int32 Count = bDefend ? 4 : (bBoss ? 1 : FMath::Clamp(Mission.Count, 1, 24));
    for (int32 i = 0; i < Count; ++i)
    {
        FVector Loc;
        if (bBoss)
        {
            Loc = FVector(ActiveMarker.X + 260.0f, ActiveMarker.Y, 2.0f);
        }
        else if (bDefend)
        {
            // Attackers ring the defend marker and pressure the player while
            // the hold timer runs.
            const float Ang = i * (PI * 0.5f) + 0.6f;
            Loc = FVector(ActiveMarker.X + FMath::Cos(Ang) * 950.0f,
                          ActiveMarker.Y + FMath::Sin(Ang) * 950.0f, 2.0f);
        }
        else
        {
            const float Ang = i * 2.39996f;
            const float R = 420.0f + (i % 5) * 190.0f;
            Loc = FVector(ActiveMarker.X + FMath::Cos(Ang) * R, ActiveMarker.Y + FMath::Sin(Ang) * R, 2.0f);
        }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ADemonNPC* Npc = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(), Loc, FRotator::ZeroRotator, Params);
        if (Npc)
        {
            Npc->InitFromMarker(ChapterId, Arch, Loc);
            Npc->SetBodyMesh(Mesh);
            if (bBoss)
            {
                Npc->bIsBoss = true;
                // Chapter bosses use their district's archetype but get a real
                // boss health pool (the final chapter keeps its 450 HP boss).
                if (Arch != TEXT("final_boss"))
                {
                    const float BossHP = (Arch == TEXT("racer")) ? 240.0f : 300.0f;
                    Npc->MaxHealth = BossHP;
                    Npc->Health = BossHP;
                }
            }
            MissionSpawnedNpcs.Add(Npc);
            if (bBoss)
            {
                ActiveBoss = Npc;
            }
        }
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON MISSION CONTENT: chapter=%d type=%s spawned=%d boss=%d archetype=%s"),
           ChapterId, *Mission.Type, MissionSpawnedNpcs.Num(), bBoss ? 1 : 0, *Arch);
}

void ADemonGameMode::CleanupMissionContent()
{
    for (ADemonNPC* Npc : MissionSpawnedNpcs)
    {
        if (Npc && !Npc->bDead)
        {
            Npc->SetActorHiddenInGame(true);
            Npc->SetActorTickEnabled(false);
            Npc->SetActorEnableCollision(false);
            Npc->bDead = true;   // retired: no further hits/notifications
        }
    }
    MissionSpawnedNpcs.Reset();
    ActiveBoss = nullptr;
}

void ADemonGameMode::DriveCampaignTest(APawn* Player, APlayerController* PC, float Dt)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !Player)
    {
        return;
    }
    const int32 TotalMissions = GS->Campaign.TotalMissions();
    if (!bHasActiveMission && GS->Campaign.CompletedMissions.Num() >= TotalMissions)
    {
        if (CampaignTestPhase != 99)
        {
            CampaignTestPhase = 99;
            CampaignTestTimer = 1.5f;
            FDemonCampaign Reload;
            Reload.LoadChapters();
            const bool bReload = LoadDemonFromFile(ADemonGameState::DefaultSavePath(), Reload);
            UE_LOG(LogTemp, Display,
                   TEXT("DEMON CAMPAIGN TEST: PASS completed=%d/%d money=%d xp=%d chapters=%d reload_ok=%d reload_completed=%d"),
                   GS->Campaign.CompletedMissions.Num(), TotalMissions, GS->Campaign.Money, GS->Campaign.XP,
                   GS->Campaign.UnlockedChapter, bReload ? 1 : 0, Reload.CompletedMissions.Num());
            if (GS->Campaign.CompletedMissions.Num() != TotalMissions)
            {
                UE_LOG(LogTemp, Error, TEXT("DEMON CAMPAIGN TEST: FAIL count mismatch"));
            }
        }
        else
        {
            CampaignTestTimer -= Dt;
            if (CampaignTestTimer <= 0.0f)
            {
                CampaignTestPhase = 0;
                FPlatformMisc::RequestExit(false);
            }
        }
        return;
    }
    if (!bHasActiveMission)
    {
        return;
    }
    if (CampaignTestTimer > 0.0f)
    {
        CampaignTestTimer -= Dt;
        return;
    }
    const FString Key = FString::Printf(TEXT("%d.%d"), ActiveChapter, ActiveMission);
    if (Key != CampaignTestKey)
    {
        CampaignTestKey = Key;
        UE_LOG(LogTemp, Display, TEXT("DEMON CAMPAIGN TEST: mission=%s chapter=%d id=%d type=%s count=%d done_before=%d"),
               *Key, ActiveChapter, ActiveMission, *Tracker.Type, Tracker.CountNeeded,
               GS->Campaign.CompletedMissions.Num());
    }
    auto Teleport = [Player](const FVector& P)
    {
        Player->SetActorLocation(P, false, nullptr, ETeleportType::TeleportPhysics);
        if (ADemonCharacter* C = Cast<ADemonCharacter>(Player))
        {
            if (UCharacterMovementComponent* Mv = C->GetCharacterMovement())
            {
                Mv->StopMovementImmediately();
            }
        }
    };
    const FVector Marker(ActiveMarker.X, ActiveMarker.Y, 110.0f);
    if (Tracker.Type == TEXT("race"))
    {
        if (Tracker.NextCheckpoint < Tracker.Checkpoints.Num())
        {
            const FVector2D CP = Tracker.Checkpoints[Tracker.NextCheckpoint];
            Teleport(FVector(CP.X, CP.Y, 110.0f));
            CampaignTestTimer = 0.25f;
        }
    }
    else if (Tracker.Type == TEXT("defeat_enemies") || Tracker.Type == TEXT("defeat_boss"))
    {
        Teleport(Marker + FVector(-260.0f, 0.0f, 0.0f));
        for (ADemonNPC* Npc : MissionSpawnedNpcs)
        {
            if (Npc && !Npc->bDead)
            {
                Npc->TakeHit(9999.0f);   // real kill -> NotifyNPCKilled -> tracker
            }
        }
    }
    else if (Tracker.Type == TEXT("defend_area"))
    {
        Teleport(Marker);
        for (ADemonNPC* Npc : MissionSpawnedNpcs)
        {
            if (Npc && !Npc->bDead)
            {
                Npc->TakeHit(9999.0f);   // keep the audit player alive through the hold
            }
        }
    }
    else if (Tracker.Type == TEXT("gather_intel"))
    {
        const FVector2D Node = Tracker.NextGatherPoint();
        Teleport(FVector(Node.X, Node.Y, 110.0f));
        CampaignTestTimer = 0.25f;
    }
    else
    {
        // reach_location / pickup_item / hack_terminal / escape_timer / deliver_vehicle
        Teleport(Marker);
        if (Tracker.Type == TEXT("deliver_vehicle"))
        {
            CampaignTestTimer = 0.25f;
        }
    }
}

void ADemonGameMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    UWorld* World = GetWorld();
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!World || !GS)
    {
        return;
    }
    GS->EnsureLoaded();
    if (GS->MenuScreen != GS->PrevMenuScreen)
    {
        GS->PrevMenuScreen = GS->MenuScreen;
        GS->MenuAnimTime = 0.0f;
    }
    GS->MenuAnimTime = FMath::Min(1.0f, GS->MenuAnimTime + DeltaSeconds);
    GS->BannerTimer = FMath::Max(0.0f, GS->BannerTimer - DeltaSeconds);
    GS->HitMarkerTimer = FMath::Max(0.0f, GS->HitMarkerTimer - DeltaSeconds);
    GS->HurtFlashTimer = FMath::Max(0.0f, GS->HurtFlashTimer - DeltaSeconds);
    GS->MissionIntroTimer = FMath::Max(0.0f, GS->MissionIntroTimer - DeltaSeconds);
    if (World->GetRealTimeSeconds() > GS->SubtitleUntil)
    {
        GS->SubtitleText.Reset();
    }

    APlayerController* PC = World->GetFirstPlayerController();
    if (bTitlePending && PC)
    {
        bTitlePending = false;
        OpenTitleMenu(PC);
    }
    if (PC && DemonGamepadInputActive(PC))
    {
        GS->bUsingGamepad = true;
    }
    // Photo mode: F9 enters from gameplay; while active the world stays paused
    // and this tick drives the free camera until F9 / Esc / P exits.
    if (PC && GS->MenuScreen == DemonMenu::None && !GS->bPhotoMode && PC->WasInputKeyJustPressed(EKeys::F9))
    {
        TogglePhotoMode(PC);
        return;
    }
    if (GS->bPhotoMode)
    {
        if (PC)
        {
            UpdatePhotoMode(PC, DeltaSeconds);
        }
        return;
    }
    if (SettingsTestPhase == 0 && TitleTestPhase == 0 && GS->MenuScreen == DemonMenu::None)
    {
        // Radio station ident on entering a car + rotating station captions.
        ADemonCar* RadioCar = Cast<ADemonCar>(PC ? PC->GetPawn() : nullptr);
        if (RadioCar)
        {
            const int32 Station = RadioCar->GetRadioStationIndex();
            const TCHAR* Caption = Station == 1
                ? TEXT("[RADIO] KITSUNE WAVE 98.7 - SYNTHWAVE")
                : TEXT("[RADIO] NEON RAIN FM - CITY POP");
            if (Station != LastRadioStation)
            {
                LastRadioStation = Station;
                RadioCaptionTimer = 10.0f;
                RadioDJTimer = 11.0f;
                RadioDJIndex = 0;
                if (GS->Campaign.bSubtitles)
                {
                    GS->ShowSubtitle(Caption, World->GetRealTimeSeconds(), 5.0f);
                }
                DemonAudio::Play(this, Station == 1 ? TEXT("VO_Radio_Station1") : TEXT("VO_Radio_Station0"), 0.85f);
            }
            RadioCaptionTimer -= DeltaSeconds;
            if (RadioCaptionTimer <= 0.0f)
            {
                RadioCaptionTimer = 24.0f;
                if (GS->Campaign.bSubtitles)
                {
                    GS->ShowSubtitle(Caption, World->GetRealTimeSeconds(), 5.0f);
                }
            }
            // Recorded DJ chatter between station idents.
            RadioDJTimer -= DeltaSeconds;
            if (RadioDJTimer <= 0.0f)
            {
                RadioDJTimer = 26.0f;
                const bool bDj1 = (RadioDJIndex++ % 2) == 0;
                DemonAudio::Play(this, bDj1 ? TEXT("VO_Radio_DJ1") : TEXT("VO_Radio_DJ2"), 0.85f);
                if (GS->Campaign.bSubtitles)
                {
                    GS->ShowSubtitle(bDj1
                        ? TEXT("[RADIO] DJ: Traffic is heavy on the promenade tonight.")
                        : TEXT("[RADIO] DJ: Another night in the neon district. Stay sharp."),
                        World->GetRealTimeSeconds(), 5.0f);
                }
                RadioCaptionTimer = FMath::Max(RadioCaptionTimer, 7.0f);
            }
        }
        else
        {
            LastRadioStation = -1;
            RadioCaptionTimer = 0.0f;
            RadioDJTimer = 0.0f;
        }
    }
    HandleMenuInput(PC, DeltaSeconds);
    if (GS->MenuScreen != DemonMenu::None)
    {
        if (TitleTestPhase > 0)
        {
            DriveTitleTest(PC ? PC->GetPawn() : nullptr, PC, DeltaSeconds);
        }
        return;   // world is paused; GameMode keeps ticking only for menu input
    }
    APawn* Player = PC ? PC->GetPawn() : nullptr;
    ApplyPlayerProgressionIfNeeded(Player, GS);
    // Dev hook: DEMON_PHOTO_MODE=1 enters photo mode once at boot.
    {
        static bool bPhotoEnvStarted = false;
        if (!bPhotoEnvStarted && Player && PC && GS->MenuScreen == DemonMenu::None &&
            World->GetTimeSeconds() > 6.0f &&
            !FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_PHOTO_MODE")).IsEmpty())
        {
            bPhotoEnvStarted = true;
            TogglePhotoMode(PC);
            return;
        }
    }
    // Dev hook: DEMON_REPLAY_KEY="chapter.mission" starts a replay once at boot.
    {
        static bool bReplayEnvStarted = false;
        if (!bReplayEnvStarted && Player && PC)
        {
            const FString ReplayKey = FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_REPLAY_KEY"));
            if (!ReplayKey.IsEmpty())
            {
                TArray<FString> Parts;
                ReplayKey.ParseIntoArray(Parts, TEXT("."));
                if (Parts.Num() >= 2)
                {
                    bReplayEnvStarted = true;
                    StartMissionReplay(FCString::Atoi(*Parts[0]), FCString::Atoi(*Parts[1]), PC);
                }
            }
        }
    }
    // Dev hook: DEMON_THROW_GRENADE=1 throws one grenade after 2 s.
    {
        static bool bThrowEnvDone = false;
        if (!bThrowEnvDone && Player && World->GetTimeSeconds() > 2.0f &&
            !FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_THROW_GRENADE")).IsEmpty())
        {
            if (ADemonCharacter* ThrowCh = Cast<ADemonCharacter>(Player))
            {
                bThrowEnvDone = true;
                ThrowCh->TryThrowGrenade();
            }
        }
    }
    // Dev hooks: DEMON_COVER_TEST=1 toggles cover; DEMON_DODGE_TEST=1 rolls forward.
    {
        static bool bCoverEnvDone = false;
        static bool bDodgeEnvDone = false;
        if (ADemonCharacter* TestCh = Cast<ADemonCharacter>(Player))
        {
            if (!bCoverEnvDone && World->GetTimeSeconds() > 2.0f &&
                !FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_COVER_TEST")).IsEmpty())
            {
                bCoverEnvDone = true;
                TestCh->ToggleCover();
            }
            if (!bDodgeEnvDone && World->GetTimeSeconds() > 2.0f &&
                !FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_DODGE_TEST")).IsEmpty())
            {
                bDodgeEnvDone = true;
                TestCh->TryDodgeRoll(TestCh->GetActorForwardVector());
            }
        }
    }
    // District schedule: per-district traffic pace + nightlife windows from
    // the day/night phase (night market, izakaya row, rooftop lounge, ...).
    TrafficScheduleTimer -= DeltaSeconds;
    if (TrafficScheduleTimer <= 0.0f && WeatherActor)
    {
        TrafficScheduleTimer = 5.0f;
        const float Phase = WeatherActor->GetDayPhase();
        const int32 District = GS ? FMath::Clamp(GS->Campaign.CurrentChapter, 1, 8) : 1;
        const float Cap = DemonDistrictSchedule::TrafficCapFor(District, Phase);
        int32 Scheduled = 0;
        for (TActorIterator<ADemonCar> It(World); It; ++It)
        {
            if (It->IsAmbientTraffic())
            {
                It->SetTrafficSpeedCap(Cap);
                ++Scheduled;
            }
        }
        int32 ActiveNightlife = 0;
        for (ADemonNPC* Npc : NightlifeNpcs)
        {
            if (!Npc)
            {
                continue;
            }
            const bool bOpen = DemonDistrictSchedule::NightlifeOpen(Npc->ChapterId, Phase);
            Npc->SetNightlifeActive(bOpen);
            if (bOpen)
            {
                ++ActiveNightlife;
            }
        }
        const bool bOpenHere = DemonDistrictSchedule::NightlifeOpen(District, Phase);
        if (GS)
        {
            const DemonDistrictSchedule::FDef& SD = DemonDistrictSchedule::Def(District);
            GS->bNightlifeOpen = bOpenHere;
            GS->ScheduleText = FString::Printf(TEXT("%s  -  %s %s"),
                                               DemonDistrictSchedule::PhaseLabel(Phase),
                                               SD.NightlifeName,
                                               bOpenHere ? TEXT("OPEN") : TEXT("CLOSED"));
            if (District != LastScheduleDistrict || bOpenHere != bLastNightlifeOpen)
            {
                LastScheduleDistrict = District;
                bLastNightlifeOpen = bOpenHere;
                UE_LOG(LogTemp, Display,
                       TEXT("DEMON SCHEDULE: district=%d phase=%s(%.2f) traffic_cap=%.0f cars=%d nightlife=%s open_npcs=%d/%d"),
                       District, DemonDistrictSchedule::PhaseLabel(Phase), Phase, Cap, Scheduled,
                       SD.NightlifeName, ActiveNightlife, NightlifeNpcs.Num());
            }
        }
        if (ActiveNightlife != NightlifeActiveCount)
        {
            NightlifeActiveCount = ActiveNightlife;
            UE_LOG(LogTemp, Display, TEXT("DEMON SCHEDULE: nightlife active=%d/%d phase=%.2f"),
                   ActiveNightlife, NightlifeNpcs.Num(), Phase);
        }
    }
    UpdatePropertyIncome(PC, DeltaSeconds);
    UpdateCollectibles(Player, GS, DeltaSeconds);
    UpdateStreetEvent(Player, PC, DeltaSeconds);

    // Dev/photo hook: DEMON_PHOTO_POS="X,Y,Z,Yaw,Pitch" pins the player at a
    // viewpoint (location once, view rotation every tick so the camera holds).
    {
        static bool bPhotoTeleported = false;
        if (Player)
        {
            const FString PhotoPos = FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_PHOTO_POS"));
            if (!PhotoPos.IsEmpty())
            {
                TArray<FString> P;
                PhotoPos.ParseIntoArray(P, TEXT(","), true);
                if (P.Num() >= 4)
                {
                    const FVector Loc(FCString::Atof(*P[0]), FCString::Atof(*P[1]), FCString::Atof(*P[2]));
                    const float Yaw = FCString::Atof(*P[3]);
                    const float Pitch = P.Num() >= 5 ? FCString::Atof(*P[4]) : 0.0f;
                    if (!bPhotoTeleported)
                    {
                        Player->SetActorLocation(Loc, false, nullptr, ETeleportType::TeleportPhysics);
                        bPhotoTeleported = true;
                    }
                    if (PC)
                    {
                        PC->SetControlRotation(FRotator(Pitch, Yaw, 0.0f));
                    }
                }
            }
        }
    }

    if (PerfPhase > 0)
    {
        DrivePerfTest(Player, PC);
    }

    // Keep the is_sky HDRI dome centred on the camera so the sunset sky is
    // visible everywhere on the 21 km map (sky pass, unaffected by fog/clip).
    if (!SkyDomeActor || !IsValid(SkyDomeActor))
    {
        SkyDomeActor = nullptr;
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (ActorLabel(*It) == TEXT("SkyDome"))
            {
                SkyDomeActor = *It;
                break;
            }
        }
    }
    if (SkyDomeActor && PC && PC->PlayerCameraManager)
    {
        SkyDomeActor->SetActorLocation(PC->PlayerCameraManager->GetCameraLocation(), false, nullptr, ETeleportType::TeleportPhysics);
    }

    if (!bHasActiveMission)
    {
        PrepareActiveMission();
    }
    if (CampaignTestPhase > 0)
    {
        DriveCampaignTest(Player, PC, DeltaSeconds);
    }
    if (CombatTestPhase > 0)
    {
        DriveCombatTest(Player, DeltaSeconds);
    }
    if (DriveByTestPhase > 0)
    {
        DriveDriveByTest(Player, PC, DeltaSeconds);
    }
    if (ShopTestPhase > 0)
    {
        DriveShopTest(Player, PC, DeltaSeconds);
    }
    if (SideJobTestPhase > 0)
    {
        DriveSideJobTest(Player, PC, DeltaSeconds);
    }
    if (TravelTestPhase > 0)
    {
        DriveTravelTest(Player, PC, DeltaSeconds);
    }
    if (SettingsTestPhase > 0)
    {
        DriveSettingsTest(Player, PC, DeltaSeconds);
    }
    if (TitleTestPhase > 0)
    {
        DriveTitleTest(Player, PC, DeltaSeconds);
    }

    const int32 Kills = KillsThisTick;
    KillsThisTick = 0;

    if (Player && bHasActiveMission)
    {
        if (bReplayingMission)
        {
            ReplayElapsed += DeltaSeconds;
        }
        const FVector PLoc = Player->GetActorLocation();
        const bool bInteract = (PC && DemonActionPressed(PC, &GS->Campaign, DemonInput::Interact)) ||
                               (CampaignTestPhase > 0 && Tracker.Type == TEXT("hack_terminal") &&
                                FVector2D::Distance(FVector2D(PLoc.X, PLoc.Y), ActiveMarker) <= Tracker.InteractRange);
        const bool bInVehicle = Cast<ADemonCar>(Player) != nullptr;
        // The campaign audit auto-plays vehicle-delivery missions by teleporting.
        const bool bTestInVehicle = bInVehicle || (CampaignTestPhase > 0 && Tracker.Type == TEXT("deliver_vehicle"));
        const bool bDone = Tracker.Update(DeltaSeconds,
                                          FVector2D(PLoc.X, PLoc.Y),
                                          ActiveMarker, bInteract, Kills, bTestInVehicle);
        if (Tracker.Type == TEXT("race") && Tracker.NextCheckpoint < Tracker.Checkpoints.Num())
        {
            ActiveMarker = Tracker.Checkpoints[Tracker.NextCheckpoint];
        }
        else if (Tracker.Type == TEXT("gather_intel"))
        {
            ActiveMarker = Tracker.NextGatherPoint();
        }
        GS->ActiveMissionText = bReplayingMission
            ? FString::Printf(TEXT("REPLAY - %s"), *Tracker.ProgressText())
            : Tracker.ProgressText();
        GS->ActiveMarkerWorld = ActiveMarker;
        GS->ActiveCheckpoints = Tracker.Checkpoints;
        if (Tracker.Progress > PrevMissionProgress)
        {
            if (Tracker.Type == TEXT("pickup_item"))
            {
                DemonAudio::Play(this, TEXT("SW_Pickup"), 0.7f);
            }
            else if (Tracker.Type == TEXT("hack_terminal") || Tracker.Type == TEXT("race"))
            {
                DemonAudio::Play(this, TEXT("SW_Interact"), 0.55f);
            }
            PrevMissionProgress = Tracker.Progress;
        }
        if (bDone && bReplayingMission)
        {
            // Replay completion: 50% rewards, best time/rank record, no double
            // completion credit; then restore the normal campaign objective.
            const FString Key = FString::Printf(TEXT("%d.%d"), ActiveChapter, ActiveMission);
            const FString Title = GS->MissionIntroTitle;
            const float Elapsed = ReplayElapsed;
            const FString Rank = DemonReplay::RankForSeconds(Elapsed);
            const float* OldBest = GS->Campaign.MissionBestSeconds.Find(Key);
            const bool bNewBest = !OldBest || Elapsed < *OldBest;
            if (bNewBest)
            {
                GS->Campaign.MissionBestSeconds.Add(Key, Elapsed);
                GS->Campaign.MissionBestRanks.Add(Key, Rank);
            }
            const int32 GainedMoney = DemonReplay::RewardMoney(ReplayBaseMoney);
            const int32 GainedXP = DemonReplay::RewardXP(ReplayBaseXP);
            GS->Campaign.Money += GainedMoney;
            GS->Campaign.XP += GainedXP;
            if (ADemonCharacter* MissionChar = Cast<ADemonCharacter>(Player))
            {
                SyncProgression(MissionChar, GS);
            }
            else if (ADemonCar* MissionCar = Cast<ADemonCar>(Player))
            {
                if (MissionCar->Driver)
                {
                    SyncProgression(MissionCar->Driver.Get(), GS);
                }
            }
            const bool bSaved = GS->SaveCampaign();
            GS->ShowBanner(FString::Printf(TEXT("REPLAY PASSED!  RANK %s  +$%d  +%d XP"), *Rank, GainedMoney, GainedXP), 0, 4.0f);
            if (World)
            {
                GS->ShowSubtitle(FString::Printf(TEXT("[DISPATCH] Replay %s  TIME %s  RANK %s%s"),
                                                 *Title, *DemonReplay::FormatTime(Elapsed), *Rank,
                                                 bNewBest ? TEXT("  NEW BEST!") : TEXT("")),
                                 World->GetRealTimeSeconds(), 6.0f);
            }
            DemonAudio::Play(this, TEXT("SW_MissionPass"), 0.85f);
            DemonAudio::Play(this, TEXT("SW_Cash"), 0.5f);
            DemonAudio::Play(this, TEXT("VO_Dispatch_Pass"), 0.95f);
            if (ADemonCharacter* RewardChar = Cast<ADemonCharacter>(Player))
            {
                RewardChar->AddAmmoFromKill(ActiveChapter + 1);
                RewardChar->PlayBespokePose(TEXT("Bespoke_Victory_Loop"), 2.2f);
            }
            else if (ADemonCar* RewardCar = Cast<ADemonCar>(Player))
            {
                if (RewardCar->Driver)
                {
                    RewardCar->Driver->AddAmmoFromKill(ActiveChapter + 1);
                }
            }
            UE_LOG(LogTemp, Display, TEXT("DEMON REPLAY: complete key=%s time=%.1f rank=%s new_best=%d reward=%d xp=%d money=%d saved=%d"),
                   *Key, Elapsed, *Rank, bNewBest ? 1 : 0, GainedMoney, GainedXP, GS->Campaign.Money, bSaved ? 1 : 0);
            CleanupMissionContent();
            bHasActiveMission = false;
            bReplayingMission = false;
            ReplayElapsed = 0.0f;
            ReplayBaseMoney = 0;
            ReplayBaseXP = 0;
            PrepareActiveMission();
            GS->MissionIntroTimer = 0.0f;   // keep the replay result banner unobstructed
        }
        else if (bDone)
        {
            const int32 MoneyBefore = GS->Campaign.Money;
            const int32 XPBefore = GS->Campaign.XP;
            if (ADemonCharacter* MissionChar = Cast<ADemonCharacter>(Player))
            {
                SyncProgression(MissionChar, GS);
            }
            else if (ADemonCar* MissionCar = Cast<ADemonCar>(Player))
            {
                if (MissionCar->Driver)
                {
                    SyncProgression(MissionCar->Driver.Get(), GS);
                }
            }
            GS->VisitMission(ActiveChapter, ActiveMission);
            const int32 GainedMoney = GS->Campaign.Money - MoneyBefore;
            const int32 GainedXP = GS->Campaign.XP - XPBefore;
            GS->ShowBanner(FString::Printf(TEXT("MISSION PASSED!   +$%d   +%d XP"), GainedMoney, GainedXP), 0, 3.5f);
            if (World && !GS->MissionIntroTitle.IsEmpty())
            {
                GS->ShowSubtitle(FString::Printf(TEXT("[DISPATCH] Mission passed: %s"), *GS->MissionIntroTitle),
                                 World->GetRealTimeSeconds(), 5.0f);
            }
            DemonAudio::Play(this, TEXT("SW_MissionPass"), 0.85f);
            DemonAudio::Play(this, TEXT("SW_Cash"), 0.5f);
            DemonAudio::Play(this, TEXT("VO_Dispatch_Pass"), 0.95f);
            if (ADemonCharacter* RewardChar = Cast<ADemonCharacter>(Player))
            {
                RewardChar->AddAmmoFromKill(ActiveChapter + 1);
                RewardChar->PlayBespokePose(TEXT("Bespoke_Victory_Loop"), 2.2f);
            }
            else if (ADemonCar* RewardCar = Cast<ADemonCar>(Player))
            {
                if (RewardCar->Driver)
                {
                    RewardCar->Driver->AddAmmoFromKill(ActiveChapter + 1);
                }
            }
            CleanupMissionContent();
            bHasActiveMission = false;
            PrepareActiveMission();
        }
    }

    UpdateSideJob(Player, PC, DeltaSeconds);

    if (DriveTestPhase == 1)
    {
        DriveTestTimer -= DeltaSeconds;
        if (DriveTestTimer <= 0.0f)
        {
            UE_LOG(LogTemp, Display, TEXT("DEMON DRIVE TEST: starting auto-drive car=%d"),
                   FirstCar ? 1 : 0);
            if (FirstCar)
            {
                DriveTestCar = FirstCar;
                DriveTestStart = FirstCar->GetActorLocation();
                FirstCar->SetAutoDrive(5.0f);
                DriveTestPhase = 2;
                DriveTestTimer = 5.5f;
                DriveTestLogTimer = 1.0f;
            }
            else
            {
                DriveTestPhase = 0;
            }
        }
    }
    else if (DriveTestPhase == 2)
    {
        DriveTestTimer -= DeltaSeconds;
        DriveTestLogTimer -= DeltaSeconds;
        if (DriveTestLogTimer <= 0.0f && DriveTestTimer > 0.0f)
        {
            DriveTestLogTimer = 1.0f;
            if (ADemonCar* Car = DriveTestCar.Get())
            {
                const FVector Now = Car->GetActorLocation();
                const float T = FVector::Dist2D(DriveTestStart, Now);
                const float Sp = Car->Body ? Car->Body->GetPhysicsLinearVelocity().Size2D() : 0.0f;
                UE_LOG(LogTemp, Display, TEXT("DEMON DRIVE TEST: t=%.1f moved=%.0f speed=%.0f z=%.0f"),
                       5.5f - DriveTestTimer, T, Sp, Now.Z);
            }
        }
        if (DriveTestTimer <= 0.0f)
        {
            if (ADemonCar* Car = DriveTestCar.Get())
            {
                const FVector Now = Car->GetActorLocation();
                const float Moved = FVector::Dist2D(DriveTestStart, Now);
                const float Speed = Car->Body ? Car->Body->GetPhysicsLinearVelocity().Size2D() : 0.0f;
                const float Mass = Car->Body ? Car->Body->GetMass() : 0.0f;
                UE_LOG(LogTemp, Display,
                       TEXT("DEMON DRIVE TEST: moved_cm=%.0f speed_cm_s=%.0f z_cm=%.0f mass_kg=%.0f"),
                       Moved, Speed, Now.Z, Mass);
            }
            DriveTestPhase = 0;
        }
    }

    if (StreamTestPhase == 1)
    {
        StreamTestTimer -= DeltaSeconds;
        if (StreamTestTimer <= 0.0f)
        {
            const FVector* Target = ZoneCenters.Find(2);
            if (Target && Player)
            {
                Player->SetActorLocation(FVector(Target->X, Target->Y, 200.0f));
                UE_LOG(LogTemp, Display, TEXT("DEMON STREAM TEST: teleported player to zone 2 (%.0f, %.0f)"),
                       Target->X, Target->Y);
            }
            StreamTestPhase = 2;
            StreamTestTimer = 1.5f;
        }
    }
    else if (StreamTestPhase == 2)
    {
        StreamTestTimer -= DeltaSeconds;
        if (StreamTestTimer <= 0.0f)
        {
            UE_LOG(LogTemp, Display,
                   TEXT("DEMON STREAM TEST: result active_zones=%d zone1_active=%d zone2_active=%d"),
                   ActiveZones, ZoneActiveCache.FindRef(1) ? 1 : 0, ZoneActiveCache.FindRef(2) ? 1 : 0);
            StreamTestPhase = 0;
        }
    }

    UpdateWanted(DeltaSeconds);

    // Wanted-level police self-test (env DEMON_POLICE_TEST): raises the wanted
    // level to 2 after 3 s, then reports unit count / chase distance / movement.
    ADemonGameState* GS2 = GS;
    if (PoliceTestPhase == 1)
    {
        PoliceTestTimer -= DeltaSeconds;
        if (PoliceTestTimer <= 0.0f)
        {
            GS2->Campaign.WantedLevel = 2;
            PoliceTestPhase = 2;
            PoliceTestTimer = 8.0f;
            UE_LOG(LogTemp, Display, TEXT("DEMON POLICE TEST: wanted=2 set"));
        }
    }
    else if (PoliceTestPhase == 2)
    {
        PoliceTestTimer -= DeltaSeconds;
        if (PoliceTestTimer <= 0.0f)
        {
            const ADemonCar* Cop = PoliceCars.Num() > 0 ? PoliceCars[0].Get() : nullptr;
            APawn* PP = PC ? PC->GetPawn() : nullptr;
            const float CopDist = (Cop && PP) ? FVector::Dist2D(Cop->GetActorLocation(), PP->GetActorLocation()) : -1.0f;
            const float CopMoved = Cop ? FVector::Dist2D(Cop->GetActorLocation(), FirstPoliceSpawn) : 0.0f;
            UE_LOG(LogTemp, Display, TEXT("DEMON POLICE TEST: wanted=2 units=%d first_dist=%.0f first_moved=%.0f busts=%d"),
                   PoliceCars.Num(), CopDist, CopMoved, BustedCount);
            PoliceTestPhase = 0;
        }
    }
    // Player-car audio self-test (env DEMON_CAR_AUDIO_TEST): enter parked car.
    if (CarAudioTestPhase == 1)
    {
        CarAudioTestTimer -= DeltaSeconds;
        if (CarAudioTestTimer <= 0.0f)
        {
            ADemonCharacter* Char = Cast<ADemonCharacter>(Player);
            if (Char && FirstCar && FirstCar->EnterVehicle(Char))
            {
                if (PC)
                {
                    PC->Possess(FirstCar);
                }
                UE_LOG(LogTemp, Display, TEXT("DEMON CAR AUDIO TEST: entered car=%s"), *FirstCar->GetName());
                CarAudioTestPhase = 2;
                CarAudioTestTimer = 1.5f;
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("DEMON CAR AUDIO TEST: enter failed"));
                CarAudioTestPhase = 0;
            }
        }
    }
    else if (CarAudioTestPhase == 2)
    {
        CarAudioTestTimer -= DeltaSeconds;
        if (CarAudioTestTimer <= 0.0f)
        {
            UE_LOG(LogTemp, Display, TEXT("DEMON CAR AUDIO TEST: done"));
            CarAudioTestPhase = 0;
        }
    }
    // Car damage self-test (env DEMON_CARBOMB_TEST): shoot the parked car.
    if (CarBombTestPhase == 1)
    {
        CarBombTestTimer -= DeltaSeconds;
        if (CarBombTestTimer <= 0.0f && FirstCar)
        {
            UE_LOG(LogTemp, Display, TEXT("DEMON CARBOMB TEST: shooting parked car %s"), *FirstCar->GetName());
            FirstCar->TakeHit(150.0f);
            CarBombTestPhase = 2;
            CarBombTestTimer = 1.0f;
        }
    }
    else if (CarBombTestPhase == 2)
    {
        CarBombTestTimer -= DeltaSeconds;
        if (CarBombTestTimer <= 0.0f)
        {
            UE_LOG(LogTemp, Display, TEXT("DEMON CARBOMB TEST: done hidden=%d"),
                   (FirstCar && FirstCar->IsHidden()) ? 1 : 0);
            CarBombTestPhase = 0;
        }
    }
    // Adaptive combat score: fade in during wanted/combat/boss fights.
    if (CombatAudio)
    {
        const bool bCombat = GS->Campaign.WantedLevel > 0 || GS->HurtFlashTimer > 0.0f ||
                             (ActiveBoss && IsValid(ActiveBoss) && !ActiveBoss->bDead) ||
                             (ActiveSideJob == DemonSideJob::HitContract && SideJobStage > 0) ||
                             (ActiveSideJob == DemonSideJob::Rampage && SideJobStage > 0);
        const float TargetVol = bCombat ? 0.30f : 0.0f;
        CombatMusicVol = FMath::FInterpTo(CombatMusicVol, TargetVol, DeltaSeconds, 1.6f);
        CombatAudio->SetVolumeMultiplier(CombatMusicVol * DemonAudio::GetMusicVolume());
    }
    UpdatePolice(Player, DeltaSeconds);
    UpdateRespawns(DeltaSeconds);
    UpdateZoneStreaming(DeltaSeconds, Player ? Player->GetActorLocation() : FVector::ZeroVector);
}

void ADemonGameMode::UpdateZoneStreaming(float Dt, const FVector& PlayerPos)
{
    StreamTimer -= Dt;
    if (StreamTimer > 0.0f)
    {
        return;
    }
    StreamTimer = 0.5f;
    const bool bCentralActive = FVector2D::Distance(FVector2D(PlayerPos.X, PlayerPos.Y), FVector2D(0.0f, 0.0f)) < 160000.0f;
    if (bCentralActive != bCentralWorldActive)
    {
        bCentralWorldActive = bCentralActive;
        for (AActor* A : CentralWorldActors)
        {
            if (A)
            {
                A->SetActorHiddenInGame(!bCentralActive);
            }
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON STREAM: central_world active=%d actors=%d"),
               bCentralActive ? 1 : 0, CentralWorldActors.Num());
    }
    int32 Active = 0;
    for (const TPair<int32, FVector>& Pair : ZoneCenters)
    {
        const int32 Zone = Pair.Key;
        const float Dist = FVector2D::Distance(FVector2D(PlayerPos.X, PlayerPos.Y),
                                               FVector2D(Pair.Value.X, Pair.Value.Y));
        const bool bActive = Dist < 160000.0f;   // 1.6 km activation radius
        if (bActive)
        {
            ++Active;
        }
        const bool* Prev = ZoneActiveCache.Find(Zone);
        if (Prev && *Prev == bActive)
        {
            continue;
        }
        ZoneActiveCache.Add(Zone, bActive);
        TArray<AActor*>* List = ZoneBuildings.Find(Zone);
        if (List)
        {
            for (AActor* A : *List)
            {
                if (A)
                {
                    A->SetActorHiddenInGame(!bActive);
                }
            }
        }
        // Stream runtime actors too: NPCs stop ticking, cars stay simulated.
        int32 RuntimeCount = 0;
        if (TArray<AActor*>* Runtime = ZoneRuntimeActors.Find(Zone))
        {
            RuntimeCount = Runtime->Num();
            for (AActor* A : *Runtime)
            {
                if (!A)
                {
                    continue;
                }
                A->SetActorHiddenInGame(!bActive);
                if (A->IsA(ADemonNPC::StaticClass()))
                {
                    A->SetActorTickEnabled(bActive);
                }
            }
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON STREAM: zone=%d active=%d statics=%d runtime=%d"),
               Zone, bActive ? 1 : 0, List ? List->Num() : 0, RuntimeCount);
    }
    if (Active != ActiveZones)
    {
        ActiveZones = Active;
        UE_LOG(LogTemp, Display, TEXT("DEMON STREAM: active_zones=%d"), Active);
    }
}

void ADemonGameMode::NotifyNPCKilled(int32 ChapterId, const FString& Archetype, const FVector2D& HomePos)
{
    ++KillsThisTick;
    if (ADemonGameState* GS = GetGameState<ADemonGameState>())
    {
        GS->AddWanted(1);
        const int32 Loot = 25 + ChapterId * 10;   // GTA-style cash from defeated enemies
        const int32 KillXP = 5 + ChapterId * 2;
        GS->Campaign.Money += Loot;
        GS->Campaign.XP += KillXP;
        DemonAudio::Play(this, TEXT("SW_Cash"), 0.45f);
        UE_LOG(LogTemp, Display, TEXT("DEMON LOOT: +$%d +%d XP (money=%d xp=%d)"),
               Loot, KillXP, GS->Campaign.Money, GS->Campaign.XP);
    }
    // Defeated enemies drop ammo for every owned weapon.
    if (GetWorld())
    {
        if (APlayerController* LootPC = GetWorld()->GetFirstPlayerController())
        {
            if (ADemonCharacter* LootChar = Cast<ADemonCharacter>(LootPC->GetPawn()))
            {
                LootChar->AddAmmoFromKill(ChapterId);
            }
            else if (ADemonCar* LootCar = Cast<ADemonCar>(LootPC->GetPawn()))
            {
                if (LootCar->Driver)
                {
                    LootCar->Driver->AddAmmoFromKill(ChapterId);
                }
            }
        }
    }
    WantedDecayTimer = 0.0f;

    FPendingRespawn R;
    R.Chapter = ChapterId;
    R.Archetype = Archetype;
    R.Loc = FVector(HomePos.X, HomePos.Y, 2.0f);
    R.TimeLeft = 12.0f;
    PendingRespawns.Add(R);
}

void ADemonGameMode::NotifyPlayerDied()
{
    if (ActiveSideJob != DemonSideJob::None)
    {
        FailSideJob(TEXT("player down"));
    }
    if (ActiveStreetEvent != DemonStreetEvent::None)
    {
        FailStreetEvent(TEXT("player down"));
    }
    if (ADemonGameState* GS = GetGameState<ADemonGameState>())
    {
        GS->Campaign.WantedLevel = 0;
    }
    WantedDecayTimer = 0.0f;
}

void ADemonGameMode::UpdateWanted(float Dt)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || GS->Campaign.WantedLevel <= 0)
    {
        return;
    }
    WantedDecayTimer += Dt;
    if (WantedDecayTimer >= 12.0f)
    {
        WantedDecayTimer = 0.0f;
        GS->Campaign.WantedLevel = FMath::Max(0, GS->Campaign.WantedLevel - 1);
    }
}

void ADemonGameMode::UpdatePolice(APawn* Player, float Dt)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !GetWorld())
    {
        return;
    }
    PoliceCars.RemoveAll([](const TObjectPtr<ADemonCar>& C) { return !IsValid(C) || C->IsHidden(); });
    RoadblockCars.RemoveAll([](const TObjectPtr<ADemonCar>& C) { return !IsValid(C) || C->IsHidden(); });
    const int32 WantedNow = FMath::Clamp(GS->Campaign.WantedLevel, 0, 5);
    if (WantedNow != LastWantedAnnounced)
    {
        if (WantedNow > LastWantedAnnounced && WantedNow > 0)
        {
            GS->ShowSubtitle(FString::Printf(TEXT("[POLICE] WANTED LEVEL %d - UNITS DISPATCHED"), WantedNow),
                             GetWorld()->GetRealTimeSeconds(), 4.0f);
            DemonAudio::Play(this, FString::Printf(TEXT("VO_Police_Wanted%d"), WantedNow), 0.95f);
            if (WantedNow >= 3)
            {
                RoadblockTimer = 1.2f;   // deploy the first roadblock quickly on escalation
            }
        }
        else if (WantedNow == 0 && LastWantedAnnounced > 0)
        {
            GS->ShowSubtitle(TEXT("[POLICE] SUSPECT LOST - UNITS STAND DOWN"),
                             GetWorld()->GetRealTimeSeconds(), 4.0f);
            DemonAudio::Play(this, TEXT("VO_Police_Lost"), 0.95f);
        }
        LastWantedAnnounced = WantedNow;
    }
    // Escalating response: 1..5 units (extra units at wanted 3+).
    const int32 WantCops = WantedNow <= 2 ? WantedNow : (WantedNow == 3 ? 4 : 5);
    if (WantCops == 0)
    {
        RoadblockTimer = 2.0f;
        if (Heli)
        {
            Heli->Destroy();
            Heli = nullptr;
            bHeliAnnounced = false;
            UE_LOG(LogTemp, Display, TEXT("DEMON HELI: cleared"));
        }
        if (RoadblockCars.Num() > 0)
        {
            for (ADemonCar* C : RoadblockCars)
            {
                if (C)
                {
                    C->Destroy();
                }
            }
            RoadblockCars.Reset();
            UE_LOG(LogTemp, Display, TEXT("DEMON POLICE: roadblocks cleared"));
        }
        if (PoliceCars.Num() > 0)
        {
            for (ADemonCar* C : PoliceCars)
            {
                if (C)
                {
                    C->Destroy();
                }
            }
            PoliceCars.Reset();
            UE_LOG(LogTemp, Display, TEXT("DEMON POLICE: cleared"));
        }
        return;
    }
    if (!Player)
    {
        return;
    }
    // Spawn missing units in a ring around the player.
    int32 Guard = 0;
    while (PoliceCars.Num() < WantCops && Guard++ < 8)
    {
        const FVector PL = Player->GetActorLocation();
        const int32 Idx = PoliceCars.Num();
        const float Ang = Idx * 2.1f + 0.7f;
        FVector SpawnLoc = PL + FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.0f) * 2600.0f;
        SpawnLoc.Z = 60.0f;
        const float Limit = DemonWorld::HalfMapCm - 1000.0f;
        SpawnLoc.X = FMath::Clamp(SpawnLoc.X, -Limit, Limit);
        SpawnLoc.Y = FMath::Clamp(SpawnLoc.Y, -Limit, Limit);
        const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(PL.Y - SpawnLoc.Y, PL.X - SpawnLoc.X));
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ADemonCar* Cop = GetWorld()->SpawnActor<ADemonCar>(ADemonCar::StaticClass(), SpawnLoc,
                                                          FRotator(0.0f, Yaw, 0.0f), Params);
        if (!Cop)
        {
            break;
        }
        UStaticMesh* UnitMesh = PoliceMesh;
        if (WantedNow >= 4 && SwatMesh && Idx >= 2)
        {
            UnitMesh = SwatMesh;
        }
        if (UnitMesh)
        {
            Cop->SetBodyMesh(UnitMesh);
        }
        Cop->ConfigurePoliceChase(Player);
        if (Idx == 0)
        {
            FirstPoliceSpawn = SpawnLoc;
        }
        PoliceCars.Add(Cop);
        UE_LOG(LogTemp, Display, TEXT("DEMON POLICE: spawned %s at (%.0f, %.0f) wanted=%d"),
               *Cop->GetName(), SpawnLoc.X, SpawnLoc.Y, GS->Campaign.WantedLevel);
    }
    while (PoliceCars.Num() > WantCops)
    {
        if (ADemonCar* Extra = PoliceCars.Pop())
        {
            Extra->Destroy();
        }
    }

    // Wanted 2.0: at wanted 3+ deploy stationary roadblock pairs ahead of the
    // player (up to two pairs / four cars), forming a physical barrier to ram
    // or avoid.
    if (WantedNow >= 3 && PoliceMesh)
    {
        RoadblockTimer -= Dt;
        if (RoadblockTimer <= 0.0f && RoadblockCars.Num() < 4)
        {
            RoadblockTimer = 14.0f;
            const FVector PL = Player->GetActorLocation();
            FVector Dir = Player->GetVelocity();
            Dir.Z = 0.0f;
            if (!Dir.Normalize())
            {
                Dir = Player->GetActorForwardVector();
                Dir.Z = 0.0f;
                if (!Dir.Normalize())
                {
                    Dir = FVector(1.0f, 0.0f, 0.0f);
                }
            }
            const FVector Right(-Dir.Y, Dir.X, 0.0f);
            const FVector Center = PL + Dir * 9500.0f;
            const float BlockYaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)) + 90.0f;
            const float Limit = DemonWorld::HalfMapCm - 1000.0f;
            for (int32 Side = -1; Side <= 1; Side += 2)
            {
                FVector Loc = Center + Right * (Side * 240.0f);
                Loc.X = FMath::Clamp(Loc.X, -Limit, Limit);
                Loc.Y = FMath::Clamp(Loc.Y, -Limit, Limit);
                Loc.Z = 60.0f;
                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                ADemonCar* Block = GetWorld()->SpawnActor<ADemonCar>(
                    ADemonCar::StaticClass(), Loc, FRotator(0.0f, BlockYaw, 0.0f), Params);
                if (Block)
                {
                    Block->SetBodyMesh((WantedNow >= 4 && SwatMesh) ? SwatMesh : PoliceMesh);
                    RoadblockCars.Add(Block);
                }
            }
            if (RoadblockCars.Num() > 0)
            {
                GS->ShowSubtitle(TEXT("[POLICE] ROADBLOCK DEPLOYED - RAM OR AVOID"),
                                 GetWorld()->GetRealTimeSeconds(), 4.0f);
                DemonAudio::Play(this, TEXT("VO_Police_Roadblock"), 0.95f);
                UE_LOG(LogTemp, Display, TEXT("DEMON POLICE: roadblock deployed cars=%d wanted=%d"),
                       RoadblockCars.Num(), WantedNow);
            }
        }
    }

    // Wanted 4+: orbiting police helicopter with searchlight.
    if (WantedNow >= 4 && HeliMesh)
    {
        if (!Heli)
        {
            FActorSpawnParameters HeliParams;
            HeliParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            const FVector PL = Player->GetActorLocation();
            Heli = GetWorld()->SpawnActor<ADemonHeli>(
                ADemonHeli::StaticClass(), PL + FVector(2300.0f, 0.0f, 2400.0f), FRotator::ZeroRotator, HeliParams);
            if (Heli)
            {
                Heli->Configure(Player, HeliMesh);
                UE_LOG(LogTemp, Display, TEXT("DEMON HELI: spawned at (%.0f, %.0f, %.0f) wanted=%d"),
                       PL.X + 2300.0f, PL.Y, PL.Z + 2400.0f, WantedNow);
            }
        }
        if (Heli)
        {
            Heli->SetTarget(Player);
            if (!bHeliAnnounced)
            {
                bHeliAnnounced = true;
                GS->ShowSubtitle(TEXT("[POLICE] AIR UNIT INBOUND - KEEP MOVING"),
                                 GetWorld()->GetRealTimeSeconds(), 4.5f);
                DemonAudio::Play(this, TEXT("VO_Police_Heli"), 0.95f);
            }
        }
    }
    else if (Heli)
    {
        Heli->Destroy();
        Heli = nullptr;
        bHeliAnnounced = false;
        UE_LOG(LogTemp, Display, TEXT("DEMON HELI: cleared"));
    }

    // BUSTED: standing still on foot right next to a police unit for 1.2 s.
    if (ADemonCharacter* OnFoot = Cast<ADemonCharacter>(Player))
    {
        float MinCop = 1.0e9f;
        for (ADemonCar* Cop : PoliceCars)
        {
            if (Cop)
            {
                MinCop = FMath::Min(MinCop, FVector::Dist2D(Cop->GetActorLocation(), OnFoot->GetActorLocation()));
            }
        }
        if (MinCop < 380.0f && OnFoot->GetVelocity().Size2D() < 200.0f)
        {
            BustTimer += Dt;
            if (BustTimer >= 1.2f)
            {
                BustTimer = 0.0f;
                ++BustedCount;
                OnFoot->TriggerBusted();
            }
        }
        else
        {
            BustTimer = 0.0f;
        }
    }
    else
    {
        BustTimer = 0.0f;
    }
}

void ADemonGameMode::NotifyNpcShot(bool bHit)
{
    ++NpcShots;
    if (bHit)
    {
        ++NpcHits;
    }
}

void ADemonGameMode::NotifyBossEnraged(ADemonNPC* Boss)
{
    UWorld* World = GetWorld();
    if (!World || !Boss)
    {
        return;
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON BOSS: %s ENRAGED at (%.0f, %.0f) health=%.0f -> summoning 2 guards"),
           *Boss->Archetype, Boss->GetActorLocation().X, Boss->GetActorLocation().Y, Boss->Health);
    UStaticMesh* GuardMesh = DefaultNpcMesh;
    if (TObjectPtr<UStaticMesh>* Found = ArchetypeMesh.Find(TEXT("yakuza")))
    {
        GuardMesh = *Found;
    }
    const FVector BossLoc = Boss->GetActorLocation();
    for (int32 i = 0; i < 2; ++i)
    {
        const float Ang = 0.8f + i * PI;
        const FVector Loc(BossLoc.X + FMath::Cos(Ang) * 320.0f, BossLoc.Y + FMath::Sin(Ang) * 320.0f, 2.0f);
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ADemonNPC* Guard = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(), Loc, FRotator::ZeroRotator, Params);
        if (Guard)
        {
            Guard->InitFromMarker(Boss->ChapterId, TEXT("yakuza"), Loc);
            Guard->SetBodyMesh(GuardMesh);
            MissionSpawnedNpcs.Add(Guard);
        }
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON BOSS: guards summoned (mission_npcs=%d)"), MissionSpawnedNpcs.Num());
}

void ADemonGameMode::DriveDriveByTest(APawn* Player, APlayerController* PC, float Dt)
{
    UWorld* World = GetWorld();
    if (!World || !PC)
    {
        return;
    }
    if (DriveByTestPhase == 1)
    {
        DriveByTestTimer -= Dt;
        if (DriveByTestTimer > 0.0f)
        {
            return;
        }
        ADemonCharacter* Ch = Cast<ADemonCharacter>(Player);
        if (!FirstCar || !Ch)
        {
            UE_LOG(LogTemp, Error, TEXT("DEMON DRIVEBY TEST: FAIL car=%d char=%d"), FirstCar ? 1 : 0, Ch ? 1 : 0);
            DriveByTestPhase = 0;
            FPlatformMisc::RequestExit(false);
            return;
        }
        if (!FirstCar->EnterVehicle(Ch))
        {
            UE_LOG(LogTemp, Error, TEXT("DEMON DRIVEBY TEST: FAIL enter refused"));
            DriveByTestPhase = 0;
            FPlatformMisc::RequestExit(false);
            return;
        }
        PC->Possess(FirstCar);
        if (!Ch->OwnsWeapon(3))
        {
            Ch->GrantWeapon(3);       // test unlock: rifle
        }
        Ch->VehicleSwitchWeapon(3);   // rifle: accurate, high-damage drive-by round
        DriveByTestNpcs.Reset();
        UStaticMesh* Mesh = DefaultNpcMesh;
        if (TObjectPtr<UStaticMesh>* Found = ArchetypeMesh.Find(TEXT("yakuza")))
        {
            Mesh = *Found;
        }
        const FVector CarLoc = FirstCar->GetActorLocation();
        const FVector Fwd = FirstCar->GetActorForwardVector();
        const FVector Right = FirstCar->GetActorRightVector();
        for (int32 i = 0; i < 2; ++i)
        {
            FVector Loc = CarLoc + Fwd * (850.0f + i * 260.0f) + Right * (i == 0 ? 180.0f : -180.0f);
            Loc.Z = 2.0f;
            FActorSpawnParameters Params;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            ADemonNPC* Npc = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(), Loc, FRotator::ZeroRotator, Params);
            if (Npc)
            {
                Npc->InitFromMarker(1, TEXT("yakuza"), Loc);
                Npc->SetBodyMesh(Mesh);
                DriveByTestNpcs.Add(Npc);
            }
        }
        DriveByTestFireTimer = 0.0f;
        DriveByTestTimer = 4.0f;
        DriveByTestPhase = 2;
        UE_LOG(LogTemp, Display, TEXT("DEMON DRIVEBY TEST: entered car=%s weapon=%s targets=%d"),
               *FirstCar->GetName(), *Ch->GetWeaponName(), DriveByTestNpcs.Num());
        return;
    }
    if (DriveByTestPhase == 2)
    {
        DriveByTestTimer -= Dt;
        DriveByTestFireTimer -= Dt;
        ADemonCar* Car = Cast<ADemonCar>(PC->GetPawn());
        if (Car && DriveByTestFireTimer <= 0.0f)
        {
            DriveByTestFireTimer = 0.12f;
            Car->FireDriveBy();
        }
        if (DriveByTestTimer <= 0.0f)
        {
            int32 Killed = 0;
            for (ADemonNPC* Npc : DriveByTestNpcs)
            {
                if (Npc && Npc->bDead)
                {
                    ++Killed;
                }
            }
            const ADemonCharacter* Driver = (Car && Car->Driver) ? Car->Driver.Get() : nullptr;
            const int32 WIdx = Driver ? Driver->GetWeaponIndex() : 0;
            const bool bPass = (Killed >= 1) && Driver != nullptr;
            UE_LOG(LogTemp, Display,
                   TEXT("DEMON DRIVEBY TEST: %s targets=%d killed=%d weapon=%s ammo=%d/%d car=%s"),
                   bPass ? TEXT("PASS") : TEXT("FAIL"), DriveByTestNpcs.Num(), Killed,
                   Driver ? *Driver->GetWeaponName() : TEXT("none"),
                   Driver ? Driver->GetSlotAmmo(WIdx) : 0, Driver ? Driver->GetSlotReserve(WIdx) : 0,
                   Car ? *Car->GetName() : TEXT("none"));
            for (ADemonNPC* Npc : DriveByTestNpcs)
            {
                if (Npc && !Npc->bDead)
                {
                    Npc->TakeHit(9999.0f);
                }
            }
            PendingRespawns.Reset();
            DriveByTestPhase = 3;
            DriveByTestTimer = 1.0f;
        }
        return;
    }
    if (DriveByTestPhase == 3)
    {
        DriveByTestTimer -= Dt;
        if (DriveByTestTimer <= 0.0f)
        {
            DriveByTestPhase = 0;
            FPlatformMisc::RequestExit(false);
        }
    }
}

void ADemonGameMode::DriveCombatTest(APawn* Player, float Dt)
{
    UWorld* World = GetWorld();
    if (!World || !Player)
    {
        return;
    }
    ADemonCharacter* Ch = Cast<ADemonCharacter>(Player);
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (CombatTestPhase == 1)
    {
        CombatTestTimer -= Dt;
        if (CombatTestTimer > 0.0f)
        {
            return;
        }
        CombatTestNpcs.Reset();
        CombatTestBoss = nullptr;
        const FVector PLoc = Player->GetActorLocation();
        const struct { const TCHAR* Arch; FVector Offset; } Defs[] = {
            {TEXT("yakuza"), FVector(750.0f, 80.0f, 0.0f)},
            {TEXT("yakuza"), FVector(-350.0f, 700.0f, 0.0f)},
            {TEXT("corporate_spy"), FVector(150.0f, -850.0f, 0.0f)},
            {TEXT("final_boss"), FVector(1250.0f, 280.0f, 0.0f)},
        };
        for (const auto& Def : Defs)
        {
            const FString Arch(Def.Arch);
            UStaticMesh* Mesh = DefaultNpcMesh;
            if (Arch == TEXT("final_boss") && FinalBossMesh)
            {
                Mesh = FinalBossMesh;
            }
            else if (TObjectPtr<UStaticMesh>* Found = ArchetypeMesh.Find(Arch))
            {
                Mesh = *Found;
            }
            FVector Loc = PLoc + Def.Offset;
            Loc.Z = 2.0f;
            FActorSpawnParameters Params;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            ADemonNPC* Npc = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(), Loc, FRotator::ZeroRotator, Params);
            if (Npc)
            {
                Npc->InitFromMarker(1, Arch, Loc);
                Npc->SetBodyMesh(Mesh);
                CombatTestNpcs.Add(Npc);
                if (Arch == TEXT("final_boss"))
                {
                    CombatTestBoss = Npc;
                }
            }
        }
        if (Ch)
        {
            Ch->Health = 100.0f;
            Ch->Armor = 50.0f;
        }
        NpcShots = 0;
        NpcHits = 0;
        CombatTestPhase = 2;
        CombatTestTimer = 5.0f;
        UE_LOG(LogTemp, Display, TEXT("DEMON COMBAT TEST: spawned squad=4 boss=%d at player=(%.0f, %.0f)"),
               CombatTestBoss ? 1 : 0, PLoc.X, PLoc.Y);
        return;
    }
    if (CombatTestPhase == 2)
    {
        CombatTestTimer -= Dt;
        // Drop the boss below 50% after ~1 s to verify the enrage phase + guards.
        if (CombatTestTimer <= 4.0f && CombatTestBoss && !CombatTestBoss->bEnraged && !CombatTestBoss->bDead)
        {
            const float ToThreshold = CombatTestBoss->Health - CombatTestBoss->MaxHealth * 0.44f;
            if (ToThreshold > 0.0f)
            {
                CombatTestBoss->TakeHit(ToThreshold);
            }
            UE_LOG(LogTemp, Display, TEXT("DEMON COMBAT TEST: boss triggered health=%.0f enraged=%d"),
                   CombatTestBoss->Health, CombatTestBoss->bEnraged ? 1 : 0);
        }
        if (CombatTestTimer <= 0.0f)
        {
            int32 Alive = 0;
            for (ADemonNPC* Npc : CombatTestNpcs)
            {
                if (Npc && !Npc->bDead)
                {
                    ++Alive;
                }
            }
            const int32 MissionNpcs = MissionSpawnedNpcs.Num();
            const bool bEnraged = CombatTestBoss && CombatTestBoss->bEnraged;
            const bool bPass = NpcShots > 0 && NpcHits > 0 && Alive >= 1 && bEnraged &&
                               MissionNpcs >= 2 && Ch && Ch->Health > 0.0f;
            UE_LOG(LogTemp, Display,
                   TEXT("DEMON COMBAT TEST: %s shots=%d hits=%d alive=%d player_health=%.0f armor=%.0f boss_enraged=%d mission_npcs=%d"),
                   bPass ? TEXT("PASS") : TEXT("FAIL"),
                   NpcShots, NpcHits, Alive, Ch ? Ch->Health : 0.0f, Ch ? Ch->Armor : 0.0f,
                   bEnraged ? 1 : 0, MissionNpcs);
            for (ADemonNPC* Npc : CombatTestNpcs)
            {
                if (Npc && !Npc->bDead)
                {
                    Npc->TakeHit(9999.0f);
                }
            }
            for (ADemonNPC* Npc : MissionSpawnedNpcs)
            {
                if (Npc && !Npc->bDead)
                {
                    Npc->TakeHit(9999.0f);
                }
            }
            CleanupMissionContent();
            PendingRespawns.Reset();
            if (Ch)
            {
                UE_LOG(LogTemp, Display,
                       TEXT("DEMON COMBAT TEST: arsenal pistol=%d/%d smg=%d/%d shotgun=%d/%d rifle=%d/%d money=%d xp=%d"),
                       Ch->GetSlotAmmo(0), Ch->GetSlotReserve(0), Ch->GetSlotAmmo(1), Ch->GetSlotReserve(1),
                       Ch->GetSlotAmmo(2), Ch->GetSlotReserve(2), Ch->GetSlotAmmo(3), Ch->GetSlotReserve(3),
                       GS ? GS->Campaign.Money : 0, GS ? GS->Campaign.XP : 0);
            }
            CombatTestPhase = 0;
            FPlatformMisc::RequestExit(false);
        }
    }
}

ADemonCharacter* ADemonGameMode::GetShopCharacter(APlayerController* PC) const
{
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (ADemonCharacter* Ch = Cast<ADemonCharacter>(Pawn))
    {
        return Ch;
    }
    if (ADemonCar* Car = Cast<ADemonCar>(Pawn))
    {
        return Car->Driver.Get();
    }
    return nullptr;
}

void ADemonGameMode::SyncProgression(ADemonCharacter* Ch, ADemonGameState* GS)
{
    if (Ch && GS)
    {
        Ch->CaptureProgression(GS->Campaign);
    }
}

void ADemonGameMode::ApplyPlayerProgressionIfNeeded(APawn* Player, ADemonGameState* GS)
{
    if (bPlayerProgressionApplied || !Player || !GS)
    {
        return;
    }
    if (ADemonCharacter* Ch = Cast<ADemonCharacter>(Player))
    {
        Ch->ApplyProgression(GS->Campaign);
        bPlayerProgressionApplied = true;
    }
}

ADemonCar* ADemonGameMode::DeliverGarageCar(APlayerController* PC, ADemonCharacter* Ch)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return nullptr;
    }
    APawn* BasePawn = PC ? PC->GetPawn() : nullptr;
    if (!BasePawn)
    {
        BasePawn = Ch;
    }
    if (!BasePawn)
    {
        return nullptr;
    }
    const FVector Base = BasePawn->GetActorLocation();
    FVector Fwd = BasePawn->GetActorForwardVector();
    Fwd.Z = 0.0f;
    if (!Fwd.Normalize())
    {
        Fwd = FVector(1.0f, 0.0f, 0.0f);
    }
    FVector SpawnLoc = Base + Fwd * 650.0f;
    SpawnLoc.Z = 50.0f;
    FRotator SpawnRot = BasePawn->GetActorRotation();
    SpawnRot.Pitch = 0.0f;
    SpawnRot.Roll = 0.0f;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ADemonCar* Car = World->SpawnActor<ADemonCar>(ADemonCar::StaticClass(), SpawnLoc, SpawnRot, Params);
    if (Car)
    {
        Car->SetBodyMesh(DeliveryCarMesh);
        if (ADemonGameState* GS = GetGameState<ADemonGameState>())
        {
            Car->ApplyVehicleTuning(GS->Campaign.VehicleEngineLevel, GS->Campaign.VehicleHandlingLevel,
                                    GS->Campaign.VehicleArmorLevel, GS->Campaign.VehiclePaint, true);
        }
        Car->SetActorHiddenInGame(false);
        GarageCar = Car;
        UE_LOG(LogTemp, Display, TEXT("DEMON GARAGE: delivered car=%s at (%.0f, %.0f) mesh=%s"),
               *Car->GetName(), SpawnLoc.X, SpawnLoc.Y,
               DeliveryCarMesh ? *DeliveryCarMesh->GetName() : TEXT("none"));
    }
    return Car;
}

void ADemonGameMode::ApplyVehicleTuningToCars(bool bRepair)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    UWorld* World = GetWorld();
    if (!GS || !World)
    {
        return;
    }
    const FDemonCampaign& C = GS->Campaign;
    int32 Applied = 0;
    for (TActorIterator<ADemonCar> It(World); It; ++It)
    {
        ADemonCar* Car = *It;
        if (!Car || Car->IsHidden() || Car->IsAmbientTraffic() || Car->IsPoliceUnit())
        {
            continue;
        }
        Car->ApplyVehicleTuning(C.VehicleEngineLevel, C.VehicleHandlingLevel, C.VehicleArmorLevel,
                                C.VehiclePaint, bRepair);
        ++Applied;
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON CAR tuning applied: cars=%d engine=%d handling=%d armor=%d paint=%d repair=%d"),
           Applied, C.VehicleEngineLevel, C.VehicleHandlingLevel, C.VehicleArmorLevel, C.VehiclePaint, bRepair ? 1 : 0);
}

bool ADemonGameMode::AttemptShopPurchase(int32 ItemIndex, APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    ADemonCharacter* Ch = GetShopCharacter(PC);
    UWorld* World = GetWorld();
    if (!GS || !Ch || !World)
    {
        return false;
    }
    FDemonCampaign& C = GS->Campaign;
    const float Now = World->GetRealTimeSeconds();
    auto Deny = [&](const TCHAR* Notice) -> bool
    {
        GS->ShowMenuNotice(Notice, Now, 2.5f);
        UE_LOG(LogTemp, Display, TEXT("DEMON SHOP: denied item=%d reason=%s money=%d"),
               ItemIndex, Notice, C.Money);
        DemonAudio::Play(this, TEXT("SW_Interact"), 0.4f, 0.6f);
        DemonAudio::Play(this, TEXT("VO_Shop_Deny"), 0.85f);
        return false;
    };
    auto Commit = [&](const FString& Notice) -> bool
    {
        Ch->CaptureProgression(C);
        const bool bSaved = GS->SaveCampaign();
        GS->ShowMenuNotice(bSaved ? Notice : Notice + TEXT(" (SAVE FAILED)"), Now, bSaved ? 2.5f : 3.5f);
        DemonAudio::Play(this, TEXT("SW_Cash"), 0.45f, 1.05f);
        DemonAudio::Play(this, TEXT("VO_Shop_Buy"), 0.85f);
        UE_LOG(LogTemp, Display,
               TEXT("DEMON SHOP: bought item=%d name=%s money=%d owned_mask=%d equipped=%d vital=%d garage=%d saved=%d"),
               ItemIndex, *Notice, C.Money, C.OwnedWeaponMask, C.EquippedWeapon, C.VitalLevel,
               C.bOwnsGarage ? 1 : 0, bSaved ? 1 : 0);
        return true;
    };

    switch (ItemIndex)
    {
    case DemonShop::BuySmg:
    case DemonShop::BuyShotgun:
    case DemonShop::BuyRifle:
    {
        const int32 Slot = ItemIndex == DemonShop::BuySmg ? 1 : (ItemIndex == DemonShop::BuyShotgun ? 2 : 3);
        const TCHAR* WeaponName = Slot == 1 ? TEXT("SMG") : (Slot == 2 ? TEXT("SHOTGUN") : TEXT("RIFLE"));
        if (Ch->OwnsWeapon(Slot))
        {
            return Deny(TEXT("ALREADY OWNED"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        Ch->GrantWeapon(Slot);
        return Commit(FString::Printf(TEXT("BOUGHT %s"), WeaponName));
    }
    case DemonShop::AmmoRefill:
    {
        if (Ch->IsAmmoFull())
        {
            return Deny(TEXT("AMMO ALREADY FULL"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        Ch->RefillAllAmmo();
        return Commit(TEXT("AMMO REFILLED"));
    }
    case DemonShop::ArmorRefill:
    {
        if (Ch->IsArmorFull())
        {
            return Deny(TEXT("ARMOR ALREADY FULL"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        Ch->RefillArmor();
        return Commit(TEXT("ARMOR RESTORED"));
    }
    case DemonShop::TraumaKit:
    {
        if (Ch->IsHealthFull())
        {
            return Deny(TEXT("HEALTH ALREADY FULL"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        Ch->RefillHealth();
        return Commit(TEXT("HEALTH RESTORED"));
    }
    case DemonShop::VitalUpgrade:
    {
        if (C.VitalLevel >= DemonShop::MaxVitalLevel)
        {
            return Deny(TEXT("ALREADY MAXED"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        ++C.VitalLevel;
        Ch->ApplyVitalLevel(C.VitalLevel, true);
        return Commit(TEXT("VITAL UPGRADE APPLIED"));
    }
    case DemonShop::GaragePass:
    {
        if (C.bOwnsGarage)
        {
            return Deny(TEXT("ALREADY OWNED"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        C.bOwnsGarage = true;
        return Commit(TEXT("GARAGE PASS OWNED"));
    }
    case DemonShop::RequestCar:
    {
        if (!C.bOwnsGarage)
        {
            return Deny(TEXT("GARAGE PASS REQUIRED"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        if (!DeliverGarageCar(PC, Ch))
        {
            return Deny(TEXT("DELIVERY FAILED"));
        }
        C.Money -= Cost;
        return Commit(TEXT("CAR DELIVERED"));
    }
    case DemonShop::EngineTune:
    {
        if (C.VehicleEngineLevel >= DemonShop::MaxVehicleLevel)
        {
            return Deny(TEXT("ALREADY MAXED"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        ++C.VehicleEngineLevel;
        ApplyVehicleTuningToCars(false);
        return Commit(FString::Printf(TEXT("ENGINE TUNED RANK %d/2"), C.VehicleEngineLevel));
    }
    case DemonShop::HandlingKit:
    {
        if (C.VehicleHandlingLevel >= DemonShop::MaxVehicleLevel)
        {
            return Deny(TEXT("ALREADY MAXED"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        ++C.VehicleHandlingLevel;
        ApplyVehicleTuningToCars(false);
        return Commit(FString::Printf(TEXT("HANDLING KIT RANK %d/2"), C.VehicleHandlingLevel));
    }
    case DemonShop::ArmorPlating:
    {
        if (C.VehicleArmorLevel >= DemonShop::MaxVehicleLevel)
        {
            return Deny(TEXT("ALREADY MAXED"));
        }
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        ++C.VehicleArmorLevel;
        ApplyVehicleTuningToCars(true);
        return Commit(FString::Printf(TEXT("ARMOR PLATING RANK %d/2"), C.VehicleArmorLevel));
    }
    case DemonShop::Respray:
    {
        const int32 Cost = DemonShop::PriceForItem(ItemIndex, C);
        if (C.Money < Cost)
        {
            return Deny(TEXT("NOT ENOUGH CASH"));
        }
        C.Money -= Cost;
        C.VehiclePaint = (C.VehiclePaint + 1) % DemonShop::VehiclePaintCount;
        ApplyVehicleTuningToCars(true);
        return Commit(FString::Printf(TEXT("RESPAYED %s"), DemonShop::PaintName(C.VehiclePaint)));
    }
    default:
        return false;
    }
}

void ADemonGameMode::DriveShopTest(APawn* Player, APlayerController* PC, float Dt)
{
    UWorld* World = GetWorld();
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    ADemonCharacter* Ch = GetShopCharacter(PC);
    if (!World || !GS || !Ch || !PC)
    {
        return;
    }
    if (ShopTestPhase == 1)
    {
        ShopTestTimer -= Dt;
        if (ShopTestTimer > 0.0f)
        {
            return;
        }
        ShopTestChecks = 0;
        ShopTestFail.Reset();
        auto Check = [this](bool bCond, const TCHAR* Desc)
        {
            ++ShopTestChecks;
            if (!bCond)
            {
                if (ShopTestFail.IsEmpty())
                {
                    ShopTestFail = Desc;
                }
                UE_LOG(LogTemp, Error, TEXT("DEMON SHOP TEST: check failed: %s"), Desc);
            }
        };
        FDemonCampaign& C = GS->Campaign;

        Check(Ch->OwnsWeapon(0), TEXT("pistol owned at start"));
        Check(!Ch->OwnsWeapon(1), TEXT("smg locked at start"));
        Check(Ch->GetWeaponIndex() == 0, TEXT("pistol equipped at start"));
        Ch->VehicleSwitchWeapon(1);
        Check(Ch->GetWeaponIndex() == 0, TEXT("locked weapon switch rejected"));

        C.Money = 30000;
        UE_LOG(LogTemp, Display, TEXT("DEMON SHOP TEST: test credit $30000"));
        const int32 MoneyStart = C.Money;

        Check(!AttemptShopPurchase(DemonShop::RequestCar, PC), TEXT("request car denied without garage pass"));
        Check(C.Money == MoneyStart, TEXT("denied request car not charged"));

        Check(AttemptShopPurchase(DemonShop::BuySmg, PC), TEXT("buy smg"));
        Check(C.Money == 27500, TEXT("smg price charged"));
        Check(Ch->OwnsWeapon(1) && Ch->GetWeaponIndex() == 1, TEXT("smg owned and equipped"));
        Check(Ch->GetSlotAmmo(1) == 30 && Ch->GetSlotReserve(1) == 120, TEXT("smg starts full"));
        Check(!AttemptShopPurchase(DemonShop::BuySmg, PC), TEXT("duplicate smg denied"));
        Check(C.Money == 27500, TEXT("duplicate smg not charged"));

        Check(AttemptShopPurchase(DemonShop::BuyShotgun, PC), TEXT("buy shotgun"));
        Check(C.Money == 24300, TEXT("shotgun price charged"));
        Check(Ch->OwnsWeapon(2) && Ch->GetWeaponIndex() == 2, TEXT("shotgun owned and equipped"));
        Check(Ch->GetSlotAmmo(2) == 6 && Ch->GetSlotReserve(2) == 24, TEXT("shotgun starts full"));

        Check(AttemptShopPurchase(DemonShop::BuyRifle, PC), TEXT("buy rifle"));
        Check(C.Money == 19300, TEXT("rifle price charged"));
        Check(Ch->OwnsWeapon(3) && Ch->GetWeaponIndex() == 3, TEXT("rifle owned and equipped"));
        Check(Ch->GetSlotAmmo(3) == 5 && Ch->GetSlotReserve(3) == 20, TEXT("rifle starts full"));
        Check(Ch->GetOwnedWeaponMask() == 0xF, TEXT("full arsenal owned"));

        Check(!Ch->IsAmmoFull(), TEXT("ammo not full before refill"));
        Check(AttemptShopPurchase(DemonShop::AmmoRefill, PC), TEXT("buy ammo refill"));
        Check(C.Money == 18850, TEXT("ammo refill price charged"));
        Check(Ch->IsAmmoFull(), TEXT("ammo full after refill"));
        Check(Ch->GetSlotReserve(3) == 40, TEXT("rifle reserve capped to max"));
        Check(!AttemptShopPurchase(DemonShop::AmmoRefill, PC), TEXT("ammo refill denied when full"));
        Check(C.Money == 18850, TEXT("denied ammo refill not charged"));

        Ch->SetArmor(10.0f);
        Check(AttemptShopPurchase(DemonShop::ArmorRefill, PC), TEXT("buy armor refill"));
        Check(C.Money == 18100, TEXT("armor refill price charged"));
        Check(Ch->IsArmorFull(), TEXT("armor restored to cap"));
        Check(!AttemptShopPurchase(DemonShop::ArmorRefill, PC), TEXT("armor refill denied when full"));
        Check(C.Money == 18100, TEXT("denied armor refill not charged"));

        Ch->Health = 30.0f;
        Check(AttemptShopPurchase(DemonShop::TraumaKit, PC), TEXT("buy trauma kit"));
        Check(C.Money == 17500, TEXT("trauma kit price charged"));
        Check(Ch->IsHealthFull(), TEXT("health restored to max"));
        Check(!AttemptShopPurchase(DemonShop::TraumaKit, PC), TEXT("trauma kit denied when full"));
        Check(C.Money == 17500, TEXT("denied trauma kit not charged"));

        Check(AttemptShopPurchase(DemonShop::VitalUpgrade, PC), TEXT("buy vital upgrade rank 1"));
        Check(C.Money == 13500, TEXT("vital rank 1 price charged"));
        Check(C.VitalLevel == 1 && Ch->GetVitalLevel() == 1, TEXT("vital level 1 applied"));
        Check(FMath::IsNearlyEqual(Ch->MaxHealth, 125.0f) && FMath::IsNearlyEqual(Ch->MaxArmor, 75.0f), TEXT("rank 1 raises max health/armor"));
        Check(FMath::IsNearlyEqual(Ch->Health, 125.0f) && FMath::IsNearlyEqual(Ch->Armor, 75.0f), TEXT("rank 1 fills vitals"));

        Check(AttemptShopPurchase(DemonShop::VitalUpgrade, PC), TEXT("buy vital upgrade rank 2"));
        Check(C.Money == 5500, TEXT("vital rank 2 price charged"));
        Check(C.VitalLevel == 2 && FMath::IsNearlyEqual(Ch->MaxHealth, 150.0f) && FMath::IsNearlyEqual(Ch->MaxArmor, 100.0f), TEXT("rank 2 raises max health/armor"));
        Check(FMath::IsNearlyEqual(Ch->Health, 150.0f) && FMath::IsNearlyEqual(Ch->Armor, 100.0f), TEXT("rank 2 fills vitals"));
        Check(!AttemptShopPurchase(DemonShop::VitalUpgrade, PC), TEXT("vital upgrade denied at max"));
        Check(C.Money == 5500, TEXT("denied vital upgrade not charged"));

        Check(AttemptShopPurchase(DemonShop::GaragePass, PC), TEXT("buy garage pass"));
        Check(C.Money == 2500 && C.bOwnsGarage, TEXT("garage pass charged and owned"));
        Check(!AttemptShopPurchase(DemonShop::GaragePass, PC), TEXT("duplicate garage pass denied"));
        Check(C.Money == 2500, TEXT("duplicate garage pass not charged"));

        Check(AttemptShopPurchase(DemonShop::RequestCar, PC), TEXT("request delivery car"));
        Check(C.Money == 2250, TEXT("delivery price charged"));
        Check(GarageCar && !GarageCar->IsHidden(), TEXT("garage car spawned and visible"));
        Check(GarageCar && FVector::Dist(GarageCar->GetActorLocation(), Ch->GetActorLocation()) < 1200.0f, TEXT("garage car delivered nearby"));

        Ch->CaptureProgression(C);
        GS->SaveCampaign();
        FDemonCampaign Reload;
        Reload.LoadChapters();
        bool bUsedBackup = false;
        bool bPrimaryCorrupt = false;
        const bool bReload = LoadDemonFromFile(ADemonGameState::DefaultSavePath(), Reload, &bUsedBackup, &bPrimaryCorrupt);
        Check(bReload && !bUsedBackup && !bPrimaryCorrupt, TEXT("progression save reloads cleanly"));
        Check(Reload.OwnedWeaponMask == 0xF, TEXT("persisted full owned mask"));
        Check(Reload.EquippedWeapon == 3, TEXT("persisted equipped rifle"));
        Check(Reload.VitalLevel == 2, TEXT("persisted vital level 2"));
        Check(Reload.bOwnsGarage, TEXT("persisted garage pass"));
        Check(Reload.Money == 2250, TEXT("persisted money after purchases"));
        Check(Reload.WeaponReserve.IsValidIndex(3) && Reload.WeaponReserve[3] == 40, TEXT("persisted rifle reserve"));
        Check(Reload.WeaponAmmo.IsValidIndex(3) && Reload.WeaponAmmo[3] == 5, TEXT("persisted rifle magazine"));
        Check(FMath::IsNearlyEqual(Reload.SavedArmor, 100.0f, 0.5f), TEXT("persisted armor at upgraded cap"));

        const bool bPass = ShopTestFail.IsEmpty();
        UE_LOG(LogTemp, Display,
               TEXT("DEMON SHOP TEST: %s checks=%d money=%d owned_mask=%d equipped=%d vital=%d garage=%d car=%s"),
               bPass ? TEXT("PASS") : TEXT("FAIL"), ShopTestChecks, C.Money, C.OwnedWeaponMask, C.EquippedWeapon,
               C.VitalLevel, C.bOwnsGarage ? 1 : 0, GarageCar ? *GarageCar->GetName() : TEXT("none"));
        ShopTestPhase = 2;
        ShopTestTimer = 1.0f;
        return;
    }
    if (ShopTestPhase == 2)
    {
        ShopTestTimer -= Dt;
        if (ShopTestTimer <= 0.0f)
        {
            ShopTestPhase = 0;
            FPlatformMisc::RequestExit(false);
        }
    }
}

FVector2D ADemonGameMode::SideJobClamp(const FVector2D& P) const
{
    const float Lim = DemonWorld::HalfMapCm - 4000.0f;
    return FVector2D(FMath::Clamp(P.X, -Lim, Lim), FMath::Clamp(P.Y, -Lim, Lim));
}

ADemonNPC* ADemonGameMode::SpawnSideJobNpc(int32 Chapter, const FString& Arch, const FVector2D& Pos)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return nullptr;
    }
    UStaticMesh* Mesh = DefaultNpcMesh;
    if (TObjectPtr<UStaticMesh>* Found = ArchetypeMesh.Find(Arch))
    {
        if (*Found)
        {
            Mesh = *Found;
        }
    }
    const FVector Loc(Pos.X, Pos.Y, 2.0f);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ADemonNPC* Npc = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(), Loc, FRotator::ZeroRotator, Params);
    if (Npc)
    {
        Npc->InitFromMarker(Chapter, Arch, Loc);
        Npc->SetBodyMesh(Mesh);
    }
    return Npc;
}

void ADemonGameMode::CleanupSideJobNpcs()
{
    if (SideJobRivalCar)
    {
        SideJobRivalCar->Destroy();
        SideJobRivalCar = nullptr;
    }
    for (ADemonNPC* Npc : SideJobNpcs)
    {
        if (Npc && !Npc->bDead)
        {
            Npc->SetActorHiddenInGame(true);
            Npc->SetActorTickEnabled(false);
            Npc->SetActorEnableCollision(false);
            Npc->bDead = true;
        }
    }
    SideJobNpcs.Reset();
    SideJobTargetNpc = nullptr;
}

bool ADemonGameMode::StartSideJob(int32 Kind, APlayerController* PC)
{
    if (Kind < DemonSideJob::Taxi || Kind > DemonSideJob::Rampage)
    {
        return false;
    }
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    UWorld* World = GetWorld();
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!GS || !World || !Pawn)
    {
        return false;
    }
    if (ActiveSideJob != DemonSideJob::None)
    {
        UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB: abandoning old kind=%d for new kind=%d"), ActiveSideJob, Kind);
        CleanupSideJobNpcs();
    }
    ActiveSideJob = Kind;
    SideJobStage = 0;
    SideJobKills = 0;
    SideJobPoints.Reset();
    SideJobTimeLeft = 0.0f;
    SideJobLogTimer = 0.0f;

    const FVector Loc = Pawn->GetActorLocation();
    FVector Fwd = Pawn->GetActorForwardVector();
    Fwd.Z = 0.0f;
    if (!Fwd.Normalize())
    {
        Fwd = FVector(1.0f, 0.0f, 0.0f);
    }
    const FVector Right(-Fwd.Y, Fwd.X, 0.0f);
    SideJobBase = FVector2D(Loc.X, Loc.Y);
    auto Pt = [&](float Forward, float Lateral) -> FVector2D
    {
        return SideJobClamp(SideJobBase + FVector2D(Fwd.X * Forward + Right.X * Lateral,
                                                    Fwd.Y * Forward + Right.Y * Lateral));
    };
    auto Around = [&](const FVector2D& Center, float Forward, float Lateral) -> FVector2D
    {
        return SideJobClamp(Center + FVector2D(Fwd.X * Forward + Right.X * Lateral,
                                               Fwd.Y * Forward + Right.Y * Lateral));
    };
    const int32 Chapter = FMath::Clamp(GS->Campaign.CurrentChapter, 1, 8);
    FVector2D Marker = SideJobBase;

    if (Kind == DemonSideJob::Taxi)
    {
        SideJobPoints.Add(Pt(1200.0f, 0.0f));
        SideJobPoints.Add(Pt(4200.0f, 1800.0f));
        SideJobTimeLeft = 75.0f;
        Marker = SideJobPoints[0];
    }
    else if (Kind == DemonSideJob::Courier)
    {
        SideJobPoints.Add(Pt(800.0f, -400.0f));
        SideJobPoints.Add(Pt(3600.0f, 2600.0f));
        SideJobTimeLeft = 70.0f;
        Marker = SideJobPoints[0];
    }
    else if (Kind == DemonSideJob::StreetRace)
    {
        SideJobPoints.Add(Pt(1200.0f, 300.0f));
        SideJobPoints.Add(Pt(2600.0f, 1900.0f));
        SideJobPoints.Add(Pt(1200.0f, -1900.0f));
        SideJobPoints.Add(Pt(-900.0f, 100.0f));
        SideJobTimeLeft = 55.0f;
        Marker = SideJobPoints[0];
        // Spawn an AI rival car that races the same checkpoint route.
        UStaticMesh* RivalMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Bespoke/hero_taxi.hero_taxi"));
        if (!RivalMesh)
        {
            RivalMesh = DeliveryCarMesh;
        }
        if (RivalMesh)
        {
            const FVector RLoc(SideJobBase.X + Right.X * 420.0f - Fwd.X * 520.0f,
                               SideJobBase.Y + Right.Y * 420.0f - Fwd.Y * 520.0f, 50.0f);
            FActorSpawnParameters RParams;
            RParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            SideJobRivalCar = World->SpawnActor<ADemonCar>(
                ADemonCar::StaticClass(), RLoc, FRotator(0.0f, Fwd.Rotation().Yaw, 0.0f), RParams);
            if (SideJobRivalCar)
            {
                SideJobRivalCar->SetBodyMesh(RivalMesh);
                SideJobRivalCar->ConfigureRacePath(SideJobPoints, 1150.0f);
                UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB: street race rival spawned mesh=%s"), *RivalMesh->GetName());
            }
        }
    }
    else if (Kind == DemonSideJob::HitContract)
    {
        const FVector2D TargetPos = Pt(2000.0f, 250.0f);
        if (ADemonNPC* Target = SpawnSideJobNpc(Chapter, TEXT("corporate_spy"), TargetPos))
        {
            Target->MaxHealth = 220.0f;
            Target->Health = 220.0f;
            Target->bIsBoss = false;
            SideJobNpcs.Add(Target);
            SideJobTargetNpc = Target;
        }
        for (int32 i = 0; i < 2; ++i)
        {
            const FVector2D GuardPos = Around(TargetPos, 220.0f + i * 140.0f, i == 0 ? 260.0f : -260.0f);
            if (ADemonNPC* Guard = SpawnSideJobNpc(Chapter, TEXT("yakuza"), GuardPos))
            {
                SideJobNpcs.Add(Guard);
            }
        }
        if (!SideJobTargetNpc)
        {
            ActiveSideJob = DemonSideJob::None;
            return false;
        }
        Marker = TargetPos;
        SideJobTimeLeft = 90.0f;
    }
    else if (Kind == DemonSideJob::Rampage)
    {
        const FVector2D Center = Pt(1100.0f, 0.0f);
        for (int32 i = 0; i < 6; ++i)
        {
            const FString Arch = (i == 2 || i == 5) ? TEXT("racer") : TEXT("yakuza");
            const FVector2D Pos = Pt(900.0f + (i % 2) * 420.0f, ((float)i - 2.5f) * 330.0f);
            if (ADemonNPC* Npc = SpawnSideJobNpc(Chapter, Arch, Pos))
            {
                SideJobNpcs.Add(Npc);
            }
        }
        if (SideJobNpcs.Num() == 0)
        {
            ActiveSideJob = DemonSideJob::None;
            return false;
        }
        Marker = Center;
        SideJobTimeLeft = 75.0f;
    }

    GS->SideJobMarkerWorld = Marker;
    GS->SideJobText = FString::Printf(TEXT("SIDE JOB: %s"), DemonSideJob::NameForKind(Kind));
    GS->MissionIntroTitle = DemonSideJob::NameForKind(Kind);
    GS->MissionIntroSub = FString::Printf(TEXT("SIDE JOB  -  REWARD $%d  +%d XP"),
                                          DemonSideJob::RewardMoney(Kind), DemonSideJob::RewardXP(Kind));
    GS->MissionIntroTimer = 3.8f;
    if (GetWorld())
    {
        GS->ShowSubtitle(FString::Printf(TEXT("[FIXER] Side job started: %s"), DemonSideJob::NameForKind(Kind)),
                         GetWorld()->GetRealTimeSeconds(), 4.5f);
    }
    DemonAudio::Play(this, TEXT("VO_Fixer_Start"), 0.95f);
    UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB: started kind=%d name=%s at (%.0f, %.0f) time=%.0f npcs=%d"),
           Kind, DemonSideJob::NameForKind(Kind), Loc.X, Loc.Y, SideJobTimeLeft, SideJobNpcs.Num());
    return true;
}

void ADemonGameMode::FailSideJob(const TCHAR* Reason)
{
    if (ActiveSideJob == DemonSideJob::None)
    {
        return;
    }
    const int32 Kind = ActiveSideJob;
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    CleanupSideJobNpcs();
    if (GS)
    {
        GS->SideJobText.Reset();
        GS->SideJobMarkerWorld = FVector2D(0.0f, 0.0f);
        GS->ShowBanner(TEXT("SIDE JOB FAILED"), 1, 2.5f);
    }
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.4f, 0.55f);
    UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB: failed kind=%d name=%s reason=%s"),
           Kind, DemonSideJob::NameForKind(Kind), Reason);
    ActiveSideJob = DemonSideJob::None;
    SideJobStage = 0;
    SideJobKills = 0;
    SideJobTimeLeft = 0.0f;
    SideJobPoints.Reset();
}

void ADemonGameMode::CompleteSideJob(APlayerController* PC)
{
    if (ActiveSideJob == DemonSideJob::None)
    {
        return;
    }
    const int32 Kind = ActiveSideJob;
    const int32 Reward = DemonSideJob::RewardMoney(Kind);
    const int32 RewardXp = DemonSideJob::RewardXP(Kind);
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    CleanupSideJobNpcs();
    if (GS)
    {
        GS->Campaign.Money += Reward;
        GS->Campaign.XP += RewardXp;
        ++GS->Campaign.SideJobsCompleted;
        if (ADemonCharacter* Ch = GetShopCharacter(PC))
        {
            SyncProgression(Ch, GS);
        }
        const bool bSaved = GS->SaveCampaign();
        GS->SideJobText.Reset();
        GS->SideJobMarkerWorld = FVector2D(0.0f, 0.0f);
        GS->ShowBanner(FString::Printf(TEXT("SIDE JOB COMPLETE!   +$%d   +%d XP"), Reward, RewardXp), 0, 3.0f);
        if (GetWorld())
        {
            GS->ShowSubtitle(FString::Printf(TEXT("[FIXER] Side job complete: %s  +$%d"),
                                             DemonSideJob::NameForKind(Kind), Reward),
                             GetWorld()->GetRealTimeSeconds(), 4.5f);
        }
        UE_LOG(LogTemp, Display,
               TEXT("DEMON SIDEJOB: complete kind=%d name=%s reward=%d xp=%d total=%d money=%d saved=%d"),
               Kind, DemonSideJob::NameForKind(Kind), Reward, RewardXp, GS->Campaign.SideJobsCompleted,
               GS->Campaign.Money, bSaved ? 1 : 0);
    }
    DemonAudio::Play(this, TEXT("SW_MissionPass"), 0.8f);
    DemonAudio::Play(this, TEXT("SW_Cash"), 0.45f);
    DemonAudio::Play(this, TEXT("VO_Fixer_Pass"), 0.95f);
    ActiveSideJob = DemonSideJob::None;
    SideJobStage = 0;
    SideJobKills = 0;
    SideJobTimeLeft = 0.0f;
    SideJobPoints.Reset();
}

void ADemonGameMode::UpdateSideJob(APawn* Player, APlayerController* PC, float Dt)
{
    if (ActiveSideJob == DemonSideJob::None)
    {
        return;
    }
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS)
    {
        FailSideJob(TEXT("no game state"));
        return;
    }
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn)
    {
        Pawn = Player;
    }
    if (!Pawn)
    {
        FailSideJob(TEXT("no player"));
        return;
    }
    const FVector Loc = Pawn->GetActorLocation();
    const FVector2D PlayerPos(Loc.X, Loc.Y);
    const bool bInVehicle = Cast<ADemonCar>(Pawn) != nullptr;
    SideJobTimeLeft -= Dt;
    SideJobLogTimer -= Dt;
    if (SideJobTimeLeft <= 0.0f)
    {
        FailSideJob(TEXT("time expired"));
        return;
    }
    const int32 Kind = ActiveSideJob;
    float MarkerDist = 0.0f;

    if (Kind == DemonSideJob::Taxi || Kind == DemonSideJob::Courier)
    {
        if (SideJobPoints.Num() < 2)
        {
            FailSideJob(TEXT("bad route"));
            return;
        }
        const bool bNeedVehicle = Kind == DemonSideJob::Taxi;
        const float Radius = bNeedVehicle ? 600.0f : 380.0f;
        const FVector2D PlayerPos2D = PlayerPos;
        if (SideJobStage == 0)
        {
            if (FVector2D::Distance(PlayerPos2D, SideJobPoints[0]) <= Radius && (!bNeedVehicle || bInVehicle))
            {
                SideJobStage = 1;
                GS->SideJobMarkerWorld = SideJobPoints[1];
                SideJobTimeLeft = FMath::Min(SideJobTimeLeft, bNeedVehicle ? 50.0f : 45.0f);
                DemonAudio::Play(this, TEXT("SW_Interact"), 0.55f, 1.1f);
                UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB: kind=%d stage=1 picked_up at (%.0f, %.0f) time=%.0f"),
                       Kind, Loc.X, Loc.Y, SideJobTimeLeft);
            }
        }
        else if (FVector2D::Distance(PlayerPos2D, SideJobPoints[1]) <= Radius && (!bNeedVehicle || bInVehicle))
        {
            CompleteSideJob(PC);
            return;
        }
        const FVector2D Cur = SideJobPoints.IsValidIndex(SideJobStage) ? SideJobPoints[SideJobStage] : SideJobPoints[0];
        MarkerDist = FVector2D::Distance(PlayerPos2D, Cur);
        if (Kind == DemonSideJob::Taxi)
        {
            GS->SideJobText = SideJobStage == 0
                ? FString::Printf(TEXT("SIDE JOB: TAXI - pick up fare (vehicle)  %.0f m  %.0fs"), MarkerDist / 100.0f, FMath::Max(0.0f, SideJobTimeLeft))
                : FString::Printf(TEXT("SIDE JOB: TAXI - deliver fare  %.0f m  %.0fs"), MarkerDist / 100.0f, FMath::Max(0.0f, SideJobTimeLeft));
        }
        else
        {
            GS->SideJobText = SideJobStage == 0
                ? FString::Printf(TEXT("SIDE JOB: COURIER - pick up package  %.0f m  %.0fs"), MarkerDist / 100.0f, FMath::Max(0.0f, SideJobTimeLeft))
                : FString::Printf(TEXT("SIDE JOB: COURIER - deliver package  %.0f m  %.0fs"), MarkerDist / 100.0f, FMath::Max(0.0f, SideJobTimeLeft));
        }
    }
    else if (Kind == DemonSideJob::StreetRace)
    {
        if (!SideJobPoints.IsValidIndex(SideJobStage))
        {
            FailSideJob(TEXT("bad route"));
            return;
        }
        if (bInVehicle && FVector2D::Distance(PlayerPos, SideJobPoints[SideJobStage]) <= 700.0f)
        {
            ++SideJobStage;
            if (SideJobStage >= SideJobPoints.Num())
            {
                CompleteSideJob(PC);
                return;
            }
            GS->SideJobMarkerWorld = SideJobPoints[SideJobStage];
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.15f);
            UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB: street_race checkpoint=%d/%d at (%.0f, %.0f)"),
                   SideJobStage, SideJobPoints.Num(), Loc.X, Loc.Y);
        }
        MarkerDist = FVector2D::Distance(PlayerPos, SideJobPoints[SideJobStage]);
        const int32 RivalCp = SideJobRivalCar ? FMath::Min(SideJobRivalCar->GetRaceIndex(), SideJobPoints.Num()) : 0;
        GS->SideJobText = FString::Printf(TEXT("SIDE JOB: STREET RACE - checkpoint %d/%d  %.0f m  %.0fs  RIVAL %d/%d"),
                                           SideJobStage + 1, SideJobPoints.Num(), MarkerDist / 100.0f,
                                           FMath::Max(0.0f, SideJobTimeLeft), RivalCp, SideJobPoints.Num());
    }
    else if (Kind == DemonSideJob::HitContract)
    {
        if (!SideJobTargetNpc || SideJobTargetNpc->bDead)
        {
            CompleteSideJob(PC);
            return;
        }
        const FVector TargetLoc = SideJobTargetNpc->GetActorLocation();
        MarkerDist = FVector2D::Distance(PlayerPos, FVector2D(TargetLoc.X, TargetLoc.Y));
        GS->SideJobText = FString::Printf(TEXT("SIDE JOB: HIT CONTRACT - eliminate target  %.0f m  %.0fs"),
                                          MarkerDist / 100.0f, FMath::Max(0.0f, SideJobTimeLeft));
    }
    else if (Kind == DemonSideJob::Rampage)
    {
        int32 Dead = 0;
        for (ADemonNPC* Npc : SideJobNpcs)
        {
            if (!Npc || Npc->bDead)
            {
                ++Dead;
            }
        }
        SideJobKills = Dead;
        if (SideJobNpcs.Num() > 0 && Dead >= SideJobNpcs.Num())
        {
            CompleteSideJob(PC);
            return;
        }
        MarkerDist = FVector2D::Distance(PlayerPos, GS->SideJobMarkerWorld);
        GS->SideJobText = FString::Printf(TEXT("SIDE JOB: RAMPAGE - eliminate %d/%d  %.0f m  %.0fs"),
                                          Dead, SideJobNpcs.Num(), MarkerDist / 100.0f, FMath::Max(0.0f, SideJobTimeLeft));
    }

    if (SideJobLogTimer <= 0.0f)
    {
        SideJobLogTimer = 2.0f;
        UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB: progress kind=%d stage=%d time=%.1f kills=%d text=%s"),
               Kind, SideJobStage, SideJobTimeLeft, SideJobKills, *GS->SideJobText);
    }
}

void ADemonGameMode::DriveSideJobTest(APawn* Player, APlayerController* PC, float Dt)
{
    UWorld* World = GetWorld();
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!World || !GS || !PC)
    {
        return;
    }
    auto Check = [this](bool bCond, const TCHAR* Desc)
    {
        ++SideJobTestChecks;
        if (!bCond)
        {
            if (SideJobTestFail.IsEmpty())
            {
                SideJobTestFail = Desc;
            }
            UE_LOG(LogTemp, Error, TEXT("DEMON SIDEJOB TEST: check failed: %s"), Desc);
        }
    };
    auto BeginJob = [this, &GS, PC](int32 Kind)
    {
        SideJobTestMoneyBefore = GS->Campaign.Money;
        SideJobTestDoneBefore = GS->Campaign.SideJobsCompleted;
        SideJobTestIndex = Kind;
        SideJobTestStepCount = 0;
        SideJobTestStepTimer = 0.35f;
        const bool bStarted = StartSideJob(Kind, PC);
        if (!bStarted)
        {
            ++SideJobTestChecks;
            if (SideJobTestFail.IsEmpty())
            {
                SideJobTestFail = TEXT("start side job");
            }
            UE_LOG(LogTemp, Error, TEXT("DEMON SIDEJOB TEST: check failed: start side job kind=%d"), Kind);
        }
    };

    if (SideJobTestPhase == 1)
    {
        SideJobTestTimer -= Dt;
        if (SideJobTestTimer > 0.0f)
        {
            return;
        }
        SideJobTestChecks = 0;
        SideJobTestFail.Reset();
        ADemonCharacter* Ch = Cast<ADemonCharacter>(PC->GetPawn());
        if (Ch && FirstCar && !FirstCar->Driver)
        {
            FirstCar->EnterVehicle(Ch);
            PC->Possess(FirstCar);
        }
        if (!Cast<ADemonCar>(PC->GetPawn()))
        {
            Check(false, TEXT("test vehicle acquired"));
            const bool bPass = SideJobTestFail.IsEmpty();
            UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB TEST: %s checks=%d money=%d side_jobs=%d"),
                   bPass ? TEXT("PASS") : TEXT("FAIL"), SideJobTestChecks, GS->Campaign.Money, GS->Campaign.SideJobsCompleted);
            SideJobTestPhase = 4;
            SideJobTestTimer = 1.0f;
            return;
        }
        BeginJob(DemonSideJob::Taxi);
        SideJobTestPhase = 2;
        return;
    }
    if (SideJobTestPhase == 2)
    {
        SideJobTestStepTimer -= Dt;
        if (SideJobTestStepTimer > 0.0f)
        {
            return;
        }
        const int32 Kind = SideJobTestIndex;
        if (ActiveSideJob != Kind)
        {
            Check(GS->Campaign.SideJobsCompleted == SideJobTestDoneBefore + 1, TEXT("completion increments side job count"));
            Check(GS->Campaign.Money >= SideJobTestMoneyBefore + DemonSideJob::RewardMoney(Kind), TEXT("completion pays reward"));
            Check(SideJobTestStepCount < 15, TEXT("completion reached in test budget"));
            UE_LOG(LogTemp, Display, TEXT("DEMON SIDEJOB TEST: completed kind=%d name=%s money=%d xp=%d count=%d"),
                   Kind, DemonSideJob::NameForKind(Kind), GS->Campaign.Money, GS->Campaign.XP, GS->Campaign.SideJobsCompleted);
            if (Kind >= DemonSideJob::Rampage)
            {
                SideJobTestPhase = 3;
                SideJobTestStepTimer = 0.45f;
                BeginJob(DemonSideJob::Courier);
                SideJobTimeLeft = 0.05f;   // force timeout failure
                return;
            }
            BeginJob(Kind + 1);
            return;
        }
        ++SideJobTestStepCount;
        if (SideJobTestStepCount > 15)
        {
            Check(false, TEXT("side job did not complete within test budget"));
            const int32 NextKind = Kind >= DemonSideJob::Rampage ? DemonSideJob::None : Kind + 1;
            FailSideJob(TEXT("test timeout"));
            if (NextKind == DemonSideJob::None)
            {
                SideJobTestPhase = 3;
                SideJobTestStepTimer = 0.45f;
                BeginJob(DemonSideJob::Courier);
                SideJobTimeLeft = 0.05f;
            }
            else
            {
                BeginJob(NextKind);
            }
            return;
        }
        if (Kind == DemonSideJob::Taxi || Kind == DemonSideJob::Courier || Kind == DemonSideJob::StreetRace)
        {
            APawn* P = PC->GetPawn();
            if (P)
            {
                const FVector2D Target = GS->SideJobMarkerWorld;
                P->SetActorLocation(FVector(Target.X, Target.Y, 52.0f), false, nullptr, ETeleportType::TeleportPhysics);
            }
            SideJobTestStepTimer = 0.35f;
        }
        else
        {
            for (ADemonNPC* Npc : SideJobNpcs)
            {
                if (Npc && !Npc->bDead)
                {
                    Npc->TakeHit(9999.0f);
                }
            }
            SideJobTestStepTimer = 0.35f;
        }
        return;
    }
    if (SideJobTestPhase == 3)
    {
        SideJobTestStepTimer -= Dt;
        if (SideJobTestStepTimer > 0.0f)
        {
            return;
        }
        Check(ActiveSideJob == DemonSideJob::None, TEXT("timed out side job cleared"));
        Check(GS->Campaign.SideJobsCompleted == SideJobTestDoneBefore, TEXT("failed side job does not increment count"));
        Check(GS->Campaign.Money == SideJobTestMoneyBefore, TEXT("failed side job pays nothing"));
        FDemonCampaign Reload;
        Reload.LoadChapters();
        bool bUsedBackup = false;
        bool bPrimaryCorrupt = false;
        const bool bReload = LoadDemonFromFile(ADemonGameState::DefaultSavePath(), Reload, &bUsedBackup, &bPrimaryCorrupt);
        Check(bReload && !bUsedBackup && !bPrimaryCorrupt, TEXT("side job save reloads cleanly"));
        Check(Reload.SideJobsCompleted == 5, TEXT("side job completions persisted"));
        const bool bPass = SideJobTestFail.IsEmpty();
        UE_LOG(LogTemp, Display,
               TEXT("DEMON SIDEJOB TEST: %s checks=%d money=%d xp=%d side_jobs=%d reload=%d"),
               bPass ? TEXT("PASS") : TEXT("FAIL"), SideJobTestChecks, GS->Campaign.Money, GS->Campaign.XP,
               GS->Campaign.SideJobsCompleted, Reload.SideJobsCompleted);
        SideJobTestPhase = 4;
        SideJobTestTimer = 1.0f;
        return;
    }
    if (SideJobTestPhase == 4)
    {
        SideJobTestTimer -= Dt;
        if (SideJobTestTimer <= 0.0f)
        {
            SideJobTestPhase = 0;
            FPlatformMisc::RequestExit(false);
        }
    }
}

bool ADemonGameMode::ToggleWaypointDistrict(int32 DistrictIndex, FString& OutMessage)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !GS->Campaign.Chapters.IsValidIndex(DistrictIndex))
    {
        OutMessage = TEXT("UNKNOWN DISTRICT");
        return false;
    }
    const FDemonChapter& Ch = GS->Campaign.Chapters[DistrictIndex];
    const FString Clean = Ch.Name.Replace(TEXT("_"), TEXT(" ")).ToUpper();
    const FVector2D Center = Ch.ZoneKm * DemonWorld::CmPerKm;
    if (GS->bHasWaypoint && GS->WaypointName == Ch.Name)
    {
        GS->bHasWaypoint = false;
        GS->WaypointWorld = FVector2D(0.0f, 0.0f);
        GS->WaypointName.Reset();
        OutMessage = FString::Printf(TEXT("WAYPOINT CLEARED: %s"), *Clean);
        UE_LOG(LogTemp, Display, TEXT("DEMON MAP: waypoint cleared district=%d name=%s"), DistrictIndex + 1, *Ch.Name);
        return true;
    }
    GS->bHasWaypoint = true;
    GS->WaypointWorld = Center;
    GS->WaypointName = Ch.Name;
    OutMessage = FString::Printf(TEXT("WAYPOINT SET: %s"), *Clean);
    UE_LOG(LogTemp, Display, TEXT("DEMON MAP: waypoint set district=%d name=%s at (%.0f, %.0f)"),
           DistrictIndex + 1, *Ch.Name, Center.X, Center.Y);
    return true;
}

bool ADemonGameMode::TryFastTravelDistrict(int32 DistrictIndex, APlayerController* PC, FString& OutMessage)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    UWorld* World = GetWorld();
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!GS || !World || !Pawn || !GS->Campaign.Chapters.IsValidIndex(DistrictIndex))
    {
        OutMessage = TEXT("CAN NOT TRAVEL RIGHT NOW");
        return false;
    }
    const FDemonChapter& Ch = GS->Campaign.Chapters[DistrictIndex];
    const FString Clean = Ch.Name.Replace(TEXT("_"), TEXT(" ")).ToUpper();
    if (Ch.Id > GS->Campaign.UnlockedChapter)
    {
        OutMessage = FString::Printf(TEXT("DISTRICT LOCKED: %s"), *Clean);
        return false;
    }
    if (ActiveSideJob != DemonSideJob::None)
    {
        OutMessage = TEXT("SIDE JOB ACTIVE - FAST TRAVEL BLOCKED");
        return false;
    }
    if (GS->Campaign.WantedLevel > 0)
    {
        OutMessage = TEXT("HEAT ACTIVE - FAST TRAVEL BLOCKED");
        return false;
    }
    const FVector2D Dest = Ch.ZoneKm * DemonWorld::CmPerKm;
    const FVector PL = Pawn->GetActorLocation();
    if (FVector2D::Distance(FVector2D(PL.X, PL.Y), Dest) < 25000.0f)
    {
        OutMessage = FString::Printf(TEXT("ALREADY IN %s"), *Clean);
        return false;
    }
    const int32 Cost = DemonWorld::FastTravelCost;
    if (GS->Campaign.Money < Cost)
    {
        OutMessage = FString::Printf(TEXT("NOT ENOUGH CASH - TRANSIT NEEDS $%d"), Cost);
        return false;
    }

    if (GS->MenuScreen != DemonMenu::None)
    {
        ClosePauseMenu(PC);
    }
    bool bVehicle = false;
    if (ADemonCar* Car = Cast<ADemonCar>(Pawn))
    {
        Car->State.Speed = 0.0f;
        Car->State.Pos = FVector2D(Dest.X, Dest.Y);
        Car->SetActorLocation(FVector(Dest.X, Dest.Y, 52.0f), false, nullptr, ETeleportType::TeleportPhysics);
        Car->SetActorRotation(FRotator::ZeroRotator);
        if (Car->Driver)
        {
            Car->Driver->GetCharacterMovement()->StopMovementImmediately();
        }
        PC->SetControlRotation(FRotator::ZeroRotator);
        bVehicle = true;
    }
    else if (ADemonCharacter* ChPawn = Cast<ADemonCharacter>(Pawn))
    {
        ChPawn->GetCharacterMovement()->StopMovementImmediately();
        ChPawn->SetActorLocation(FVector(Dest.X, Dest.Y, 110.0f), false, nullptr, ETeleportType::TeleportPhysics);
        PC->SetControlRotation(FRotator::ZeroRotator);
    }
    else
    {
        OutMessage = TEXT("CAN NOT TRAVEL RIGHT NOW");
        return false;
    }

    GS->Campaign.Money -= Cost;
    UpdateZoneStreaming(0.0f, FVector(Dest.X, Dest.Y, 110.0f));
    if (ADemonCharacter* SyncCh = GetShopCharacter(PC))
    {
        SyncProgression(SyncCh, GS);
    }
    const bool bSaved = GS->SaveCampaign();
    GS->ShowBanner(FString::Printf(TEXT("FAST TRAVEL: %s   -$%d"), *Clean, Cost), 0, 2.8f);
    DemonAudio::Play(this, TEXT("SW_MissionPass"), 0.55f, 1.3f);
    DemonAudio::Play(this, TEXT("VO_Travel_Arrive"), 0.9f);
    OutMessage = FString::Printf(TEXT("ARRIVED: %s (-$%d)"), *Clean, Cost);
    UE_LOG(LogTemp, Display,
           TEXT("DEMON TRAVEL: fast-travel district=%d name=%s cost=%d money=%d pos=(%.0f, %.0f) vehicle=%d saved=%d"),
           Ch.Id, *Ch.Name, Cost, GS->Campaign.Money, Dest.X, Dest.Y, bVehicle ? 1 : 0, bSaved ? 1 : 0);
    return true;
}

void ADemonGameMode::DriveTravelTest(APawn* Player, APlayerController* PC, float Dt)
{
    if (TravelTestPhase == 1)
    {
        TravelTestTimer -= Dt;
        if (TravelTestTimer > 0.0f)
        {
            return;
        }
        ADemonGameState* GS = GetGameState<ADemonGameState>();
        int32 Checks = 0;
        FString Fail;
        auto Check = [&](bool bCond, const TCHAR* Desc)
        {
            ++Checks;
            if (!bCond)
            {
                if (Fail.IsEmpty())
                {
                    Fail = Desc;
                }
                UE_LOG(LogTemp, Error, TEXT("DEMON TRAVEL TEST: check failed: %s"), Desc);
            }
        };
        ADemonCharacter* Ch = Cast<ADemonCharacter>(Player);
        Check(GS != nullptr && PC != nullptr && Player != nullptr && Ch != nullptr, TEXT("test state and player"));
        if (GS && PC && Player && Ch)
        {
            const int32 Money0 = GS->Campaign.Money;
            FString Msg;
            const FVector2D Start2D(Player->GetActorLocation().X, Player->GetActorLocation().Y);
            Check(GS->Campaign.Chapters.Num() == 8, TEXT("eight districts loaded"));
            Check(ToggleWaypointDistrict(1, Msg), TEXT("waypoint set"));
            Check(GS->bHasWaypoint, TEXT("waypoint active"));
            Check(GS->Campaign.Chapters.IsValidIndex(1) &&
                  GS->WaypointName == GS->Campaign.Chapters[1].Name, TEXT("waypoint stores district name"));
            Check(GS->Campaign.Chapters.IsValidIndex(1) &&
                  FVector2D::Distance(GS->WaypointWorld, GS->Campaign.Chapters[1].ZoneKm * DemonWorld::CmPerKm) < 100.0f,
                  TEXT("waypoint at district centre"));

            GS->Campaign.UnlockedChapter = 1;
            GS->Campaign.WantedLevel = 0;
            Check(!TryFastTravelDistrict(1, PC, Msg), TEXT("locked district rejects travel"));
            Check(GS->Campaign.Money == Money0, TEXT("locked rejection is free"));

            GS->Campaign.UnlockedChapter = 8;
            GS->Campaign.WantedLevel = 2;
            Check(!TryFastTravelDistrict(1, PC, Msg), TEXT("wanted level blocks travel"));
            Check(GS->Campaign.Money == Money0, TEXT("wanted rejection is free"));
            GS->Campaign.WantedLevel = 0;

            Check(StartSideJob(DemonSideJob::Courier, PC), TEXT("start side job for travel block"));
            Check(!TryFastTravelDistrict(1, PC, Msg), TEXT("active side job blocks travel"));
            Check(GS->Campaign.Money == Money0, TEXT("side job rejection is free"));
            FailSideJob(TEXT("travel test cleanup"));
            Check(ActiveSideJob == DemonSideJob::None && GS->SideJobText.IsEmpty(), TEXT("side job cleaned up"));

            GS->Campaign.Money = 50;
            Check(!TryFastTravelDistrict(1, PC, Msg), TEXT("insufficient cash rejects travel"));
            Check(GS->Campaign.Money == 50, TEXT("cash rejection does not charge"));
            GS->Campaign.Money = Money0;

            Check(!TryFastTravelDistrict(0, PC, Msg), TEXT("current district rejects travel"));

            const FVector2D Dest2 = GS->Campaign.Chapters[1].ZoneKm * DemonWorld::CmPerKm;
            Check(TryFastTravelDistrict(1, PC, Msg), TEXT("fast travel on foot succeeds"));
            const FVector PL2 = Player->GetActorLocation();
            Check(FVector2D::Distance(FVector2D(PL2.X, PL2.Y), Dest2) < 250.0f, TEXT("character teleports to district 2"));
            Check(FVector2D::Distance(FVector2D(PL2.X, PL2.Y), Start2D) > 100000.0f, TEXT("fast travel moves across the city"));
            Check(GS->Campaign.Money == Money0 - DemonWorld::FastTravelCost, TEXT("on-foot travel charges once"));

            Check(ToggleWaypointDistrict(1, Msg), TEXT("waypoint toggle clears"));
            Check(!GS->bHasWaypoint && GS->WaypointName.IsEmpty(), TEXT("waypoint cleared state"));

            const FVector Near = Player->GetActorLocation();
            if (FirstCar && !FirstCar->Driver)
            {
                FirstCar->SetActorLocation(FVector(Near.X + 300.0f, Near.Y, 60.0f), false, nullptr, ETeleportType::TeleportPhysics);
                FirstCar->EnterVehicle(Ch);
                PC->Possess(FirstCar);
            }
            Check(Cast<ADemonCar>(PC->GetPawn()) != nullptr, TEXT("entered vehicle for travel"));
            const int32 MoneyBeforeCar = GS->Campaign.Money;
            const FVector2D Dest3 = GS->Campaign.Chapters[2].ZoneKm * DemonWorld::CmPerKm;
            Check(TryFastTravelDistrict(2, PC, Msg), TEXT("fast travel in vehicle succeeds"));
            ADemonCar* Car = Cast<ADemonCar>(PC->GetPawn());
            Check(Car && FVector2D::Distance(FVector2D(Car->GetActorLocation().X, Car->GetActorLocation().Y), Dest3) < 300.0f,
                  TEXT("vehicle teleports to district 3"));
            Check(Car && Car->State.Speed == 0.0f, TEXT("arriving vehicle speed reset"));
            Check(GS->Campaign.Money == MoneyBeforeCar - DemonWorld::FastTravelCost, TEXT("vehicle travel charges once"));

            FDemonCampaign Reload;
            Reload.LoadChapters();
            bool bUsedBackup = false;
            bool bPrimaryCorrupt = false;
            const bool bReload = LoadDemonFromFile(ADemonGameState::DefaultSavePath(), Reload, &bUsedBackup, &bPrimaryCorrupt);
            Check(bReload && !bUsedBackup && !bPrimaryCorrupt, TEXT("travel save reloads cleanly"));
            Check(Reload.Money == GS->Campaign.Money, TEXT("travel cash persisted"));
            Check(Reload.UnlockedChapter == 8, TEXT("unlocked districts persisted"));
        }
        const bool bPass = Fail.IsEmpty();
        UE_LOG(LogTemp, Display,
               TEXT("DEMON TRAVEL TEST: %s checks=%d money=%d unlocked=%d vehicle=%d saved_money=%d waypoint_cleared=%d"),
               bPass ? TEXT("PASS") : TEXT("FAIL"), Checks,
               GS ? GS->Campaign.Money : -1, GS ? GS->Campaign.UnlockedChapter : -1,
               (PC && Cast<ADemonCar>(PC->GetPawn())) ? 1 : 0,
               GS ? GS->Campaign.Money : -1, GS ? (GS->bHasWaypoint ? 0 : 1) : -1);
        TravelTestPhase = 4;
        TravelTestTimer = 1.0f;
        return;
    }
    if (TravelTestPhase == 4)
    {
        TravelTestTimer -= Dt;
        if (TravelTestTimer <= 0.0f)
        {
            TravelTestPhase = 0;
            FPlatformMisc::RequestExit(false);
        }
    }
}

void ADemonGameMode::DriveSettingsTest(APawn* Player, APlayerController* PC, float Dt)
{
    if (SettingsTestPhase == 1)
    {
        SettingsTestTimer -= Dt;
        if (SettingsTestTimer > 0.0f)
        {
            return;
        }
        ADemonGameState* GS = GetGameState<ADemonGameState>();
        ADemonCharacter* Ch = Cast<ADemonCharacter>(Player);
        int32 Checks = 0;
        FString Fail;
        auto Check = [&](bool bCond, const TCHAR* Desc)
        {
            ++Checks;
            if (!bCond)
            {
                if (Fail.IsEmpty())
                {
                    Fail = Desc;
                }
                UE_LOG(LogTemp, Error, TEXT("DEMON SETTINGS TEST: check failed: %s"), Desc);
            }
        };
        Check(GS != nullptr && PC != nullptr && Player != nullptr && Ch != nullptr, TEXT("test state and player"));
        if (GS && PC && Ch)
        {
            FDemonCampaign& C = GS->Campaign;
            Check(DemonInput::ActionCount == 23, TEXT("action catalog has 23 actions"));
            Check(C.KeyBindings.Num() == DemonInput::ActionCount, TEXT("default binding count"));
            Check(DemonInput::KeyFor(C.KeyBindings, DemonInput::Forward) == EKeys::W, TEXT("default forward is W"));
            Check(DemonInput::KeyFor(C.KeyBindings, DemonInput::Fire) == EKeys::LeftMouseButton, TEXT("default fire is LMB"));
            Check(C.WindowMode == 1 && C.ResolutionIndex == 1 && !C.bVSync && C.GraphicsQuality == 3 &&
                  FMath::IsNearlyEqual(C.FieldOfView, 90.0f, 0.01f), TEXT("default display settings"));

            Check(C.MusicVolume == 1.0f && C.SfxVolume == 1.0f && !C.bToggleAim && C.bSubtitles &&
                  FMath::IsNearlyEqual(C.Brightness, 1.0f, 0.01f) && C.ColorblindMode == 0 &&
                  FMath::IsNearlyEqual(C.UIScale, 1.0f, 0.01f) && C.WeatherMode == 1,
                  TEXT("default audio/accessibility/weather settings"));
            Check(C.GamepadBindings.Num() == DemonInput::ActionCount, TEXT("default gamepad binding count"));

            // Drive the real settings adjustment path for every settings row.
            GS->MenuScreen = DemonMenu::Settings;
            GS->MenuIndex = DemonMenu::SetSensitivity; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetInvertY; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetToggleAim; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetDifficulty; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetMasterVolume; AdjustMenuValue(-1, PC);
            GS->MenuIndex = DemonMenu::SetMusicVolume; AdjustMenuValue(-1, PC);
            GS->MenuIndex = DemonMenu::SetSfxVolume; AdjustMenuValue(-1, PC);
            GS->MenuIndex = DemonMenu::SetHints; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetSubtitles; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetDisplayMode; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetResolution; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetVSync; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetQuality; AdjustMenuValue(-1, PC);
            GS->MenuIndex = DemonMenu::SetFOV; AdjustMenuValue(-1, PC);
            GS->MenuIndex = DemonMenu::SetBrightness; AdjustMenuValue(2, PC);
            GS->MenuIndex = DemonMenu::SetColorblind; AdjustMenuValue(1, PC);
            GS->MenuIndex = DemonMenu::SetUIScale; AdjustMenuValue(-1, PC);
            GS->MenuIndex = DemonMenu::SetWeather; AdjustMenuValue(1, PC);
            GS->MenuScreen = DemonMenu::None;
            GS->MenuIndex = 0;
            Check(FMath::IsNearlyEqual(C.MouseSensitivity, 1.1f, 0.01f), TEXT("sensitivity adjusted"));
            Check(C.bInvertY, TEXT("invert Y toggled"));
            Check(C.bToggleAim, TEXT("toggle aim toggled"));
            Check(C.Difficulty == 2, TEXT("difficulty cycled"));
            Check(FMath::IsNearlyEqual(C.MasterVolume, 0.9f, 0.01f) &&
                  FMath::IsNearlyEqual(C.MusicVolume, 0.9f, 0.01f) &&
                  FMath::IsNearlyEqual(C.SfxVolume, 0.9f, 0.01f), TEXT("master/music/sfx volumes adjusted"));
            Check(!C.bShowHints, TEXT("hints toggled"));
            Check(!C.bSubtitles, TEXT("subtitles toggled"));
            Check(C.WindowMode == 2, TEXT("display mode cycled to fullscreen"));
            Check(C.ResolutionIndex == 2, TEXT("resolution cycled to 1920x1080"));
            Check(C.bVSync, TEXT("vsync toggled"));
            Check(C.GraphicsQuality == 2, TEXT("graphics quality cycled to high"));
            Check(FMath::IsNearlyEqual(C.FieldOfView, 85.0f, 0.01f), TEXT("field of view adjusted"));
            Check(FMath::IsNearlyEqual(C.Brightness, 1.2f, 0.01f), TEXT("brightness adjusted"));
            Check(C.ColorblindMode == 1, TEXT("colorblind mode cycled"));
            Check(FMath::IsNearlyEqual(C.UIScale, 0.9f, 0.01f), TEXT("ui scale adjusted"));
            Check(C.WeatherMode == 0, TEXT("weather toggled to clear"));

            // Rebind conflict swaps keys; invalid keys are rejected.
            Check(TryRebindAction(PC, GS, DemonInput::Fire, EKeys::R), TEXT("rebind fire to R succeeds"));
            Check(C.KeyBindings[DemonInput::Fire] == EKeys::R, TEXT("fire binding updated"));
            Check(C.KeyBindings[DemonInput::Reload] == EKeys::LeftMouseButton, TEXT("conflicting reload swapped to LMB"));
            Check(!TryRebindAction(PC, GS, DemonInput::Aim, EKeys::Escape), TEXT("escape rejected as binding"));
            Check(C.KeyBindings[DemonInput::Aim] == EKeys::RightMouseButton, TEXT("rejected rebind leaves binding intact"));
            TSet<FKey> Unique;
            for (const FKey& K : C.KeyBindings) { Unique.Add(K); }
            Check(Unique.Num() == DemonInput::ActionCount, TEXT("bindings remain unique after swap"));
            Check(TryRebindAction(PC, GS, DemonInput::Fire, DemonInput::DefaultKey(DemonInput::Fire)),
                  TEXT("restore fire default succeeds"));
            Check(C.KeyBindings[DemonInput::Fire] == EKeys::LeftMouseButton &&
                  C.KeyBindings[DemonInput::Reload] == EKeys::R, TEXT("restore default swaps reload back"));
            Check(TryRebindAction(PC, GS, DemonInput::Fire, EKeys::G), TEXT("rebind fire to G succeeds"));
            Check(TryRebindGamepadAction(PC, GS, DemonInput::Fire, EKeys::Gamepad_FaceButton_Top),
                  TEXT("rebind gamepad fire to Y succeeds"));
            Check(C.GamepadBindings[DemonInput::Fire] == EKeys::Gamepad_FaceButton_Top &&
                  C.GamepadBindings[DemonInput::Reload] == EKeys::Gamepad_RightTrigger,
                  TEXT("gamepad conflict swap keeps bindings unique"));
            Check(!TryRebindGamepadAction(PC, GS, DemonInput::Aim, EKeys::H), TEXT("keyboard key rejected on gamepad page"));
            Check(TryRebindGamepadAction(PC, GS, DemonInput::Fire, EKeys::Gamepad_RightTrigger),
                  TEXT("restore gamepad fire default succeeds"));
            GS->bSettingsDirty = false;

            Check(GS->SaveCampaign(), TEXT("settings save writes"));
            FDemonCampaign Reload;
            Reload.LoadChapters();
            bool bUsedBackup = false;
            bool bPrimaryCorrupt = false;
            const bool bReload = LoadDemonFromFile(ADemonGameState::DefaultSavePath(), Reload, &bUsedBackup, &bPrimaryCorrupt);
            Check(bReload && !bUsedBackup && !bPrimaryCorrupt, TEXT("settings save reloads cleanly"));
            Check(FMath::IsNearlyEqual(Reload.MouseSensitivity, 1.1f, 0.01f) && Reload.bInvertY &&
                  Reload.bToggleAim && Reload.Difficulty == 2 && !Reload.bShowHints && !Reload.bSubtitles &&
                  FMath::IsNearlyEqual(Reload.MasterVolume, 0.9f, 0.01f) &&
                  FMath::IsNearlyEqual(Reload.MusicVolume, 0.9f, 0.01f) &&
                  FMath::IsNearlyEqual(Reload.SfxVolume, 0.9f, 0.01f),
                  TEXT("gameplay/audio settings persisted"));
            Check(Reload.WindowMode == 2 && Reload.ResolutionIndex == 2 && Reload.bVSync &&
                  Reload.GraphicsQuality == 2 && FMath::IsNearlyEqual(Reload.FieldOfView, 85.0f, 0.01f) &&
                  FMath::IsNearlyEqual(Reload.Brightness, 1.2f, 0.01f) && Reload.ColorblindMode == 1 &&
                  FMath::IsNearlyEqual(Reload.UIScale, 0.9f, 0.01f) && Reload.WeatherMode == 0,
                  TEXT("display/accessibility/weather settings persisted"));
            Check(Reload.KeyBindings.Num() == DemonInput::ActionCount &&
                  Reload.KeyBindings[DemonInput::Fire] == EKeys::G &&
                  Reload.KeyBindings[DemonInput::Forward] == EKeys::W,
                  TEXT("key bindings persisted"));
            Check(Reload.GamepadBindings.Num() == DemonInput::ActionCount &&
                  Reload.GamepadBindings[DemonInput::Fire] == EKeys::Gamepad_RightTrigger,
                  TEXT("gamepad bindings persisted"));

            // Phase 2 verifies the live camera picks up the configured FOV + brightness.
            C.FieldOfView = 110.0f;
            C.Brightness = 1.3f;
            C.UIScale = 1.0f;
        }
        const bool bPass = Fail.IsEmpty();
        UE_LOG(LogTemp, Display, TEXT("DEMON SETTINGS TEST: phase1 %s checks=%d fail=%s"),
               bPass ? TEXT("OK") : TEXT("FAIL"), Checks, *Fail);
        SettingsTestChecks = Checks;
        SettingsTestFail = Fail;
        SettingsTestPhase = 2;
        SettingsTestTimer = 0.7f;
        return;
    }
    if (SettingsTestPhase == 2)
    {
        SettingsTestTimer -= Dt;
        if (SettingsTestTimer > 0.0f)
        {
            return;
        }
        ADemonGameState* GS = GetGameState<ADemonGameState>();
        ADemonCharacter* Ch = Cast<ADemonCharacter>(Player);
        int32 Checks = SettingsTestChecks;
        FString Fail = SettingsTestFail;
        auto Check = [&](bool bCond, const TCHAR* Desc)
        {
            ++Checks;
            if (!bCond)
            {
                if (Fail.IsEmpty())
                {
                    Fail = Desc;
                }
                UE_LOG(LogTemp, Error, TEXT("DEMON SETTINGS TEST: check failed: %s"), Desc);
            }
        };
        Check(Ch && Ch->Camera && FMath::IsNearlyEqual(Ch->Camera->FieldOfView, 110.0f, 2.0f),
              TEXT("camera FOV follows display setting"));
        Check(Ch && Ch->Camera && Ch->Camera->PostProcessSettings.bOverride_AutoExposureBias &&
              FMath::IsNearlyEqual(Ch->Camera->PostProcessSettings.AutoExposureBias,
                                   DemonDisplay::BaseExposureBias + 0.75f, 0.15f),
              TEXT("camera brightness follows setting"));
        const bool bPass = Fail.IsEmpty();
        const FDemonCampaign* C = GS ? &GS->Campaign : nullptr;
        UE_LOG(LogTemp, Display,
               TEXT("DEMON SETTINGS TEST: %s checks=%d mode=%d res=%d vsync=%d quality=%d fov=%.0f bright=%.2f cb=%d ui=%.2f fire=%s pad=%d bindings=%d cam_fov=%.1f"),
               bPass ? TEXT("PASS") : TEXT("FAIL"), Checks,
               C ? C->WindowMode : -1, C ? C->ResolutionIndex : -1, C && C->bVSync ? 1 : 0,
               C ? C->GraphicsQuality : -1, C ? C->FieldOfView : 0.0f,
               C ? C->Brightness : 0.0f, C ? C->ColorblindMode : -1, C ? C->UIScale : 0.0f,
               C ? *DemonInput::KeyLabel(C->KeyBindings[DemonInput::Fire]) : TEXT("-"),
               C ? C->GamepadBindings.Num() : 0,
               C ? C->KeyBindings.Num() : 0, (Ch && Ch->Camera) ? Ch->Camera->FieldOfView : 0.0f);
        SettingsTestPhase = 3;
        SettingsTestTimer = 1.0f;
        return;
    }
    if (SettingsTestPhase == 3)
    {
        SettingsTestTimer -= Dt;
        if (SettingsTestTimer <= 0.0f)
        {
            SettingsTestPhase = 0;
            FPlatformMisc::RequestExit(false);
        }
    }
}

void ADemonGameMode::DriveTitleTest(APawn* Player, APlayerController* PC, float Dt)
{
    if (TitleTestPhase == 1)
    {
        TitleTestTimer -= Dt;
        if (TitleTestTimer > 0.0f)
        {
            return;
        }
        ADemonGameState* GS = GetGameState<ADemonGameState>();
        ADemonCharacter* Ch = Cast<ADemonCharacter>(Player);
        int32 Checks = 0;
        FString Fail;
        auto Check = [&](bool bCond, const TCHAR* Desc)
        {
            ++Checks;
            if (!bCond)
            {
                if (Fail.IsEmpty())
                {
                    Fail = Desc;
                }
                UE_LOG(LogTemp, Error, TEXT("DEMON TITLE TEST: check failed: %s"), Desc);
            }
        };
        Check(GS != nullptr && PC != nullptr && Player != nullptr && Ch != nullptr, TEXT("test state and player"));
        if (GS && PC && Player && Ch)
        {
            // Seed slot 2 with progress, then verify title load restores it.
            GS->ActiveSaveSlot = 2;
            GS->Campaign.Money = 1234;
            GS->Campaign.UnlockedChapter = 2;
            GS->Campaign.CurrentChapter = 2;
            GS->Campaign.CompletedMissions = {TEXT("1.1"), TEXT("1.2"), TEXT("1.3"), TEXT("1.4")};
            Check(GS->SaveCampaign(), TEXT("slot 2 save writes"));
            Check(SaveSlotExists(2), TEXT("slot 2 reported present"));
            Check(DescribeSaveSlot(2).Contains(TEXT("$1234")), TEXT("slot 2 summary reports money"));
            OpenTitleMenu(PC);
            Check(GS->MenuScreen == DemonMenu::Title, TEXT("title menu opens"));
            Check(UGameplayStatics::IsGamePaused(this), TEXT("title pauses world"));
            GS->MenuIndex = 2;
            ActivateMenuItem(PC);
            Check(GS->MenuScreen == DemonMenu::SaveSlots, TEXT("title opens save slots"));
            GS->MenuIndex = 3;
            ActivateMenuItem(PC);
            Check(GS->MenuScreen == DemonMenu::Title, TEXT("save slots back returns to title"));
            LoadSlotAndStart(2, Player, PC);
            Check(GS->MenuScreen == DemonMenu::None && !UGameplayStatics::IsGamePaused(this), TEXT("loading slot closes title"));
            Check(GS->Campaign.Money == 1234 && GS->Campaign.CurrentChapter == 2, TEXT("slot 2 progress loaded"));
            Check(GS->Campaign.CompletedMissions.Num() == 4, TEXT("slot 2 missions loaded"));

            // New Game wipes the selected slot and resets campaign defaults.
            StartNewGameInSlot(3, Player, PC);
            Check(GS->ActiveSaveSlot == 3, TEXT("new game selects slot 3"));
            Check(GS->Campaign.Money == 0 && GS->Campaign.CompletedMissions.Num() == 0 &&
                  GS->Campaign.CurrentChapter == 1 && GS->Campaign.UnlockedChapter == 1, TEXT("new game resets campaign"));
            Check(GS->Campaign.OwnedWeaponMask == 1 && GS->Campaign.KeyBindings.Num() == DemonInput::ActionCount,
                  TEXT("new game resets loadout and bindings"));
            Check(SaveSlotExists(3), TEXT("new game writes fresh slot 3"));
            GS->Campaign.Money = 555;
            Check(GS->SaveCampaign(), TEXT("slot 3 save writes"));
            Check(DescribeSaveSlot(3).Contains(TEXT("$555")), TEXT("slot 3 summary updated"));
            GS->Campaign.Money = 1;
            LoadSlotAndStart(3, Player, PC);
            Check(GS->Campaign.Money == 555, TEXT("slot 3 progress reloads"));
            Check(GS->MenuScreen == DemonMenu::None, TEXT("slot load unpauses gameplay"));
        }
        const bool bPass = Fail.IsEmpty();
        UE_LOG(LogTemp, Display, TEXT("DEMON TITLE TEST: %s checks=%d slot=%d money=%d fail=%s"),
               bPass ? TEXT("PASS") : TEXT("FAIL"), Checks, GS ? GS->ActiveSaveSlot : -1,
               GS ? GS->Campaign.Money : -1, *Fail);
        TitleTestPhase = 2;
        TitleTestTimer = 1.0f;
        return;
    }
    if (TitleTestPhase == 2)
    {
        TitleTestTimer -= Dt;
        if (TitleTestTimer <= 0.0f)
        {
            TitleTestPhase = 0;
            FPlatformMisc::RequestExit(false);
        }
    }
}

void ADemonGameMode::ApplyDisplaySettings(const FDemonCampaign& Campaign, bool bWindowChanged)
{
    // Headless/automation runs must never resize windows or rewrite user config.
    if (FParse::Param(FCommandLine::Get(), TEXT("nullrhi")) ||
        FParse::Param(FCommandLine::Get(), TEXT("unattended")) ||
        !GEngine)
    {
        return;
    }
    UGameUserSettings* US = GEngine->GetGameUserSettings();
    if (!US)
    {
        return;
    }
    const FIntPoint Res = DemonDisplay::ResolutionAt(Campaign.ResolutionIndex);
    const int32 Quality = FMath::Clamp(Campaign.GraphicsQuality, 0, DemonDisplay::QualityCount - 1);
    if (bWindowChanged)
    {
        EWindowMode::Type EngineMode = EWindowMode::Windowed;
        if (Campaign.WindowMode == 1)
        {
            EngineMode = EWindowMode::WindowedFullscreen;
        }
        else if (Campaign.WindowMode >= 2)
        {
            EngineMode = EWindowMode::Fullscreen;
        }
        US->SetFullscreenMode(EngineMode);
        US->SetScreenResolution(Res);
        US->SetVSyncEnabled(Campaign.bVSync);
        US->SetOverallScalabilityLevel(Quality);
        US->ApplySettings(false);
    }
    else
    {
        US->SetVSyncEnabled(Campaign.bVSync);
        US->SetOverallScalabilityLevel(Quality);
        US->ApplyNonResolutionSettings();
        US->SaveSettings();
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON DISPLAY: mode=%d res=%dx%d vsync=%d quality=%d fov=%.0f"),
           Campaign.WindowMode, Res.X, Res.Y, Campaign.bVSync ? 1 : 0, Quality, Campaign.FieldOfView);
}

void ADemonGameMode::ApplyAudioSettings(const FDemonCampaign& Campaign)
{
    DemonAudio::ApplyVolumes(Campaign.MasterVolume, Campaign.MusicVolume, Campaign.SfxVolume);
    if (AmbienceAudio)
    {
        AmbienceAudio->SetVolumeMultiplier(0.26f * DemonAudio::GetMusicVolume());
    }
}

void ADemonGameMode::ApplyWeatherSettings(const FDemonCampaign& Campaign)
{
    if (WeatherActor)
    {
        WeatherActor->ApplyWeatherMode(Campaign.WeatherMode);
    }
    if (RainAudio)
    {
        RainAudio->SetVolumeMultiplier((Campaign.WeatherMode == 1 ? 0.34f : 0.0f) * DemonAudio::GetSfxVolume());
    }
}

void ADemonGameMode::SaveSettingsIfDirty(APlayerController* PC, ADemonGameState* GS)
{
    if (!GS || !GS->bSettingsDirty)
    {
        return;
    }
    if (ADemonCharacter* SaveChar = GetShopCharacter(PC))
    {
        SyncProgression(SaveChar, GS);
    }
    GS->SaveCampaign();
    GS->bSettingsDirty = false;
}

void ADemonGameMode::PrimeMenuKeyStates(APlayerController* PC)
{
    TArray<FKey> AllKeys;
    EKeys::GetAllKeys(AllKeys);
    for (const FKey& Key : AllKeys)
    {
        PrevMenuKeys.FindOrAdd(Key, false) = PC && PC->IsInputKeyDown(Key);
    }
}

bool ADemonGameMode::TryRebindAction(APlayerController* PC, ADemonGameState* GS, int32 Action, const FKey& NewKey)
{
    if (!GS || Action < 0 || Action >= DemonInput::ActionCount)
    {
        return false;
    }
    int32 SwappedWith = INDEX_NONE;
    if (!DemonInput::RebindAction(GS->Campaign.KeyBindings, Action, NewKey, SwappedWith))
    {
        return false;
    }
    GS->bRebinding = false;
    GS->RebindAction = -1;
    GS->bSettingsDirty = true;
    const float NowReal = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0f;
    FString Msg = FString::Printf(TEXT("%s = %s"), DemonInput::ActionName(Action), *DemonInput::KeyLabel(NewKey));
    if (SwappedWith != INDEX_NONE)
    {
        Msg += FString::Printf(TEXT("  (SWAPPED WITH %s)"), DemonInput::ActionName(SwappedWith));
    }
    GS->ShowMenuNotice(Msg, NowReal, 2.5f);
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.2f);
    UE_LOG(LogTemp, Display, TEXT("DEMON CONTROLS: rebound action=%d name=%s key=%s swapped=%d"),
           Action, DemonInput::ActionName(Action), *DemonInput::KeyLabel(NewKey), SwappedWith);
    return true;
}

bool ADemonGameMode::TryRebindGamepadAction(APlayerController* PC, ADemonGameState* GS, int32 Action, const FKey& NewKey)
{
    if (!GS || Action < 0 || Action >= DemonInput::ActionCount)
    {
        return false;
    }
    int32 SwappedWith = INDEX_NONE;
    if (!DemonInput::RebindGamepadAction(GS->Campaign.GamepadBindings, Action, NewKey, SwappedWith))
    {
        return false;
    }
    GS->bRebinding = false;
    GS->RebindAction = -1;
    GS->bSettingsDirty = true;
    const float NowReal = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0f;
    FString Msg = FString::Printf(TEXT("%s = %s"), DemonInput::ActionName(Action), *DemonInput::KeyLabel(NewKey));
    if (SwappedWith != INDEX_NONE)
    {
        Msg += FString::Printf(TEXT("  (SWAPPED WITH %s)"), DemonInput::ActionName(SwappedWith));
    }
    GS->ShowMenuNotice(Msg, NowReal, 2.5f);
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.2f);
    UE_LOG(LogTemp, Display, TEXT("DEMON CONTROLS: gamepad rebound action=%d name=%s key=%s swapped=%d"),
           Action, DemonInput::ActionName(Action), *DemonInput::KeyLabel(NewKey), SwappedWith);
    return true;
}

void ADemonGameMode::HandleRebindInput(APlayerController* PC, ADemonGameState* GS)
{
    if (!PC || !GS || !GS->bRebinding)
    {
        return;
    }
    const bool bGamepadPage = GS->ControlsPage == 1;
    const FKey CancelPad = EKeys::Gamepad_Special_Left;
    TArray<FKey> AllKeys;
    EKeys::GetAllKeys(AllKeys);
    FKey Captured;
    bool bCaptured = false;
    for (const FKey& Key : AllKeys)
    {
        const bool bCancel = Key == EKeys::Escape || (bGamepadPage && Key == CancelPad);
        const bool bAllowed = bGamepadPage ? DemonInput::IsBindableGamepadKey(Key) : DemonInput::IsBindableKey(Key);
        if (!bCancel && !bAllowed)
        {
            continue;
        }
        const bool bNow = PC->IsInputKeyDown(Key);
        bool& Prev = PrevMenuKeys.FindOrAdd(Key, false);
        const bool bJust = bNow && !Prev;
        Prev = bNow;
        if (bJust && !bCaptured)
        {
            Captured = Key;
            bCaptured = true;
        }
    }
    if (!bCaptured)
    {
        return;
    }
    const float NowReal = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0f;
    if (Captured == EKeys::Escape || (bGamepadPage && Captured == CancelPad))
    {
        GS->bRebinding = false;
        GS->RebindAction = -1;
        GS->ShowMenuNotice(TEXT("REBIND CANCELLED"), NowReal);
        DemonAudio::Play(this, TEXT("SW_Interact"), 0.45f, 0.8f);
        UE_LOG(LogTemp, Display, TEXT("DEMON CONTROLS: rebind cancelled"));
        return;
    }
    const int32 Action = GS->RebindAction;
    const bool bOk = bGamepadPage ? TryRebindGamepadAction(PC, GS, Action, Captured)
                                  : TryRebindAction(PC, GS, Action, Captured);
    if (!bOk)
    {
        GS->ShowMenuNotice(TEXT("KEY NOT SUPPORTED"), NowReal);
        DemonAudio::Play(this, TEXT("SW_Interact"), 0.45f, 0.6f);
        UE_LOG(LogTemp, Warning, TEXT("DEMON CONTROLS: key rejected action=%d page=%d key=%s"),
               Action, GS->ControlsPage, *DemonInput::KeyLabel(Captured));
    }
}

void ADemonGameMode::OpenPauseMenu(APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC || GS->MenuScreen != DemonMenu::None)
    {
        return;
    }
    GS->MenuScreen = DemonMenu::Pause;
    GS->bSlateMenuActive = SDemonMenuWidget::IsSlateScreen(GS->MenuScreen);
    GS->MenuIndex = 0;
    GS->MenuParent = DemonMenu::Pause;
    GS->MenuNotice.Reset();
    GS->MenuNoticeUntil = 0.0f;
    GS->bSettingsDirty = false;
    GS->bRebinding = false;
    GS->RebindAction = -1;
    const bool bPaused = UGameplayStatics::SetGamePaused(this, true);
    PC->bShowMouseCursor = true;
    FInputModeGameAndUI InputMode;
    InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    InputMode.SetHideCursorDuringCapture(false);
    PC->SetInputMode(InputMode);
    LastMenuMouseX = -1.0f;
    LastMenuMouseY = -1.0f;
    UE_LOG(LogTemp, Display, TEXT("DEMON MENU: opened screen=pause paused=%d"), bPaused ? 1 : 0);
}

void ADemonGameMode::ClosePauseMenu(APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS)
    {
        return;
    }
    SaveSettingsIfDirty(PC, GS);
    GS->MenuScreen = DemonMenu::None;
    GS->bSlateMenuActive = false;
    GS->MenuIndex = 0;
    GS->bRebinding = false;
    GS->RebindAction = -1;
    UGameplayStatics::SetGamePaused(this, false);
    if (PC)
    {
        PC->bShowMouseCursor = false;
        FInputModeGameOnly InputMode;
        PC->SetInputMode(InputMode);
    }
    LastMenuMouseX = -1.0f;
    LastMenuMouseY = -1.0f;
    UE_LOG(LogTemp, Display, TEXT("DEMON MENU: closed paused=%d"),
           UGameplayStatics::IsGamePaused(this) ? 1 : 0);
}

void ADemonGameMode::SetMenuScreen(APlayerController* PC, int32 Screen)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC)
    {
        return;
    }
    GS->MenuScreen = Screen;
    GS->bSlateMenuActive = SDemonMenuWidget::IsSlateScreen(Screen);
    GS->MenuIndex = 0;
    GS->bRebinding = false;
    GS->RebindAction = -1;
    PC->bShowMouseCursor = true;
    FInputModeGameAndUI InputMode;
    InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    InputMode.SetHideCursorDuringCapture(false);
    PC->SetInputMode(InputMode);
    LastMenuMouseX = -1.0f;
    LastMenuMouseY = -1.0f;
    const TCHAR* ScreenName = Screen == DemonMenu::Settings ? TEXT("settings")
                               : (Screen == DemonMenu::Controls ? TEXT("controls")
                               : (Screen == DemonMenu::Shop ? TEXT("shop")
                               : (Screen == DemonMenu::SideJobs ? TEXT("sidejobs")
                               : (Screen == DemonMenu::Map ? TEXT("map")
                               : (Screen == DemonMenu::Title ? TEXT("title")
                               : (Screen == DemonMenu::SaveSlots ? TEXT("saveslots") : TEXT("pause")))))));
    UE_LOG(LogTemp, Display, TEXT("DEMON MENU: screen=%s"), ScreenName);
}

void ADemonGameMode::AdjustMenuValue(int32 Direction, APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || GS->MenuScreen != DemonMenu::Settings || Direction == 0)
    {
        return;
    }
    FDemonCampaign& C = GS->Campaign;
    bool bChanged = true;
    bool bWindowChanged = false;
    bool bDisplayChanged = false;
    bool bAudioChanged = false;
    auto AdjustUnit = [Direction](float Value)
    {
        return FMath::Clamp((float)FMath::RoundToInt((Value + Direction * 0.1f) * 10.0f) / 10.0f, 0.0f, 1.0f);
    };
    switch (GS->MenuIndex)
    {
    case DemonMenu::SetSensitivity:
        C.MouseSensitivity = FMath::Clamp((float)FMath::RoundToInt((C.MouseSensitivity + Direction * 0.1f) * 10.0f) / 10.0f,
                                          0.4f, 2.0f);
        break;
    case DemonMenu::SetInvertY:
        C.bInvertY = !C.bInvertY;
        break;
    case DemonMenu::SetToggleAim:
        C.bToggleAim = !C.bToggleAim;
        break;
    case DemonMenu::SetDifficulty:
        C.Difficulty = (C.Difficulty + (Direction > 0 ? 1 : 2)) % 3;
        break;
    case DemonMenu::SetMasterVolume:
        C.MasterVolume = AdjustUnit(C.MasterVolume);
        bAudioChanged = true;
        break;
    case DemonMenu::SetMusicVolume:
        C.MusicVolume = AdjustUnit(C.MusicVolume);
        bAudioChanged = true;
        break;
    case DemonMenu::SetSfxVolume:
        C.SfxVolume = AdjustUnit(C.SfxVolume);
        bAudioChanged = true;
        break;
    case DemonMenu::SetHints:
        C.bShowHints = !C.bShowHints;
        break;
    case DemonMenu::SetSubtitles:
        C.bSubtitles = !C.bSubtitles;
        break;
    case DemonMenu::SetDisplayMode:
        C.WindowMode = (C.WindowMode + (Direction > 0 ? 1 : DemonDisplay::WindowModeCount - 1)) % DemonDisplay::WindowModeCount;
        bWindowChanged = true;
        bDisplayChanged = true;
        break;
    case DemonMenu::SetResolution:
        C.ResolutionIndex = (C.ResolutionIndex + Direction + DemonDisplay::ResolutionCount) % DemonDisplay::ResolutionCount;
        bWindowChanged = true;
        bDisplayChanged = true;
        break;
    case DemonMenu::SetVSync:
        C.bVSync = !C.bVSync;
        bDisplayChanged = true;
        break;
    case DemonMenu::SetQuality:
        C.GraphicsQuality = (C.GraphicsQuality + Direction + DemonDisplay::QualityCount) % DemonDisplay::QualityCount;
        bDisplayChanged = true;
        break;
    case DemonMenu::SetFOV:
        C.FieldOfView = FMath::Clamp(C.FieldOfView + Direction * 5.0f, DemonDisplay::MinFOV, DemonDisplay::MaxFOV);
        break;
    case DemonMenu::SetBrightness:
        C.Brightness = FMath::Clamp((float)FMath::RoundToInt((C.Brightness + Direction * 0.1f) * 10.0f) / 10.0f, 0.6f, 1.4f);
        break;
    case DemonMenu::SetColorblind:
        C.ColorblindMode = (C.ColorblindMode + Direction + DemonAccessibility::ColorblindModeCount) %
                           DemonAccessibility::ColorblindModeCount;
        break;
    case DemonMenu::SetUIScale:
        C.UIScale = FMath::Clamp((float)FMath::RoundToInt((C.UIScale + Direction * 0.1f) * 10.0f) / 10.0f, 0.8f, 1.3f);
        break;
    case DemonMenu::SetWeather:
        C.WeatherMode = (C.WeatherMode + 1) % 2;
        ApplyWeatherSettings(C);
        break;
    default:
        bChanged = false;
        break;
    }
    if (!bChanged)
    {
        return;
    }
    if (bAudioChanged)
    {
        ApplyAudioSettings(C);
    }
    if (bDisplayChanged)
    {
        ApplyDisplaySettings(C, bWindowChanged);
    }
    GS->bSettingsDirty = true;
    DemonAudio::Play(this, TEXT("SW_Interact"), 0.45f, 1.1f);
    UE_LOG(LogTemp, Display,
           TEXT("DEMON SETTINGS: sens=%.2f invert=%d toggleaim=%d difficulty=%d vol=%.2f/%.2f/%.2f hints=%d subs=%d mode=%d res=%d vsync=%d quality=%d fov=%.0f bright=%.2f cb=%d ui=%.2f"),
           C.MouseSensitivity, C.bInvertY ? 1 : 0, C.bToggleAim ? 1 : 0, C.Difficulty,
           C.MasterVolume, C.MusicVolume, C.SfxVolume, C.bShowHints ? 1 : 0, C.bSubtitles ? 1 : 0,
           C.WindowMode, C.ResolutionIndex, C.bVSync ? 1 : 0, C.GraphicsQuality, C.FieldOfView,
           C.Brightness, C.ColorblindMode, C.UIScale);
    UE_LOG(LogTemp, Display, TEXT("DEMON SETTINGS: weather=%d"), C.WeatherMode);
}

bool ADemonGameMode::SaveSlotExists(int32 Slot) const
{
    const FString Path = ADemonGameState::SavePathForSlot(Slot);
    IFileManager& FM = IFileManager::Get();
    return FM.FileExists(*Path) || FM.FileExists(*DemonSaveBackupPath(Path));
}

FString ADemonGameMode::DescribeSaveSlot(int32 Slot) const
{
    FDemonCampaign Tmp;
    Tmp.LoadChapters();
    if (LoadDemonFromFile(ADemonGameState::SavePathForSlot(Slot), Tmp))
    {
        return FString::Printf(TEXT("CH.%d  $%d  %d/%d MISSIONS"), Tmp.CurrentChapter, Tmp.Money,
                               Tmp.CompletedMissions.Num(), Tmp.TotalMissions());
    }
    return TEXT("EMPTY");
}

void ADemonGameMode::OpenTitleMenu(APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC)
    {
        return;
    }
    GS->RefreshSaveSlotSummaries();
    OpenPauseMenu(PC);
    SetMenuScreen(PC, DemonMenu::Title);
    GS->MenuParent = DemonMenu::Title;
    GS->MenuIndex = 0;
    UE_LOG(LogTemp, Display, TEXT("DEMON TITLE: opened slot=%d continue=%d"),
           GS->ActiveSaveSlot, SaveSlotExists(GS->ActiveSaveSlot) ? 1 : 0);
}

void ADemonGameMode::OpenSaveSlots(APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC)
    {
        return;
    }
    GS->RefreshSaveSlotSummaries();
    SetMenuScreen(PC, DemonMenu::SaveSlots);
    GS->MenuParent = DemonMenu::Title;
    GS->MenuIndex = 0;
    UE_LOG(LogTemp, Display, TEXT("DEMON TITLE: save slots screen"));
}

void ADemonGameMode::LoadSlotAndStart(int32 Slot, APawn* Player, APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC)
    {
        return;
    }
    GS->ActiveSaveSlot = FMath::Clamp(Slot, 1, 3);
    FDemonCampaign Loaded;
    Loaded.LoadChapters();
    bool bUsedBackup = false;
    bool bPrimaryCorrupt = false;
    const FString Path = GS->CurrentSavePath();
    const bool bOk = LoadDemonFromFile(Path, Loaded, &bUsedBackup, &bPrimaryCorrupt);
    if (bOk)
    {
        GS->Campaign = Loaded;
        UE_LOG(LogTemp, Display, TEXT("DEMON TITLE: loaded slot=%d money=%d completed=%d backup=%d"),
               GS->ActiveSaveSlot, GS->Campaign.Money, GS->Campaign.CompletedMissions.Num(), bUsedBackup ? 1 : 0);
    }
    else
    {
        ResetDemonCampaignToDefaults(GS->Campaign);
        GS->SaveCampaign();
        UE_LOG(LogTemp, Display, TEXT("DEMON TITLE: slot=%d empty/corrupt - started fresh campaign"), GS->ActiveSaveSlot);
    }
    GS->bHasWaypoint = false;
    GS->WaypointWorld = FVector2D(0.0f, 0.0f);
    GS->WaypointName.Reset();
    GS->bSettingsDirty = false;
    GS->bRebinding = false;
    GS->RebindAction = -1;
    ApplyAudioSettings(GS->Campaign);
    ApplyWeatherSettings(GS->Campaign);
    ApplyDisplaySettings(GS->Campaign, true);
    bPlayerProgressionApplied = false;
    ApplyPlayerProgressionIfNeeded(Player, GS);
    ClosePauseMenu(PC);
}

void ADemonGameMode::StartNewGameInSlot(int32 Slot, APawn* Player, APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC)
    {
        return;
    }
    GS->ActiveSaveSlot = FMath::Clamp(Slot, 1, 3);
    IFileManager& FM = IFileManager::Get();
    const FString Path = GS->CurrentSavePath();
    FM.Delete(*Path, false, true, true);
    FM.Delete(*DemonSaveBackupPath(Path), false, true, true);
    FM.Delete(*(Path + TEXT(".tmp")), false, true, true);
    ResetDemonCampaignToDefaults(GS->Campaign);
    GS->bHasWaypoint = false;
    GS->WaypointWorld = FVector2D(0.0f, 0.0f);
    GS->WaypointName.Reset();
    GS->bSettingsDirty = false;
    GS->bRebinding = false;
    GS->RebindAction = -1;
    ApplyAudioSettings(GS->Campaign);
    ApplyWeatherSettings(GS->Campaign);
    ApplyDisplaySettings(GS->Campaign, true);
    GS->SaveCampaign();
    bPlayerProgressionApplied = false;
    ApplyPlayerProgressionIfNeeded(Player, GS);
    ClosePauseMenu(PC);
    UE_LOG(LogTemp, Display, TEXT("DEMON TITLE: new game slot=%d"), GS->ActiveSaveSlot);
}

void ADemonGameMode::SlateActivateMenuItem()
{
    UWorld* World = GetWorld();
    APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC || !GS->bSlateMenuActive)
    {
        return;
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON MENU: slate activate screen=%d index=%d"),
           GS->MenuScreen, GS->MenuIndex);
    ActivateMenuItem(PC);
}

void ADemonGameMode::ActivateMenuItem(APlayerController* PC)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC)
    {
        return;
    }
    const float NowReal = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0f;
    if (GS->MenuScreen == DemonMenu::Pause)
    {
        switch (GS->MenuIndex)
        {
        case 0:
            ClosePauseMenu(PC);
            break;
        case 1:
            SetMenuScreen(PC, DemonMenu::Map);
            GS->MenuIndex = FMath::Clamp(GS->Campaign.CurrentChapter - 1, 0, DemonMenu::MapDistrictCount - 1);
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.15f);
            break;
        case 2:
            SetMenuScreen(PC, DemonMenu::Settings);
            GS->MenuParent = DemonMenu::Pause;
            break;
        case 3:
            SetMenuScreen(PC, DemonMenu::Controls);
            GS->MenuParent = DemonMenu::Pause;
            break;
        case 4:
            SetMenuScreen(PC, DemonMenu::Shop);
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.15f);
            break;
        case 5:
            SetMenuScreen(PC, DemonMenu::SideJobs);
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.1f);
            break;
        case 6:
            SetMenuScreen(PC, DemonMenu::Missions);
            GS->MenuIndex = 0;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.1f);
            break;
        case 7:
            SetMenuScreen(PC, DemonMenu::Properties);
            GS->MenuIndex = 0;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.1f);
            break;
        case 8:
            {
                if (ADemonCharacter* SaveChar = GetShopCharacter(PC))
                {
                    SyncProgression(SaveChar, GS);
                }
                const bool bSaved = GS->SaveCampaign();
                GS->ShowMenuNotice(bSaved ? TEXT("GAME SAVED") : TEXT("SAVE FAILED"), NowReal);
                UE_LOG(LogTemp, Display, TEXT("DEMON MENU: save requested ok=%d"), bSaved ? 1 : 0);
                DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.2f);
            }
            break;
        case 9:
            {
                // Production hardening: persist free-roam progress before exit and
                // refuse to quit if the save cannot be written, so quitting never
                // silently destroys progress.
                if (ADemonCharacter* SaveChar = GetShopCharacter(PC))
                {
                    SyncProgression(SaveChar, GS);
                }
                const bool bSaved = GS->SaveCampaign();
                if (!bSaved)
                {
                    GS->ShowMenuNotice(TEXT("SAVE FAILED - QUIT CANCELLED"), NowReal);
                    UE_LOG(LogTemp, Warning, TEXT("DEMON MENU: quit cancelled because save failed"));
                    DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 0.6f);
                    break;
                }
                UE_LOG(LogTemp, Display, TEXT("DEMON MENU: quit requested saved=1"));
                GS->bSettingsDirty = false;
                ClosePauseMenu(PC);
                FPlatformMisc::RequestExit(false);
            }
            break;
        default:
            break;
        }
    }
    else if (GS->MenuScreen == DemonMenu::Shop)
    {
        if (GS->MenuIndex >= DemonShop::Back)
        {
            SetMenuScreen(PC, DemonMenu::Pause);
            GS->MenuIndex = 4;
        }
        else
        {
            AttemptShopPurchase(GS->MenuIndex, PC);
        }
    }
    else if (GS->MenuScreen == DemonMenu::SideJobs)
    {
        if (GS->MenuIndex >= DemonMenu::SideJobsItemCount - 1)
        {
            SetMenuScreen(PC, DemonMenu::Pause);
            GS->MenuIndex = 5;
        }
        else
        {
            const int32 Kind = DemonSideJob::KindForItem(GS->MenuIndex);
            ClosePauseMenu(PC);
            if (!StartSideJob(Kind, PC))
            {
                GS->ShowBanner(TEXT("SIDE JOB UNAVAILABLE"), 1, 2.0f);
                UE_LOG(LogTemp, Warning, TEXT("DEMON SIDEJOB: failed to start kind=%d"), Kind);
            }
        }
    }
    else if (GS->MenuScreen == DemonMenu::Map)
    {
        FString Msg;
        ToggleWaypointDistrict(GS->MenuIndex, Msg);
        GS->ShowMenuNotice(Msg, NowReal);
        DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.15f);
    }
    else if (GS->MenuScreen == DemonMenu::Settings)
    {
        if (GS->MenuIndex >= DemonMenu::SetBack)
        {
            SaveSettingsIfDirty(PC, GS);
            const int32 Parent = GS->MenuParent;
            SetMenuScreen(PC, Parent);
            GS->MenuIndex = Parent == DemonMenu::Title ? 3 : 2;
        }
        else
        {
            AdjustMenuValue(1, PC);
        }
    }
    else if (GS->MenuScreen == DemonMenu::Controls)
    {
        if (GS->MenuIndex < DemonInput::ActionCount)
        {
            GS->bRebinding = true;
            GS->RebindAction = GS->MenuIndex;
            GS->MenuNotice.Reset();
            GS->MenuNoticeUntil = 0.0f;
            PrimeMenuKeyStates(PC);
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.45f, 1.15f);
            UE_LOG(LogTemp, Display, TEXT("DEMON CONTROLS: rebind prompt action=%d name=%s page=%d"),
                   GS->MenuIndex, DemonInput::ActionName(GS->MenuIndex), GS->ControlsPage);
        }
        else if (GS->MenuIndex == DemonMenu::CtrlLayout)
        {
            GS->ControlsPage = GS->ControlsPage == 0 ? 1 : 0;
            GS->ShowMenuNotice(GS->ControlsPage == 0 ? TEXT("BINDING PAGE: KEYBOARD / MOUSE")
                                                     : TEXT("BINDING PAGE: GAMEPAD"), NowReal);
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.15f);
            UE_LOG(LogTemp, Display, TEXT("DEMON CONTROLS: page=%d"), GS->ControlsPage);
        }
        else if (GS->MenuIndex == DemonMenu::CtrlResetDefaults)
        {
            if (GS->ControlsPage == 0)
            {
                DemonInput::ResetBindings(GS->Campaign.KeyBindings);
                GS->ShowMenuNotice(TEXT("KEYBOARD CONTROLS RESET"), NowReal);
            }
            else
            {
                DemonInput::ResetGamepadBindings(GS->Campaign.GamepadBindings);
                GS->ShowMenuNotice(TEXT("GAMEPAD CONTROLS RESET"), NowReal);
            }
            GS->bSettingsDirty = true;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 1.2f);
            UE_LOG(LogTemp, Display, TEXT("DEMON CONTROLS: reset page=%d to defaults"), GS->ControlsPage);
        }
        else
        {
            SaveSettingsIfDirty(PC, GS);
            const int32 Parent = GS->MenuParent;
            SetMenuScreen(PC, Parent);
            GS->MenuIndex = Parent == DemonMenu::Title ? 4 : 3;
        }
    }
    else if (GS->MenuScreen == DemonMenu::Title)
    {
        switch (GS->MenuIndex)
        {
        case 0: // Continue (or start fresh when the slot is empty)
            if (SaveSlotExists(GS->ActiveSaveSlot))
            {
                LoadSlotAndStart(GS->ActiveSaveSlot, PC->GetPawn(), PC);
            }
            else
            {
                StartNewGameInSlot(GS->ActiveSaveSlot, PC->GetPawn(), PC);
            }
            break;
        case 1:
            StartNewGameInSlot(GS->ActiveSaveSlot, PC->GetPawn(), PC);
            break;
        case 2:
            OpenSaveSlots(PC);
            break;
        case 3:
            SetMenuScreen(PC, DemonMenu::Settings);
            GS->MenuParent = DemonMenu::Title;
            break;
        case 4:
            SetMenuScreen(PC, DemonMenu::Controls);
            GS->MenuParent = DemonMenu::Title;
            GS->ControlsPage = 0;
            break;
        case 5:
            GS->bSettingsDirty = false;
            FPlatformMisc::RequestExit(false);
            break;
        default:
            break;
        }
    }
    else if (GS->MenuScreen == DemonMenu::SaveSlots)
    {
        if (GS->MenuIndex >= 3)
        {
            SetMenuScreen(PC, DemonMenu::Title);
            GS->MenuIndex = 2;
        }
        else
        {
            LoadSlotAndStart(GS->MenuIndex + 1, PC->GetPawn(), PC);
        }
    }
}

bool ADemonGameMode::MenuKeyJustPressed(APlayerController* PC, const FKey& Key)
{
    const bool bNow = PC && Key.IsValid() && PC->IsInputKeyDown(Key);
    bool& Prev = PrevMenuKeys.FindOrAdd(Key, false);
    const bool bJust = bNow && !Prev;
    Prev = bNow;
    return bJust;
}

bool ADemonGameMode::ActionKeyJustPressed(APlayerController* PC, const FKey& Key)
{
    const bool bNow = PC && Key.IsValid() && PC->IsInputKeyDown(Key);
    bool& Prev = PrevActionKeys.FindOrAdd(Key, false);
    const bool bJust = bNow && !Prev;
    Prev = bNow;
    return bJust;
}

void ADemonGameMode::HandleMenuInput(APlayerController* PC, float Dt)
{
    ADemonGameState* GS = GetGameState<ADemonGameState>();
    if (!GS || !PC)
    {
        return;
    }
    if (GS->bRebinding)
    {
        HandleRebindInput(PC, GS);
        return;
    }
    const FDemonCampaign& C = GS->Campaign;
    // Gameplay hotkeys use their own edge store so rebinding a hotkey onto a
    // menu navigation key (e.g. W) never consumes the menu key press.
    const bool bKeyP = ActionKeyJustPressed(PC, DemonActionKey(&C, DemonInput::Pause));
    const bool bKeyEsc = MenuKeyJustPressed(PC, EKeys::Escape);
    const bool bKeyB = ActionKeyJustPressed(PC, DemonActionKey(&C, DemonInput::Shop));
    const bool bKeyJ = ActionKeyJustPressed(PC, DemonActionKey(&C, DemonInput::SideJobs));
    const bool bKeyM = ActionKeyJustPressed(PC, DemonActionKey(&C, DemonInput::CityMap));
    const bool bPadShop = ActionKeyJustPressed(PC, DemonGamepadKey(&C, DemonInput::Shop));
    const bool bPadJobs = ActionKeyJustPressed(PC, DemonGamepadKey(&C, DemonInput::SideJobs));
    const bool bPadMap = ActionKeyJustPressed(PC, DemonGamepadKey(&C, DemonInput::CityMap));
    const bool bKeyT = MenuKeyJustPressed(PC, EKeys::T);
    const bool bKeyW = MenuKeyJustPressed(PC, EKeys::W);
    const bool bKeyUp = MenuKeyJustPressed(PC, EKeys::Up);
    const bool bKeyS = MenuKeyJustPressed(PC, EKeys::S);
    const bool bKeyDown = MenuKeyJustPressed(PC, EKeys::Down);
    const bool bKeyA = MenuKeyJustPressed(PC, EKeys::A);
    const bool bKeyLeft = MenuKeyJustPressed(PC, EKeys::Left);
    const bool bKeyD = MenuKeyJustPressed(PC, EKeys::D);
    const bool bKeyRight = MenuKeyJustPressed(PC, EKeys::Right);
    const bool bKeyEnter = MenuKeyJustPressed(PC, EKeys::Enter);
    const bool bKeySpace = MenuKeyJustPressed(PC, EKeys::SpaceBar);
    const bool bKeyDelete = MenuKeyJustPressed(PC, EKeys::Delete);
    const bool bKeyBackSpace = MenuKeyJustPressed(PC, EKeys::BackSpace);
    const bool bClick = MenuKeyJustPressed(PC, EKeys::LeftMouseButton);
    // Gamepad navigation (D-pad, stick directions, shoulders, A/B, Start/View).
    const bool bPadUp = MenuKeyJustPressed(PC, EKeys::Gamepad_DPad_Up) ||
                        MenuKeyJustPressed(PC, EKeys::Gamepad_LeftStick_Up);
    const bool bPadDown = MenuKeyJustPressed(PC, EKeys::Gamepad_DPad_Down) ||
                          MenuKeyJustPressed(PC, EKeys::Gamepad_LeftStick_Down);
    const bool bPadLeft = MenuKeyJustPressed(PC, EKeys::Gamepad_DPad_Left) ||
                          MenuKeyJustPressed(PC, EKeys::Gamepad_LeftStick_Left) ||
                          MenuKeyJustPressed(PC, EKeys::Gamepad_LeftShoulder);
    const bool bPadRight = MenuKeyJustPressed(PC, EKeys::Gamepad_DPad_Right) ||
                           MenuKeyJustPressed(PC, EKeys::Gamepad_LeftStick_Right) ||
                           MenuKeyJustPressed(PC, EKeys::Gamepad_RightShoulder);
    const bool bPadAccept = MenuKeyJustPressed(PC, EKeys::Gamepad_FaceButton_Bottom);
    const bool bPadCancel = MenuKeyJustPressed(PC, EKeys::Gamepad_FaceButton_Right) ||
                            MenuKeyJustPressed(PC, EKeys::Gamepad_Special_Left);
    const bool bPadStart = MenuKeyJustPressed(PC, EKeys::Gamepad_Special_Right);
    const bool bNavUp = bKeyW || bKeyUp || bPadUp;
    const bool bNavDown = bKeyS || bKeyDown || bPadDown;
    const bool bNavLeft = bKeyA || bKeyLeft || bPadLeft;
    const bool bNavRight = bKeyD || bKeyRight || bPadRight;
    const bool bConfirm = bKeyEnter || bKeySpace || bPadAccept;
    const bool bBackPressed = bKeyEsc || bPadCancel;
    const bool bPausePressed = bKeyP || bKeyEsc || bPadStart || bPadCancel;
    if (bPadUp || bPadDown || bPadLeft || bPadRight || bPadAccept || bPadCancel || bPadStart)
    {
        GS->bUsingGamepad = true;
    }
    if (bKeyP || bKeyEsc || bKeyB || bKeyJ || bKeyM || bKeyW || bKeyS || bKeyA || bKeyD ||
        bKeyEnter || bKeySpace || bClick)
    {
        GS->bUsingGamepad = false;
    }
    if (GS->MenuScreen == DemonMenu::None)
    {
        if (bKeyB || bPadShop)
        {
            OpenPauseMenu(PC);
            SetMenuScreen(PC, DemonMenu::Shop);
            GS->MenuIndex = 0;
            UE_LOG(LogTemp, Display, TEXT("DEMON MENU: shop hotkey opened screen=shop"));
            return;
        }
        if (bKeyJ || bPadJobs)
        {
            OpenPauseMenu(PC);
            SetMenuScreen(PC, DemonMenu::SideJobs);
            GS->MenuIndex = 0;
            UE_LOG(LogTemp, Display, TEXT("DEMON MENU: side jobs hotkey opened screen=sidejobs"));
            return;
        }
        if (bKeyM || bPadMap)
        {
            OpenPauseMenu(PC);
            SetMenuScreen(PC, DemonMenu::Map);
            GS->MenuIndex = FMath::Clamp(GS->Campaign.CurrentChapter - 1, 0, DemonMenu::MapDistrictCount - 1);
            UE_LOG(LogTemp, Display, TEXT("DEMON MENU: map hotkey opened screen=map index=%d"), GS->MenuIndex);
            return;
        }
        if (bKeyP || bKeyEsc || bPadStart)
        {
            OpenPauseMenu(PC);
        }
        return;
    }
    const int32 Screen = GS->MenuScreen;
    if (Screen == DemonMenu::Title)
    {
        // Title never closes with Esc/P; only menu actions leave it.
        if (bPausePressed)
        {
            GS->bUsingGamepad = GS->bUsingGamepad; // ignore close key on title
        }
    }
    else if (Screen == DemonMenu::SaveSlots)
    {
        if (bBackPressed || bPadStart)
        {
            SetMenuScreen(PC, DemonMenu::Title);
            GS->MenuIndex = 2;
            return;
        }
    }
    else if (bPausePressed)
    {
        if (Screen == DemonMenu::Pause)
        {
            ClosePauseMenu(PC);
        }
        else
        {
            SaveSettingsIfDirty(PC, GS);
            int32 ReturnScreen = DemonMenu::Pause;
            int32 ReturnIndex = 5;
            if (Screen == DemonMenu::Map)
            {
                ReturnIndex = 1;
            }
            else if (Screen == DemonMenu::Settings)
            {
                ReturnScreen = GS->MenuParent;
                ReturnIndex = ReturnScreen == DemonMenu::Title ? 3 : 2;
            }
            else if (Screen == DemonMenu::Controls)
            {
                ReturnScreen = GS->MenuParent;
                ReturnIndex = ReturnScreen == DemonMenu::Title ? 4 : 3;
            }
            else if (Screen == DemonMenu::Shop)
            {
                ReturnIndex = 4;
            }
            else if (Screen == DemonMenu::Missions)
            {
                ReturnIndex = 6;
            }
            else if (Screen == DemonMenu::Properties)
            {
                ReturnIndex = 7;
            }
            SetMenuScreen(PC, ReturnScreen);
            GS->MenuIndex = ReturnIndex;
        }
        return;
    }
    if (Screen == DemonMenu::Shop && bKeyB)
    {
        SetMenuScreen(PC, DemonMenu::Pause);
        GS->MenuIndex = 4;
        return;
    }
    if (Screen == DemonMenu::SideJobs && bKeyJ)
    {
        SetMenuScreen(PC, DemonMenu::Pause);
        GS->MenuIndex = 5;
        return;
    }
    if (Screen == DemonMenu::Map && bKeyM)
    {
        ClosePauseMenu(PC);
        return;
    }
    if (Screen == DemonMenu::Map)
    {
        int32 Delta = 0;
        if (bNavUp || bNavLeft)
        {
            Delta = -1;
        }
        if (bNavDown || bNavRight)
        {
            Delta = 1;
        }
        if (Delta != 0)
        {
            const int32 CountMap = DemonMenu::MapDistrictCount;
            GS->MenuIndex = (GS->MenuIndex + Delta + CountMap) % CountMap;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
            UE_LOG(LogTemp, Display, TEXT("DEMON MAP: selected district=%d"), GS->MenuIndex + 1);
        }
        if (bConfirm)
        {
            ActivateMenuItem(PC);
        }
        if (bKeyT)
        {
            FString Msg;
            const float NowReal = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0f;
            if (TryFastTravelDistrict(GS->MenuIndex, PC, Msg))
            {
                UE_LOG(LogTemp, Display, TEXT("DEMON TRAVEL: hotkey ok district=%d msg=%s"), GS->MenuIndex + 1, *Msg);
            }
            else
            {
                GS->ShowMenuNotice(Msg, NowReal);
                UE_LOG(LogTemp, Display, TEXT("DEMON TRAVEL: denied district=%d msg=%s"), GS->MenuIndex + 1, *Msg);
                DemonAudio::Play(this, TEXT("SW_Interact"), 0.5f, 0.55f);
            }
        }
        return;
    }
    if (Screen == DemonMenu::Missions)
    {
        // Dynamic list of completed missions + BACK.
        TArray<FString> Keys;
        for (const FDemonChapter& Chap : GS->Campaign.Chapters)
        {
            for (const FDemonMission& M : Chap.Missions)
            {
                const FString Key = FString::Printf(TEXT("%d.%d"), Chap.Id, M.Id);
                if (GS->Campaign.CompletedMissions.Contains(Key))
                {
                    Keys.Add(Key);
                }
            }
        }
        const int32 Total = Keys.Num() + 1;
        GS->MenuIndex = FMath::Clamp(GS->MenuIndex, 0, Total - 1);
        if (bNavUp)
        {
            GS->MenuIndex = (GS->MenuIndex - 1 + Total) % Total;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
        }
        if (bNavDown)
        {
            GS->MenuIndex = (GS->MenuIndex + 1) % Total;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
        }
        if (bConfirm)
        {
            if (GS->MenuIndex >= Keys.Num())
            {
                SetMenuScreen(PC, DemonMenu::Pause);
                GS->MenuIndex = 6;
            }
            else
            {
                TArray<FString> Parts;
                Keys[GS->MenuIndex].ParseIntoArray(Parts, TEXT("."));
                if (Parts.Num() >= 2)
                {
                    StartMissionReplay(FCString::Atoi(*Parts[0]), FCString::Atoi(*Parts[1]), PC);
                }
            }
        }
        return;
    }
    if (Screen == DemonMenu::Properties)
    {
        // Fixed list of properties + BACK.
        const int32 Total = DemonProperty::Count + 1;
        GS->MenuIndex = FMath::Clamp(GS->MenuIndex, 0, Total - 1);
        if (bNavUp)
        {
            GS->MenuIndex = (GS->MenuIndex - 1 + Total) % Total;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
        }
        if (bNavDown)
        {
            GS->MenuIndex = (GS->MenuIndex + 1) % Total;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
        }
        if (bConfirm)
        {
            if (GS->MenuIndex >= DemonProperty::Count)
            {
                SetMenuScreen(PC, DemonMenu::Pause);
                GS->MenuIndex = 7;
            }
            else
            {
                TryBuyProperty(GS->MenuIndex, PC);
            }
        }
        return;
    }
    const int32 Count = DemonMenu::ItemCountFor(Screen);
    if (Count <= 0)
    {
        return;
    }
    if (Screen == DemonMenu::Controls)
    {
        const int32 Rows = DemonMenu::ControlsRowsPerColumn();
        const int32 Col = GS->MenuIndex / Rows;
        const int32 ColStart = Col * Rows;
        const int32 ColCount = FMath::Max(1, FMath::Min(Rows, Count - ColStart));
        if (bNavLeft || bNavRight)
        {
            const int32 Other = GS->MenuIndex + (bNavRight ? Rows : -Rows);
            if (Other >= 0 && Other < Count)
            {
                GS->MenuIndex = Other;
                DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
            }
        }
        if (bNavUp)
        {
            const int32 Row = GS->MenuIndex - ColStart;
            GS->MenuIndex = ColStart + (Row - 1 + ColCount) % ColCount;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
        }
        if (bNavDown)
        {
            const int32 Row = GS->MenuIndex - ColStart;
            GS->MenuIndex = ColStart + (Row + 1) % ColCount;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
        }
        if ((bKeyDelete || bKeyBackSpace) && GS->MenuIndex < DemonInput::ActionCount)
        {
            const bool bPadPage = GS->ControlsPage == 1;
            const FKey Default = bPadPage ? DemonGamepadKeyAt(GS->MenuIndex) : DemonInput::DefaultKey(GS->MenuIndex);
            TArray<FKey>& Bindings = bPadPage ? GS->Campaign.GamepadBindings : GS->Campaign.KeyBindings;
            if (Bindings.IsValidIndex(GS->MenuIndex) && Bindings[GS->MenuIndex] != Default)
            {
                int32 Swapped = INDEX_NONE;
                const bool bOk = bPadPage ? DemonInput::RebindGamepadAction(Bindings, GS->MenuIndex, Default, Swapped)
                                          : DemonInput::RebindAction(Bindings, GS->MenuIndex, Default, Swapped);
                if (bOk)
                {
                    GS->bSettingsDirty = true;
                    const float NowReal = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0f;
                    GS->ShowMenuNotice(FString::Printf(TEXT("RESET: %s = %s"), DemonInput::ActionName(GS->MenuIndex),
                                                       *DemonInput::KeyLabel(Default)), NowReal);
                    DemonAudio::Play(this, TEXT("SW_Interact"), 0.45f, 1.05f);
                    UE_LOG(LogTemp, Display, TEXT("DEMON CONTROLS: reset action=%d page=%d key=%s swapped=%d"),
                           GS->MenuIndex, GS->ControlsPage, *DemonInput::KeyLabel(Default), Swapped);
                }
            }
        }
    }
    else
    {
        if (bNavUp)
        {
            GS->MenuIndex = (GS->MenuIndex - 1 + Count) % Count;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
        }
        if (bNavDown)
        {
            GS->MenuIndex = (GS->MenuIndex + 1) % Count;
            DemonAudio::Play(this, TEXT("SW_Interact"), 0.35f, 0.9f);
        }
    }

    // Canvas mouse hit-testing only for canvas screens (Map/Settings/Controls).
    // Slate screens receive clicks through SButton -> SlateActivateMenuItem().
    if (!GS->bSlateMenuActive)
    {
        int32 ViewX = 0;
        int32 ViewY = 0;
        PC->GetViewportSize(ViewX, ViewY);
        const float UIScale = FMath::Clamp(C.UIScale, 0.8f, 1.3f);
        const float W = (float)FMath::Max(1, ViewX) / UIScale;
        const float H = (float)FMath::Max(1, ViewY) / UIScale;
        float MouseX = 0.0f;
        float MouseY = 0.0f;
        const bool bHasMouse = PC->GetMousePosition(MouseX, MouseY);
        MouseX /= UIScale;
        MouseY /= UIScale;
        int32 Hover = -1;
        if (bHasMouse)
        {
            for (int32 i = 0; i < Count; ++i)
            {
                if (DemonMenu::ItemRect(W, H, Screen, i).Contains(MouseX, MouseY))
                {
                    Hover = i;
                    break;
                }
            }
        }
        if (Hover >= 0)
        {
            const bool bMoved = FMath::Abs(MouseX - LastMenuMouseX) > 0.5f || FMath::Abs(MouseY - LastMenuMouseY) > 0.5f;
            if (bMoved && Hover != GS->MenuIndex)
            {
                GS->MenuIndex = Hover;
                GS->bUsingGamepad = false;
                UE_LOG(LogTemp, Display, TEXT("DEMON MENU: hover index=%d"), Hover);
            }
            if (bClick)
            {
                if (Screen == DemonMenu::Settings && Hover < DemonMenu::SetBack)
                {
                    const DemonMenu::FRect R = DemonMenu::ItemRect(W, H, Screen, Hover);
                    const int32 Dir = MouseX < R.X + R.W * 0.5f ? -1 : 1;
                    GS->MenuIndex = Hover;
                    AdjustMenuValue(Dir, PC);
                }
                else
                {
                    GS->MenuIndex = Hover;
                    ActivateMenuItem(PC);
                }
            }
        }
        LastMenuMouseX = MouseX;
        LastMenuMouseY = MouseY;
    }
    if (Screen == DemonMenu::Settings)
    {
        if (bNavLeft)
        {
            AdjustMenuValue(-1, PC);
        }
        if (bNavRight)
        {
            AdjustMenuValue(1, PC);
        }
    }
    if (bConfirm)
    {
        ActivateMenuItem(PC);
    }
}

void ADemonGameMode::LogPerfSegment(const TCHAR* Segment)
{
    UWorld* World = GetWorld();
    int32 VisibleBuildings = 0;
    int32 VisibleWorld = 0;
    int32 VisibleNpcs = 0;
    int32 TickingNpcs = 0;
    int32 VisibleCars = 0;
    int32 VisiblePoseables = 0;
    if (World)
    {
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            AActor* Actor = *It;
            if (!Actor || Actor->IsHidden())
            {
                continue;
            }
            const FString Label = ActorLabel(Actor);
            if (Label.StartsWith(TEXT("Building_")))
            {
                ++VisibleBuildings;
            }
            else if (Label.StartsWith(TEXT("World_")))
            {
                ++VisibleWorld;
            }
            if (ADemonNPC* Npc = Cast<ADemonNPC>(Actor))
            {
                ++VisibleNpcs;
                if (Npc->IsActorTickEnabled())
                {
                    ++TickingNpcs;
                }
            }
            if (Cast<ADemonCar>(Actor))
            {
                ++VisibleCars;
            }
            TInlineComponentArray<UPoseableMeshComponent*> Poseables(Actor);
            for (UPoseableMeshComponent* P : Poseables)
            {
                if (P && P->IsVisible())
                {
                    ++VisiblePoseables;
                }
            }
        }
    }
    const double AvgMs = PerfFrames > 0 ? PerfSumMs / (double)PerfFrames : 0.0;
    const FString Summary = FString::Printf(
        TEXT("DEMON PERF: segment=%s frames=%d avg_fps=%.1f avg_ms=%.2f min_ms=%.2f max_ms=%.2f active_zones=%d visible_buildings=%d visible_world=%d visible_npcs=%d ticking_npcs=%d visible_cars=%d visible_poseables=%d"),
        Segment, PerfFrames, AvgMs > 0.01 ? 1000.0 / AvgMs : 0.0, AvgMs,
        PerfMinMs < 1.0e8 ? PerfMinMs : 0.0, PerfMaxMs, ActiveZones,
        VisibleBuildings, VisibleWorld, VisibleNpcs, TickingNpcs, VisibleCars, VisiblePoseables);
    UE_LOG(LogTemp, Display, TEXT("%s"), *Summary);
    const FString OutPath = FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_PERF_OUT"));
    if (!OutPath.IsEmpty())
    {
        FFileHelper::SaveStringToFile(Summary + LINE_TERMINATOR, *OutPath,
                                      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
                                      &IFileManager::Get(), FILEWRITE_Append);
    }
}

void ADemonGameMode::DrivePerfTest(APawn* Player, APlayerController* PC)
{
    (void)PC;
    const double Now = FPlatformTime::Seconds();
    const double FrameMs = (Now - PerfLastReal) * 1000.0;
    PerfLastReal = Now;
    const double T = Now - PerfStartReal;
    auto ResetSample = [this]()
    {
        PerfFrames = 0;
        PerfSumMs = 0.0;
        PerfMinMs = 1.0e9;
        PerfMaxMs = 0.0;
    };
    if (PerfPhase == 1)
    {
        if (T >= 2.0)
        {
            ResetSample();
            PerfPhase = 2;
            UE_LOG(LogTemp, Display, TEXT("DEMON PERF: segment=zone1 begin (player=%d)"), Player ? 1 : 0);
        }
        return;
    }
    if (PerfPhase == 2)
    {
        if (T >= 8.0)
        {
            LogPerfSegment(TEXT("zone1"));
            if (Player)
            {
                if (const FVector* Z = ZoneCenters.Find(5))
                {
                    Player->SetActorLocation(FVector(Z->X, Z->Y, 220.0f), false, nullptr, ETeleportType::TeleportPhysics);
                    UE_LOG(LogTemp, Display, TEXT("DEMON PERF: teleported to zone5 at (%.0f, %.0f)"), Z->X, Z->Y);
                }
            }
            ResetSample();
            PerfPhase = 3;
            return;
        }
        if (FrameMs > 0.0 && FrameMs < 500.0)
        {
            ++PerfFrames;
            PerfSumMs += FrameMs;
            PerfMinMs = FMath::Min(PerfMinMs, FrameMs);
            PerfMaxMs = FMath::Max(PerfMaxMs, FrameMs);
        }
        return;
    }
    if (PerfPhase == 3)
    {
        if (T >= 13.5)
        {
            LogPerfSegment(TEXT("zone5"));
            PerfPhase = 0;
            FPlatformMisc::RequestExit(false);
            return;
        }
        if (T >= 8.5 && FrameMs > 0.0 && FrameMs < 500.0)
        {
            ++PerfFrames;
            PerfSumMs += FrameMs;
            PerfMinMs = FMath::Min(PerfMinMs, FrameMs);
            PerfMaxMs = FMath::Max(PerfMaxMs, FrameMs);
        }
    }
}

void ADemonGameMode::UpdateRespawns(float Dt)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    for (int32 i = PendingRespawns.Num() - 1; i >= 0; --i)
    {
        FPendingRespawn& R = PendingRespawns[i];
        R.TimeLeft -= Dt;
        if (R.TimeLeft <= 0.0f)
        {
            FActorSpawnParameters Params;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            ADemonNPC* Npc = World->SpawnActor<ADemonNPC>(ADemonNPC::StaticClass(), R.Loc, FRotator::ZeroRotator, Params);
            if (Npc)
            {
                Npc->InitFromMarker(R.Chapter, R.Archetype, R.Loc);
            }
            PendingRespawns.RemoveAt(i);
        }
    }
}

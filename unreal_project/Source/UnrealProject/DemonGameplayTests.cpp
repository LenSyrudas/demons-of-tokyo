// Automation tests for the Demons of Tokyo gameplay module.
// Run headless:
//   UnrealEditor-Cmd.exe UnrealProject.uproject -ExecCmds="Automation RunTests Demons;Quit" -unattended -nopause -nullrhi

#include "Misc/AutomationTest.h"
#include "DemonTypes.h"
#include "DemonMenu.h"
#include "DemonMenuWidget.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

#if WITH_EDITOR
#include "Editor.h"
#include "FileHelpers.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDemonCampaignTest, "Demons.Campaign",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDemonCampaignTest::RunTest(const FString& Parameters)
{
    FDemonCampaign C;
    C.LoadChapters();

    TestEqual(TEXT("8 chapters"), C.Chapters.Num(), 8);
    TestTrue(TEXT(">= 28 missions"), C.TotalMissions() >= 28);
    TestEqual(TEXT("chapter 1 unlocked at start"), C.UnlockedChapter, 1);

    const bool bFirst = C.CompleteMission(1, 1);
    TestTrue(TEXT("first mission completes"), bFirst);
    TestFalse(TEXT("a mission cannot complete twice"), C.CompleteMission(1, 1));
    TestTrue(TEXT("money and xp paid out"), C.Money > 0 && C.XP > 0);
    TestEqual(TEXT("chapter 2 still locked mid-chapter"), C.UnlockedChapter, 1);

    const FDemonChapter* Ch1 = C.FindChapter(1);
    TestNotNull(TEXT("chapter 1 exists"), Ch1);
    if (Ch1)
    {
        for (const FDemonMission& M : Ch1->Missions)
        {
            C.CompleteMission(1, M.Id);
        }
    }
    TestTrue(TEXT("chapter 1 complete"), C.IsChapterComplete(1));
    TestEqual(TEXT("chapter 2 unlocked after chapter 1"), C.UnlockedChapter, 2);
    TestTrue(TEXT("objective text is populated"), !C.CurrentObjectiveText().IsEmpty());

    // Data-driven race checkpoints parsed from Content/Data/chapters.json
    int32 RaceMissions = 0;
    for (const FDemonChapter& Ch : C.Chapters)
    {
        for (const FDemonMission& M : Ch.Missions)
        {
            if (M.Type == TEXT("race"))
            {
                ++RaceMissions;
                TestTrue(TEXT("race mission has >= 2 data checkpoints"), M.CheckpointsKm.Num() >= 2);
                FDemonMissionTracker RT;
                RT.Configure(M);
                TestTrue(TEXT("checkpoints converted km -> cm"), RT.Checkpoints.Num() == M.CheckpointsKm.Num());
            }
        }
    }
    TestTrue(TEXT("race missions exist in campaign data"), RaceMissions >= 3);

    // Mission variety: chapter data uses a broad set of objective types.
    {
        TSet<FString> Types;
        bool bDeliver = false, bGather = false;
        for (const FDemonChapter& Ch : C.Chapters)
        {
            for (const FDemonMission& M : Ch.Missions)
            {
                Types.Add(M.Type);
                bDeliver = bDeliver || M.Type == TEXT("deliver_vehicle");
                bGather = bGather || M.Type == TEXT("gather_intel");
            }
        }
        TestTrue(TEXT("campaign includes at least 9 mission types"), Types.Num() >= 9);
        TestTrue(TEXT("campaign includes deliver_vehicle missions"), bDeliver);
        TestTrue(TEXT("campaign includes gather_intel missions"), bGather);
    }
    // World traversal: eight districts with distinct centres inside the max map.
    {
        TestEqual(TEXT("campaign has eight districts"), C.Chapters.Num(), DemonWorld::DistrictCount);
        TestTrue(TEXT("world map remains the 20.97 km maximum"), FMath::IsNearlyEqual(DemonWorld::MapSizeKm, 20.97152f, 0.001f));
        TSet<FString> Centres;
        bool bAllInBounds = true;
        for (const FDemonChapter& Ch : C.Chapters)
        {
            Centres.Add(FString::Printf(TEXT("%.1f,%.1f"), Ch.ZoneKm.X, Ch.ZoneKm.Y));
            bAllInBounds = bAllInBounds && FMath::Abs(Ch.ZoneKm.X) * DemonWorld::CmPerKm < DemonWorld::HalfMapCm &&
                           FMath::Abs(Ch.ZoneKm.Y) * DemonWorld::CmPerKm < DemonWorld::HalfMapCm;
        }
        TestEqual(TEXT("every district has a unique map centre"), Centres.Num(), 8);
        TestTrue(TEXT("district centres are inside the world bounds"), bAllInBounds);
        TestTrue(TEXT("fast-travel fare is positive"), DemonWorld::FastTravelCost > 0);
    }

    // Persistence round trip (Saved/DemonsSave.json format)
    {
        C.MouseSensitivity = 0.6f;
        C.MasterVolume = 0.5f;
        C.Difficulty = 2;
        C.bInvertY = true;
        C.bShowHints = false;
        C.WindowMode = 2;
        C.ResolutionIndex = 3;
        C.bVSync = true;
        C.GraphicsQuality = 1;
        C.FieldOfView = 105.0f;
        C.MusicVolume = 0.7f;
        C.SfxVolume = 0.4f;
        C.bToggleAim = true;
        C.bSubtitles = false;
        C.Brightness = 1.2f;
        C.ColorblindMode = 2;
        C.UIScale = 1.1f;
        C.WeatherMode = 0;
        int32 SwappedWith = INDEX_NONE;
        TestTrue(TEXT("settings: rebind fire to G"), DemonInput::RebindAction(C.KeyBindings, DemonInput::Fire, EKeys::G, SwappedWith));
        TestTrue(TEXT("settings: rebind gamepad fire to Y"),
                 DemonInput::RebindGamepadAction(C.GamepadBindings, DemonInput::Fire, EKeys::Gamepad_FaceButton_Top, SwappedWith));
        const FString Path = FPaths::ProjectSavedDir() / TEXT("DemonsTestSave.json");
        TestTrue(TEXT("save: writes file"), SaveDemonToFile(Path, C));
        FDemonCampaign Loaded;
        Loaded.LoadChapters();
        TestTrue(TEXT("save: loads file"), LoadDemonFromFile(Path, Loaded));
        TestTrue(TEXT("save: money and xp restored"), Loaded.Money == C.Money && Loaded.XP == C.XP);
        TestTrue(TEXT("save: completed missions restored"),
                 Loaded.CompletedMissions.Num() == C.CompletedMissions.Num() &&
                 Loaded.CompletedMissions.Contains(TEXT("1.1")));
        TestEqual(TEXT("save: unlocked chapter restored"), Loaded.UnlockedChapter, C.UnlockedChapter);
        TestTrue(TEXT("save: settings restored"),
                 FMath::IsNearlyEqual(Loaded.MouseSensitivity, 0.6f, 0.001f) &&
                 FMath::IsNearlyEqual(Loaded.MasterVolume, 0.5f, 0.001f) &&
                 Loaded.Difficulty == 2 && Loaded.bInvertY && !Loaded.bShowHints);
        TestTrue(TEXT("save: display settings restored"),
                 Loaded.WindowMode == 2 && Loaded.ResolutionIndex == 3 && Loaded.bVSync &&
                 Loaded.GraphicsQuality == 1 && FMath::IsNearlyEqual(Loaded.FieldOfView, 105.0f, 0.01f));
        TestTrue(TEXT("save: key bindings restored"),
                 Loaded.KeyBindings.Num() == DemonInput::ActionCount &&
                 Loaded.KeyBindings[DemonInput::Fire] == EKeys::G &&
                 Loaded.KeyBindings[DemonInput::Forward] == EKeys::W);
        TestTrue(TEXT("save: gamepad bindings restored"),
                 Loaded.GamepadBindings.Num() == DemonInput::ActionCount &&
                 Loaded.GamepadBindings[DemonInput::Fire] == EKeys::Gamepad_FaceButton_Top);
        TestTrue(TEXT("save: audio/accessibility settings restored"),
                 FMath::IsNearlyEqual(Loaded.MusicVolume, 0.7f, 0.001f) &&
                 FMath::IsNearlyEqual(Loaded.SfxVolume, 0.4f, 0.001f) &&
                 Loaded.bToggleAim && !Loaded.bSubtitles &&
                 FMath::IsNearlyEqual(Loaded.Brightness, 1.2f, 0.001f) &&
                 Loaded.ColorblindMode == 2 && FMath::IsNearlyEqual(Loaded.UIScale, 1.1f, 0.001f) &&
                 Loaded.WeatherMode == 0);
        IFileManager::Get().Delete(*Path);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDemonPersistenceTest, "Demons.Persistence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDemonPersistenceTest::RunTest(const FString& Parameters)
{
    // Corrupt text is rejected without mutating the in-memory campaign.
    {
        FDemonCampaign C;
        C.LoadChapters();
        C.Money = 321;
        C.CompletedMissions.Add(TEXT("1.1"));
        TestFalse(TEXT("corrupt json rejected"), ApplyDemonSave(TEXT("{broken"), C));
        TestEqual(TEXT("corrupt json leaves campaign untouched"), C.Money, 321);
        TestEqual(TEXT("corrupt json leaves missions untouched"), C.CompletedMissions.Num(), 1);
    }
    // Hand-edited / out-of-range values are clamped and mission keys cleaned.
    {
        FDemonCampaign C;
        C.LoadChapters();
        const FString Dirty = TEXT("{\"save_version\":2,\"money\":-500,\"xp\":-10,\"wanted\":99,\"unlocked_chapter\":99,\"current_chapter\":99,\"mouse_sensitivity\":50,\"master_volume\":-3,\"music_volume\":-2,\"sfx_volume\":9,\"difficulty\":9,\"invert_y\":true,\"toggle_aim\":true,\"show_hints\":false,\"subtitles\":false,\"window_mode\":99,\"resolution_index\":-4,\"vsync\":true,\"graphics_quality\":99,\"field_of_view\":500,\"brightness\":99,\"colorblind_mode\":99,\"ui_scale\":99,\"weather_mode\":99,\"key_bindings\":[\"X\",\"X\",\"BogusKey\",\"Escape\",\"LeftMouseButton\"],\"gamepad_bindings\":[\"Gamepad_FaceButton_Bottom\",\"NotAKey\",\"Gamepad_FaceButton_Bottom\"],\"collectibles_found\":[\"1.0\",\"1.0\",\"99.9\",\"bad\",\"2.1\"],\"vehicle_engine\":99,\"vehicle_handling\":-4,\"vehicle_armor\":2,\"vehicle_paint\":99,\"mission_best_seconds\":{\"1.1\":42.5,\"2.1\":-4,\"bad\":3},\"mission_best_ranks\":{\"1.1\":\"z\",\"2.1\":\"S\",\"bad\":\"S\"},\"owned_properties\":[2,2,-1,99,0],\"completed_missions\":[\"1.1\",\"1.1\",\"999.999\",\"\",\" 1.1 \",\"1.2\"]}");
        TestTrue(TEXT("dirty save still parses"), ApplyDemonSave(Dirty, C));
        TestEqual(TEXT("dirty: negative money clamped"), C.Money, 0);
        TestEqual(TEXT("dirty: negative xp clamped"), C.XP, 0);
        TestEqual(TEXT("dirty: wanted clamped to 5"), C.WantedLevel, 5);
        TestEqual(TEXT("dirty: unlocked chapter clamped to chapter count"), C.UnlockedChapter, 8);
        TestEqual(TEXT("dirty: current chapter clamped"), C.CurrentChapter, 8);
        TestTrue(TEXT("dirty: sensitivity clamped"), FMath::IsNearlyEqual(C.MouseSensitivity, 2.0f, 0.001f));
        TestTrue(TEXT("dirty: volume clamped"), FMath::IsNearlyEqual(C.MasterVolume, 0.0f, 0.001f));
        TestEqual(TEXT("dirty: difficulty clamped"), C.Difficulty, 2);
        TestTrue(TEXT("dirty: flags parsed"), C.bInvertY && !C.bShowHints);
        TestEqual(TEXT("dirty: window mode clamped"), C.WindowMode, 2);
        TestEqual(TEXT("dirty: resolution index clamped"), C.ResolutionIndex, 0);
        TestTrue(TEXT("dirty: vsync parsed"), C.bVSync);
        TestEqual(TEXT("dirty: graphics quality clamped"), C.GraphicsQuality, 3);
        TestTrue(TEXT("dirty: field of view clamped"), FMath::IsNearlyEqual(C.FieldOfView, 110.0f, 0.01f));
        TestTrue(TEXT("dirty: music volume clamped"), FMath::IsNearlyEqual(C.MusicVolume, 0.0f, 0.001f));
        TestTrue(TEXT("dirty: sfx volume clamped"), FMath::IsNearlyEqual(C.SfxVolume, 1.0f, 0.001f));
        TestTrue(TEXT("dirty: toggle aim/subtitles parsed"), C.bToggleAim && !C.bSubtitles);
        TestTrue(TEXT("dirty: brightness clamped"), FMath::IsNearlyEqual(C.Brightness, 1.4f, 0.001f));
        TestEqual(TEXT("dirty: colorblind mode clamped"), C.ColorblindMode, 3);
        TestTrue(TEXT("dirty: ui scale clamped"), FMath::IsNearlyEqual(C.UIScale, 1.3f, 0.001f));
        TestEqual(TEXT("dirty: weather mode clamped"), C.WeatherMode, 1);
        TestTrue(TEXT("dirty: collectibles filtered/deduped"), C.CollectiblesFound.Num() == 2 && C.CollectiblesFound.Contains(TEXT("1.0")) && C.CollectiblesFound.Contains(TEXT("2.1")));
        TestTrue(TEXT("dirty: vehicle tuning clamped"), C.VehicleEngineLevel == 2 && C.VehicleHandlingLevel == 0 && C.VehicleArmorLevel == 2 && C.VehiclePaint == 4);
        TestTrue(TEXT("dirty: mission records sanitized"), C.MissionBestSeconds.Num() == 1 && C.MissionBestSeconds.Contains(TEXT("1.1")) && C.MissionBestRanks.Contains(TEXT("1.1")) && C.MissionBestRanks[TEXT("1.1")] == TEXT("S"));
        TestTrue(TEXT("dirty: owned properties sanitized"), C.OwnedProperties.Num() == 2 && C.OwnedProperties[0] == 0 && C.OwnedProperties[1] == 2);
        {
            TSet<FKey> UniqueKeys;
            bool bAllBindable = true;
            for (const FKey& K : C.KeyBindings)
            {
                UniqueKeys.Add(K);
                bAllBindable = bAllBindable && DemonInput::IsBindableKey(K);
            }
            TestEqual(TEXT("dirty: bindings repaired to action count"), C.KeyBindings.Num(), DemonInput::ActionCount);
            TestEqual(TEXT("dirty: duplicate/invalid bindings made unique"), UniqueKeys.Num(), DemonInput::ActionCount);
            TestTrue(TEXT("dirty: every binding is bindable"), bAllBindable);
            TestTrue(TEXT("dirty: first binding preserved"), C.KeyBindings.IsValidIndex(0) && C.KeyBindings[0] == EKeys::X);
            TestTrue(TEXT("dirty: invalid binding reset to default"), C.KeyBindings.IsValidIndex(2) && C.KeyBindings[2] == EKeys::A);
        }
        {
            TSet<FKey> UniquePad;
            bool bAllPadBindable = true;
            for (const FKey& K : C.GamepadBindings)
            {
                UniquePad.Add(K);
                bAllPadBindable = bAllPadBindable && DemonInput::IsBindableGamepadKey(K);
            }
            TestEqual(TEXT("dirty: gamepad bindings repaired to action count"), C.GamepadBindings.Num(), DemonInput::ActionCount);
            TestEqual(TEXT("dirty: gamepad bindings unique"), UniquePad.Num(), DemonInput::ActionCount);
            TestTrue(TEXT("dirty: every gamepad binding is bindable"), bAllPadBindable);
        }
        TestEqual(TEXT("dirty: only valid unique mission keys kept"), C.CompletedMissions.Num(), 2);
        TestTrue(TEXT("dirty: mission keys sanitized"), C.CompletedMissions.Contains(TEXT("1.1")) && C.CompletedMissions.Contains(TEXT("1.2")));
        // v2 saves predate weapon ownership and must migrate to the full arsenal.
        TestEqual(TEXT("legacy v2 save migrates to full arsenal"), C.OwnedWeaponMask, 0xF);
        TestTrue(TEXT("legacy v2 save gets full smg ammo"), C.WeaponAmmo.IsValidIndex(1) && C.WeaponAmmo[1] == 30 && C.WeaponReserve[1] == 120);
        TestTrue(TEXT("legacy v2 save gets full rifle ammo"), C.WeaponAmmo.IsValidIndex(3) && C.WeaponAmmo[3] == 5 && C.WeaponReserve[3] == 20);
    }
    // Black Market catalog + vital upgrade caps.
    {
        FDemonCampaign C;
        C.LoadChapters();
        TestEqual(TEXT("shop has 14 items"), DemonShop::Count, 14);
        TestEqual(TEXT("engine tune rank 1 price"), DemonShop::PriceForItem(DemonShop::EngineTune, C), 3500);
        TestEqual(TEXT("handling kit rank 1 price"), DemonShop::PriceForItem(DemonShop::HandlingKit, C), 3000);
        TestEqual(TEXT("armor plating rank 1 price"), DemonShop::PriceForItem(DemonShop::ArmorPlating, C), 2500);
        TestEqual(TEXT("respray price"), DemonShop::PriceForItem(DemonShop::Respray, C), 800);
        TestEqual(TEXT("smg price"), DemonShop::PriceForItem(DemonShop::BuySmg, C), 2500);
        TestEqual(TEXT("shotgun price"), DemonShop::PriceForItem(DemonShop::BuyShotgun, C), 3200);
        TestEqual(TEXT("rifle price"), DemonShop::PriceForItem(DemonShop::BuyRifle, C), 5000);
        TestEqual(TEXT("vital rank 1 price"), DemonShop::PriceForItem(DemonShop::VitalUpgrade, C), 4000);
        C.VitalLevel = 1;
        TestEqual(TEXT("vital rank 2 price"), DemonShop::PriceForItem(DemonShop::VitalUpgrade, C), 8000);
        C.VitalLevel = 2;
        TestEqual(TEXT("vital max has no price"), DemonShop::PriceForItem(DemonShop::VitalUpgrade, C), 0);
        TestEqual(TEXT("request car requires garage at $250"), DemonShop::PriceForItem(DemonShop::RequestCar, C), 0);
        C.bOwnsGarage = true;
        TestEqual(TEXT("request car price with garage"), DemonShop::PriceForItem(DemonShop::RequestCar, C), 250);
        TestEqual(TEXT("garage pass has no price once owned"), DemonShop::PriceForItem(DemonShop::GaragePass, C), 0);
        TestEqual(TEXT("vital level caps health"), DemonShop::MaxHealthForLevel(2), 150);
        TestEqual(TEXT("vital level caps armor"), DemonShop::MaxArmorForLevel(2), 100);
        TestEqual(TEXT("vital level is clamped in helpers"), DemonShop::MaxHealthForLevel(9), 150);
        // Side activities catalog.
        TestEqual(TEXT("five side jobs"), DemonSideJob::JobCount, 5);
        TestEqual(TEXT("taxi reward"), DemonSideJob::RewardMoney(DemonSideJob::Taxi), 1200);
        TestEqual(TEXT("street race reward"), DemonSideJob::RewardMoney(DemonSideJob::StreetRace), 2500);
        TestEqual(TEXT("hit contract reward"), DemonSideJob::RewardMoney(DemonSideJob::HitContract), 3000);
        TestEqual(TEXT("item to side job mapping"), DemonSideJob::KindForItem(4), DemonSideJob::Rampage);
        TestTrue(TEXT("side job names populated"), FString(DemonSideJob::NameForKind(DemonSideJob::Courier)) == TEXT("COURIER RUN"));
        // Dynamic street event catalog.
        TestEqual(TEXT("five street event types"), DemonStreetEvent::TypeCount, 5);
        TestTrue(TEXT("stash event name"), FString(DemonStreetEvent::NameForType(DemonStreetEvent::Stash)) == TEXT("STASH DROP"));
        TestEqual(TEXT("bounty reward"), DemonStreetEvent::RewardMoney(DemonStreetEvent::Bounty), 1200);
        TestEqual(TEXT("neon rush xp"), DemonStreetEvent::RewardXP(DemonStreetEvent::NeonRush), 50);
        TestTrue(TEXT("stash duration"), FMath::IsNearlyEqual(DemonStreetEvent::DurationSeconds(DemonStreetEvent::Stash), 55.0f, 0.01f));
        TestTrue(TEXT("event tags"), FString(DemonStreetEvent::TagForType(DemonStreetEvent::NeonRush)) == TEXT("rush"));
        TestTrue(TEXT("hot wheels event"), FString(DemonStreetEvent::NameForType(DemonStreetEvent::HotWheels)) == TEXT("HOT WHEELS") && DemonStreetEvent::RewardMoney(DemonStreetEvent::HotWheels) == 1100 && DemonStreetEvent::RewardXP(DemonStreetEvent::HotWheels) == 55);
        // Properties catalog.
        TestEqual(TEXT("three properties"), DemonProperty::Count, 3);
        TestTrue(TEXT("property names"), FString(DemonProperty::Def(0).Name) == TEXT("NEON LOFT") && FString(DemonProperty::Def(2).Name) == TEXT("SKYLINE PENTHOUSE"));
        TestEqual(TEXT("loft price"), DemonProperty::Def(0).Price, 4000);
        TestEqual(TEXT("income all owned"), DemonProperty::IncomeForOwned({0, 1, 2}), 1000);
        TestEqual(TEXT("income none"), DemonProperty::IncomeForOwned({}), 0);
        TestTrue(TEXT("vault event"), FString(DemonStreetEvent::NameForType(DemonStreetEvent::Vault)) == TEXT("VAULT CRACK") && DemonStreetEvent::RewardMoney(DemonStreetEvent::Vault) == 1400 && DemonStreetEvent::RewardXP(DemonStreetEvent::Vault) == 70);
        FDemonCampaign PerkCamp;
        PerkCamp.LoadChapters();
        PerkCamp.bOwnsGarage = true;
        TestEqual(TEXT("request car costs $250 normally"), DemonShop::PriceForItem(DemonShop::RequestCar, PerkCamp), 250);
        PerkCamp.OwnedProperties = {1};
        TestEqual(TEXT("dockside garage makes car delivery free"), DemonShop::PriceForItem(DemonShop::RequestCar, PerkCamp), 0);
        // District schedules + nightlife windows.
        TestEqual(TEXT("eight district schedules"), DemonDistrictSchedule::Count, 8);
        TestTrue(TEXT("neo-kyoto night market"), FString(DemonDistrictSchedule::Def(1).NightlifeName) == TEXT("NIGHT MARKET"));
        TestTrue(TEXT("nightlife open at night"), DemonDistrictSchedule::NightlifeOpen(1, 0.25f));
        TestTrue(TEXT("nightlife closed at noon"), !DemonDistrictSchedule::NightlifeOpen(1, 0.75f));
        TestTrue(TEXT("cyber synthwave hours"), DemonDistrictSchedule::NightlifeOpen(7, 0.30f) && !DemonDistrictSchedule::NightlifeOpen(7, 0.15f));
        TestTrue(TEXT("per-district night traffic"), FMath::IsNearlyEqual(DemonDistrictSchedule::TrafficCapFor(1, 0.25f), 1000.0f, 0.01f) && FMath::IsNearlyEqual(DemonDistrictSchedule::TrafficCapFor(6, 0.25f), 850.0f, 0.01f));
        TestTrue(TEXT("per-district rush traffic"), FMath::IsNearlyEqual(DemonDistrictSchedule::TrafficCapFor(3, 0.05f), 1350.0f, 0.01f));
        TestTrue(TEXT("per-district day traffic"), FMath::IsNearlyEqual(DemonDistrictSchedule::TrafficCapFor(1, 0.75f), 1150.0f, 0.01f));
        TestTrue(TEXT("phase labels"), FString(DemonDistrictSchedule::PhaseLabel(0.25f)) == TEXT("NIGHT") && FString(DemonDistrictSchedule::PhaseLabel(0.50f)) == TEXT("RUSH HOUR") && FString(DemonDistrictSchedule::PhaseLabel(0.75f)) == TEXT("DAY") && FString(DemonDistrictSchedule::PhaseLabel(0.40f)) == TEXT("DAWN"));
        // Slate menu shell routing.
        TestTrue(TEXT("slate renders pause"), SDemonMenuWidget::IsSlateScreen(DemonMenu::Pause));
        TestTrue(TEXT("slate renders title"), SDemonMenuWidget::IsSlateScreen(DemonMenu::Title));
        TestTrue(TEXT("slate renders save slots"), SDemonMenuWidget::IsSlateScreen(DemonMenu::SaveSlots));
        TestTrue(TEXT("slate renders shop"), SDemonMenuWidget::IsSlateScreen(DemonMenu::Shop));
        TestTrue(TEXT("slate renders side jobs"), SDemonMenuWidget::IsSlateScreen(DemonMenu::SideJobs));
        TestTrue(TEXT("slate renders mission replay"), SDemonMenuWidget::IsSlateScreen(DemonMenu::Missions));
        TestTrue(TEXT("slate renders properties"), SDemonMenuWidget::IsSlateScreen(DemonMenu::Properties));
        TestTrue(TEXT("slate leaves map on canvas"), !SDemonMenuWidget::IsSlateScreen(DemonMenu::Map));
        TestTrue(TEXT("slate leaves settings on canvas"), !SDemonMenuWidget::IsSlateScreen(DemonMenu::Settings));
        TestTrue(TEXT("slate leaves controls on canvas"), !SDemonMenuWidget::IsSlateScreen(DemonMenu::Controls));
        // Vehicle tuning catalog + state scaling.
        TestTrue(TEXT("engine tune prices"), DemonShop::VehicleUpgradePrice(0, 3500) == 3500 && DemonShop::VehicleUpgradePrice(1, 3500) == 6000 && DemonShop::VehicleUpgradePrice(2, 3500) == 0);
        TestTrue(TEXT("paint names"), FString(DemonShop::PaintName(0)) == TEXT("CRIMSON") && FString(DemonShop::PaintName(4)) == TEXT("NEON GREEN") && FString(DemonShop::PaintName(5)) == TEXT("CRIMSON"));
        TestEqual(TEXT("respray price"), DemonShop::ResprayPrice, 800);
        FDemonVehicleState Stock;
        Stock.Step(1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        FDemonVehicleState Tuned;
        Tuned.MaxSpeedScale = 1.24f; Tuned.AccelScale = 1.40f; Tuned.SteerScale = 1.20f;
        Tuned.Step(1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        TestTrue(TEXT("engine tune accelerates faster"), Tuned.Speed > Stock.Speed);
        // Mission replay rules.
        TestTrue(TEXT("replay ranks"), FString(DemonReplay::RankForSeconds(45.0f)) == TEXT("S") && FString(DemonReplay::RankForSeconds(120.0f)) == TEXT("A") && FString(DemonReplay::RankForSeconds(240.0f)) == TEXT("B") && FString(DemonReplay::RankForSeconds(500.0f)) == TEXT("C"));
        TestTrue(TEXT("replay rewards 50 percent"), DemonReplay::RewardMoney(5000) == 2500 && DemonReplay::RewardXP(200) == 100);
        TestTrue(TEXT("replay time format"), DemonReplay::FormatTime(47.5f) == TEXT("47.5s") && DemonReplay::FormatTime(75.2f) == TEXT("1:15.2"));
    }
    // v3 progression fields round-trip.
    {
        const FString Dir = FPaths::ProjectSavedDir() / TEXT("DemonsProgressionTest");
        IFileManager& FM = IFileManager::Get();
        FM.DeleteDirectory(*Dir, false, true);
        FM.MakeDirectory(*Dir, true);
        const FString Path = Dir / TEXT("Progress.json");
        FDemonCampaign C;
        C.LoadChapters();
        C.Money = 1234;
        C.OwnedWeaponMask = 0xD;   // pistol + shotgun + rifle, SMG not owned
        C.EquippedWeapon = 2;
        C.WeaponAmmo = {9, 0, 4, 3};
        C.WeaponReserve = {44, 0, 17, 12};
        C.VitalLevel = 1;
        C.bOwnsGarage = true;
        C.SavedArmor = 70.0f;
        C.SideJobsCompleted = 7;
        C.CollectiblesFound = {TEXT("1.0"), TEXT("3.1"), TEXT("8.0")};
        C.VehicleEngineLevel = 2;
        C.VehicleHandlingLevel = 1;
        C.VehicleArmorLevel = 2;
        C.VehiclePaint = 3;
        C.MissionBestSeconds.Add(TEXT("1.1"), 47.5f);
        C.MissionBestRanks.Add(TEXT("1.1"), TEXT("S"));
        C.OwnedProperties = {0, 2};
        TestTrue(TEXT("progression save writes"), SaveDemonToFile(Path, C));
        FDemonCampaign L;
        L.LoadChapters();
        TestTrue(TEXT("progression save loads"), LoadDemonFromFile(Path, L));
        TestEqual(TEXT("progression: money restored"), L.Money, 1234);
        TestEqual(TEXT("progression: owned mask restored"), L.OwnedWeaponMask, 0xD);
        TestEqual(TEXT("progression: equipped restored"), L.EquippedWeapon, 2);
        TestTrue(TEXT("progression: ammo restored"), L.WeaponAmmo.Num() == 4 && L.WeaponAmmo[0] == 9 && L.WeaponAmmo[2] == 4 && L.WeaponAmmo[3] == 3 && L.WeaponAmmo[1] == 0);
        TestTrue(TEXT("progression: reserve restored"), L.WeaponReserve.Num() == 4 && L.WeaponReserve[0] == 44 && L.WeaponReserve[2] == 17 && L.WeaponReserve[3] == 12 && L.WeaponReserve[1] == 0);
        TestEqual(TEXT("progression: vital restored"), L.VitalLevel, 1);
        TestTrue(TEXT("progression: garage restored"), L.bOwnsGarage);
        TestTrue(TEXT("progression: armor restored"), FMath::IsNearlyEqual(L.SavedArmor, 70.0f, 0.01f));
        TestEqual(TEXT("progression: side jobs completed restored"), L.SideJobsCompleted, 7);
        TestTrue(TEXT("progression: collectibles restored"), L.CollectiblesFound.Num() == 3 && L.CollectiblesFound.Contains(TEXT("1.0")) && L.CollectiblesFound.Contains(TEXT("3.1")) && L.CollectiblesFound.Contains(TEXT("8.0")));
        TestTrue(TEXT("progression: vehicle tuning restored"), L.VehicleEngineLevel == 2 && L.VehicleHandlingLevel == 1 && L.VehicleArmorLevel == 2 && L.VehiclePaint == 3);
        TestTrue(TEXT("progression: mission records restored"), L.MissionBestSeconds.Contains(TEXT("1.1")) && FMath::IsNearlyEqual(L.MissionBestSeconds[TEXT("1.1")], 47.5f, 0.01f) && L.MissionBestRanks.Contains(TEXT("1.1")) && L.MissionBestRanks[TEXT("1.1")] == TEXT("S"));
        TestTrue(TEXT("progression: properties restored"), L.OwnedProperties.Num() == 2 && L.OwnedProperties[0] == 0 && L.OwnedProperties[1] == 2);
        FM.DeleteDirectory(*Dir, false, true);
    }
    // Atomic save, backup rotation, corrupt-primary fallback and non-clobber.
    {
        const FString Dir = FPaths::ProjectSavedDir() / TEXT("DemonsPersistenceTest");
        IFileManager& FM = IFileManager::Get();
        FM.DeleteDirectory(*Dir, false, true);
        FM.MakeDirectory(*Dir, true);
        const FString Path = Dir / TEXT("DemonsSave.json");
        const FString Bak = Path + TEXT(".bak");
        const FString Tmp = Path + TEXT(".tmp");

        FDemonCampaign Missing;
        Missing.LoadChapters();
        bool bUsed = false, bCorrupt = false;
        TestFalse(TEXT("missing save returns false"), LoadDemonFromFile(Path, Missing, &bUsed, &bCorrupt));
        TestFalse(TEXT("missing save is not corrupt"), bCorrupt);

        FDemonCampaign A;
        A.LoadChapters();
        A.Money = 111; A.XP = 11; A.UnlockedChapter = 2; A.CurrentChapter = 1;
        A.CompletedMissions.Add(TEXT("1.1"));
        TestTrue(TEXT("atomic save A"), SaveDemonToFile(Path, A));
        TestFalse(TEXT("no temp file left after save"), FM.FileExists(*Tmp));
        TestFalse(TEXT("no backup on first save"), FM.FileExists(*Bak));

        FDemonCampaign B;
        B.LoadChapters();
        B.Money = 222; B.XP = 22; B.UnlockedChapter = 3; B.CurrentChapter = 2;
        B.CompletedMissions.Add(TEXT("1.1")); B.CompletedMissions.Add(TEXT("2.1"));
        TestTrue(TEXT("atomic save B"), SaveDemonToFile(Path, B));
        TestTrue(TEXT("backup created on second save"), FM.FileExists(*Bak));

        FDemonCampaign LoadB;
        LoadB.LoadChapters();
        TestTrue(TEXT("primary loads after second save"), LoadDemonFromFile(Path, LoadB));
        TestEqual(TEXT("primary holds B money"), LoadB.Money, 222);
        TestEqual(TEXT("primary holds B unlocks"), LoadB.UnlockedChapter, 3);
        FDemonCampaign LoadBak;
        LoadBak.LoadChapters();
        TestTrue(TEXT("backup loads"), LoadDemonFromFile(Bak, LoadBak));
        TestEqual(TEXT("backup holds previous A money"), LoadBak.Money, 111);
        TestEqual(TEXT("backup holds previous A unlocks"), LoadBak.UnlockedChapter, 2);

        TestTrue(TEXT("truncated primary written"),
                 FFileHelper::SaveStringToFile(TEXT("{\"money\": 999"), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
        FDemonCampaign Recovered;
        Recovered.LoadChapters();
        bUsed = false; bCorrupt = false;
        TestTrue(TEXT("corrupt primary falls back to backup"), LoadDemonFromFile(Path, Recovered, &bUsed, &bCorrupt));
        TestTrue(TEXT("recovery reports backup used"), bUsed);
        TestTrue(TEXT("recovery reports corrupt primary"), bCorrupt);
        TestEqual(TEXT("recovered money comes from backup A"), Recovered.Money, 111);
        TestTrue(TEXT("recovered missions come from backup"), Recovered.CompletedMissions.Num() == 1 && Recovered.CompletedMissions.Contains(TEXT("1.1")));

        FDemonCampaign C;
        C.LoadChapters();
        C.Money = 333; C.XP = 33; C.UnlockedChapter = 4; C.CurrentChapter = 3;
        C.CompletedMissions.Add(TEXT("1.1")); C.CompletedMissions.Add(TEXT("2.1")); C.CompletedMissions.Add(TEXT("3.1"));
        TestTrue(TEXT("save after corrupt primary succeeds"), SaveDemonToFile(Path, C));
        FDemonCampaign CheckC;
        CheckC.LoadChapters();
        TestTrue(TEXT("repaired primary loads"), LoadDemonFromFile(Path, CheckC));
        TestEqual(TEXT("repaired primary holds C money"), CheckC.Money, 333);
        FDemonCampaign CheckBak;
        CheckBak.LoadChapters();
        TestTrue(TEXT("backup still loads"), LoadDemonFromFile(Bak, CheckBak));
        TestEqual(TEXT("backup not overwritten by save over corrupt primary"), CheckBak.Money, 111);

        FM.DeleteDirectory(*Dir, false, true);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDemonSimTest, "Demons.Sim",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDemonSimTest::RunTest(const FString& Parameters)
{
    // --- Vehicle ---
    FDemonVehicleState V;
    for (int32 i = 0; i < 120; ++i)
    {
        V.Step(1.0f, 0.0f, 0.0f, 0.0f, 1.0f / 60.0f); // 2 s full throttle
    }
    TestTrue(TEXT("vehicle accelerates"), V.Speed > 1500.0f);
    TestTrue(TEXT("vehicle moves forward"), V.Pos.X > 500.0f);
    TestTrue(TEXT("vehicle speed capped"), V.Speed <= 2001.0f);

    const float Yaw0 = V.YawDeg;
    for (int32 i = 0; i < 30; ++i)
    {
        V.Step(1.0f, 1.0f, 0.0f, 0.0f, 1.0f / 60.0f);
    }
    TestTrue(TEXT("steering changes yaw"),
             FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw0, V.YawDeg)) > 1.0f);

    for (int32 i = 0; i < 300; ++i)
    {
        V.Step(0.0f, 0.0f, 1.0f, 0.0f, 1.0f / 60.0f);
    }
    TestTrue(TEXT("brake stops the car"), FMath::Abs(V.Speed) < 1.0f);

    FDemonVehicleState Edge;
    Edge.Pos = FVector2D(DemonWorld::HalfMapCm - 100.0f, 0.0f);
    Edge.YawDeg = 0.0f;
    Edge.Speed = 2000.0f;
    for (int32 i = 0; i < 120; ++i)
    {
        Edge.Step(1.0f, 0.0f, 0.0f, 0.0f, 1.0f / 60.0f);
    }
    TestTrue(TEXT("vehicle clamped to world box"), Edge.Pos.X <= DemonWorld::HalfMapCm + 0.01f);

    // --- NPC behaviour ---
    const FVector2D Me(0.0f, 0.0f);
    TestTrue(TEXT("civilian chases nearby player"),
             ChooseNPCBehavior(Me, FVector2D(1000.0f, 0.0f), EDemonBehavior::Idle) == EDemonBehavior::Chase);
    TestTrue(TEXT("civilian idles far from player"),
             ChooseNPCBehavior(Me, FVector2D(100000.0f, 0.0f), EDemonBehavior::Idle) == EDemonBehavior::Idle);
    TestTrue(TEXT("yakuza engages in combat range"),
             ChooseNPCBehavior(Me, FVector2D(200.0f, 0.0f), EDemonBehavior::YakuzaCombat) == EDemonBehavior::Combat);
    TestTrue(TEXT("yakuza chases mid range"),
             ChooseNPCBehavior(Me, FVector2D(2000.0f, 0.0f), EDemonBehavior::YakuzaCombat) == EDemonBehavior::Chase);
    TestTrue(TEXT("yakuza wanders when player far"),
             ChooseNPCBehavior(Me, FVector2D(100000.0f, 0.0f), EDemonBehavior::YakuzaCombat) == EDemonBehavior::Wander);

    const FVector2D Moved = StepNPCMove(Me, FVector2D(1000.0f, 0.0f), 300.0f, 1.0f);
    TestTrue(TEXT("NPC moves toward target"), Moved.X > 0.0f && Moved.X <= 300.0f + 0.01f);

    // --- Mission tracker: every objective type ---
    {
        FDemonMission M; M.Type = TEXT("reach_location"); M.Count = 1;
        FDemonMissionTracker T; T.Configure(M);
        TestFalse(TEXT("reach not complete far"), T.Update(0.1f, FVector2D(5000, 0), FVector2D(0, 0), false, 0));
        TestTrue(TEXT("reach completes in range"), T.Update(0.1f, FVector2D(100, 0), FVector2D(0, 0), false, 0));
    }
    {
        FDemonMission DV; DV.Type = TEXT("deliver_vehicle"); DV.Count = 1;
        DV.TargetKm = FVector2D(0.1f, 0.1f);
        FDemonMissionTracker DT; DT.Configure(DV);
        const FVector2D Mark(10000.0f, 10000.0f);
        TestFalse(TEXT("deliver_vehicle not complete on foot"), DT.Update(0.1f, Mark, Mark, false, 0, false));
        TestTrue(TEXT("deliver_vehicle completes while driving"), DT.Update(0.1f, Mark, Mark, false, 0, true));
    }
    {
        FDemonMission GI; GI.Type = TEXT("gather_intel"); GI.Count = 3;
        GI.TargetKm = FVector2D(0.0f, 0.0f);
        GI.CheckpointsKm = {FVector2D(0.0f, 0.0f), FVector2D(0.02f, 0.0f), FVector2D(0.0f, 0.03f)};
        FDemonMissionTracker GT; GT.Configure(GI);
        TestEqual(TEXT("gather_intel loads 3 data nodes"), GT.Checkpoints.Num(), 3);
        TestTrue(TEXT("gather_intel next point is first node"), GT.NextGatherPoint().Equals(FVector2D(0.0f, 0.0f), 0.1f));
        TestFalse(TEXT("gather node 1 not complete"), GT.Update(0.1f, FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), false, 0));
        TestEqual(TEXT("gather node 1 progress"), GT.Progress, 1);
        TestTrue(TEXT("gather next point moves to node 2"), GT.NextGatherPoint().Equals(FVector2D(2000.0f, 0.0f), 1.0f));
        TestFalse(TEXT("gather node 2 not complete"), GT.Update(0.1f, FVector2D(2000.0f, 0.0f), FVector2D(0.0f, 0.0f), false, 0));
        TestEqual(TEXT("gather node 2 progress"), GT.Progress, 2);
        TestTrue(TEXT("gather completes on final node"), GT.Update(0.1f, FVector2D(0.0f, 3000.0f), FVector2D(0.0f, 0.0f), false, 0));
        TestEqual(TEXT("gather final progress"), GT.Progress, 3);
    }
    {
        FDemonMission H; H.Type = TEXT("hack_terminal"); H.Count = 3;
        FDemonMissionTracker HT; HT.Configure(H);
        TestFalse(TEXT("hack needs interact"), HT.Update(0.1f, FVector2D(10, 0), FVector2D(0, 0), false, 0));
        TestFalse(TEXT("hack 1/3"), HT.Update(0.1f, FVector2D(10, 0), FVector2D(0, 0), true, 0));
        TestFalse(TEXT("hack 2/3"), HT.Update(0.1f, FVector2D(10, 0), FVector2D(0, 0), true, 0));
        TestTrue(TEXT("hack 3/3 completes"), HT.Update(0.1f, FVector2D(10, 0), FVector2D(0, 0), true, 0));
    }
    {
        FDemonMission E; E.Type = TEXT("defeat_enemies"); E.Count = 5;
        FDemonMissionTracker ET; ET.Configure(E);
        TestFalse(TEXT("enemies 2/5 not done"), ET.Update(0.1f, FVector2D(0, 0), FVector2D(0, 0), false, 2));
        TestTrue(TEXT("enemies 5/5 done"), ET.Update(0.1f, FVector2D(0, 0), FVector2D(0, 0), false, 3));
    }
    {
        FDemonMission D; D.Type = TEXT("defend_area"); D.Count = 10;
        FDemonMissionTracker DT; DT.Configure(D);
        bool bDone = false;
        for (int32 i = 0; i < 600 && !bDone; ++i)
        {
            bDone = DT.Update(1.0f / 60.0f, FVector2D(100, 0), FVector2D(0, 0), false, 0);
        }
        TestTrue(TEXT("defend area completes after hold"), bDone);
    }
    {
        FDemonMission S; S.Type = TEXT("escape_timer"); S.Count = 1;
        FDemonMissionTracker ST; ST.Configure(S);
        TestTrue(TEXT("escape completes on reaching marker"), ST.Update(0.5f, FVector2D(10, 0), FVector2D(0, 0), false, 0));
    }
    {
        FDemonMission R; R.Type = TEXT("race"); R.Count = 3;
        FDemonMissionTracker RT; RT.Configure(R);
        const FVector2D Mk(1000.0f, 1000.0f);
        TestFalse(TEXT("race cp0"), RT.Update(0.1f, Mk, Mk, false, 0));
        TestFalse(TEXT("race cp1"), RT.Update(0.1f, Mk + FVector2D(40000.0f, 0.0f), Mk, false, 0));
        TestFalse(TEXT("race cp2"), RT.Update(0.1f, Mk + FVector2D(0.0f, 40000.0f), Mk, false, 0));
        TestTrue(TEXT("race completes after all checkpoints"), RT.Update(0.1f, Mk, Mk, false, 0));
    }

    // --- Combat damage model ---
    {
        float Health = 100.0f, Armor = 50.0f;
        ApplyDemonDamage(Health, Armor, 20.0f);
        TestTrue(TEXT("armor absorbs 60% of damage"),
                 FMath::IsNearlyEqual(Armor, 38.0f) && FMath::IsNearlyEqual(Health, 92.0f));
        ApplyDemonDamage(Health, Armor, 200.0f);
        TestTrue(TEXT("lethal damage drops health <= 0"), Health <= 0.0f);
        TestTrue(TEXT("easy difficulty reduces incoming damage"),
                 DemonDifficultyDamageScale(0) < DemonDifficultyDamageScale(1));
        TestTrue(TEXT("hard difficulty increases incoming damage"),
                 DemonDifficultyDamageScale(2) > DemonDifficultyDamageScale(1));
        TestTrue(TEXT("hard difficulty raises enemy accuracy"),
                 DemonDifficultyAccuracyScale(2) > DemonDifficultyAccuracyScale(0));
    }

    // --- Controls remapping + display option helpers ---
    {
        TArray<FKey> Bindings = DemonInput::DefaultBindings();
        TestEqual(TEXT("controls: one binding per action"), Bindings.Num(), DemonInput::ActionCount);
        TestTrue(TEXT("controls: default forward is W"), Bindings[DemonInput::Forward] == EKeys::W);
        TestTrue(TEXT("controls: default fire is LMB"), Bindings[DemonInput::Fire] == EKeys::LeftMouseButton);
        int32 SwappedWith = INDEX_NONE;
        TestTrue(TEXT("controls: rebind fire to R"), DemonInput::RebindAction(Bindings, DemonInput::Fire, EKeys::R, SwappedWith));
        TestEqual(TEXT("controls: conflicting reload swapped"), SwappedWith, (int32)DemonInput::Reload);
        TestTrue(TEXT("controls: fire now R"), Bindings[DemonInput::Fire] == EKeys::R);
        TestTrue(TEXT("controls: reload now LMB"), Bindings[DemonInput::Reload] == EKeys::LeftMouseButton);
        TestFalse(TEXT("controls: escape is reserved"), DemonInput::RebindAction(Bindings, DemonInput::Aim, EKeys::Escape, SwappedWith));
        TestTrue(TEXT("controls: rejected rebind keeps aim"), Bindings[DemonInput::Aim] == EKeys::RightMouseButton);
        TestFalse(TEXT("controls: axis keys rejected"), DemonInput::IsBindableKey(EKeys::MouseX));
        TestTrue(TEXT("controls: key labels are short"), DemonInput::KeyLabel(EKeys::LeftMouseButton) == TEXT("LMB"));
        DemonInput::ResetBindings(Bindings);
        TestTrue(TEXT("controls: reset restores defaults"), Bindings[DemonInput::Fire] == EKeys::LeftMouseButton &&
                                                               Bindings[DemonInput::Reload] == EKeys::R);
        TestEqual(TEXT("display: five resolutions"), DemonDisplay::ResolutionCount, 5);
        TestTrue(TEXT("display: default resolution is 1600x900"), DemonDisplay::ResolutionAt(1) == FIntPoint(1600, 900));
        TestTrue(TEXT("display: window mode labels"), FString(DemonDisplay::WindowModeLabel(1)) == TEXT("BORDERLESS"));
        TestTrue(TEXT("display: quality labels"), FString(DemonDisplay::QualityLabel(3)) == TEXT("EPIC"));
        // Gamepad remapping + accessibility helpers.
        TArray<FKey> Pad = DemonInput::DefaultGamepadBindings();
        TestEqual(TEXT("gamepad: one binding per action"), Pad.Num(), DemonInput::ActionCount);
        TestTrue(TEXT("gamepad: default jump is A"), Pad[DemonInput::Jump] == EKeys::Gamepad_FaceButton_Bottom);
        TestTrue(TEXT("gamepad: rebind fire to Y"),
                 DemonInput::RebindGamepadAction(Pad, DemonInput::Fire, EKeys::Gamepad_FaceButton_Top, SwappedWith));
        TestEqual(TEXT("gamepad: reload swapped"), SwappedWith, (int32)DemonInput::Reload);
        TestTrue(TEXT("gamepad: fire now Y and reload RT"),
                 Pad[DemonInput::Fire] == EKeys::Gamepad_FaceButton_Top &&
                 Pad[DemonInput::Reload] == EKeys::Gamepad_RightTrigger);
        TestFalse(TEXT("gamepad: keyboard key rejected"), DemonInput::RebindGamepadAction(Pad, DemonInput::Aim, EKeys::G, SwappedWith));
        TestFalse(TEXT("gamepad: analog axis rejected"), DemonInput::IsBindableGamepadKey(EKeys::Gamepad_LeftX));
        TestTrue(TEXT("gamepad: trigger button accepted"), DemonInput::IsBindableGamepadKey(EKeys::Gamepad_LeftTrigger));
        TestTrue(TEXT("gamepad: labels short"), DemonInput::KeyLabel(EKeys::Gamepad_FaceButton_Bottom) == TEXT("PAD A"));
        DemonInput::ResetGamepadBindings(Pad);
        TestTrue(TEXT("gamepad: reset restores fire RT"), Pad[DemonInput::Fire] == EKeys::Gamepad_RightTrigger);
        {
            const FLinearColor Red(1.0f, 0.0f, 0.0f, 1.0f);
            TestTrue(TEXT("accessibility: colorblind off leaves color"), DemonAccessibility::AdjustColor(Red, 0) == Red);
            const FLinearColor Fixed = DemonAccessibility::AdjustColor(Red, 1);
            TestTrue(TEXT("accessibility: colorblind mode remaps color"), !FMath::IsNearlyEqual(Fixed.R, Red.R) ||
                                                                        !FMath::IsNearlyEqual(Fixed.G, Red.G) ||
                                                                        !FMath::IsNearlyEqual(Fixed.B, Red.B));
            TestTrue(TEXT("accessibility: labels populated"), FString(DemonAccessibility::ColorblindLabel(2)) == TEXT("PROTANOPIA"));
        }
    }

    // --- Explicit (data-driven) race checkpoints ---
    {
        FDemonMission RC; RC.Type = TEXT("race"); RC.Count = 2;
        RC.CheckpointsKm.Add(FVector2D(0.0f, 0.0f));
        RC.CheckpointsKm.Add(FVector2D(0.1f, 0.0f));
        FDemonMissionTracker RCT; RCT.Configure(RC);
        TestTrue(TEXT("explicit race checkpoints converted to cm"),
                 RCT.Checkpoints.Num() == 2 && FMath::IsNearlyEqual(RCT.Checkpoints[1].X, 10000.0f, 0.01f));
        TestFalse(TEXT("custom race cp0"), RCT.Update(0.1f, FVector2D(0, 0), FVector2D(0, 0), false, 0));
        TestTrue(TEXT("custom race completes at last checkpoint"),
                 RCT.Update(0.1f, FVector2D(10000.0f, 0.0f), FVector2D(0, 0), false, 0));
    }

    // --- Nav grid A* ---
    {
        FDemonNavGrid Grid; Grid.Build(8, 8, 800.0f);
        for (int32 y = 0; y < 7; ++y) Grid.SetBlocked(4, y, true);
        TArray<FVector2D> Path;
        const bool bFound = Grid.FindPath(FVector2D(-700.0f, -700.0f), FVector2D(700.0f, -700.0f), Path);
        TestTrue(TEXT("nav: finds path around wall"), bFound && Path.Num() >= 2);
        bool bClear = bFound;
        for (const FVector2D& P : Path)
        {
            int32 Cx, Cy; Grid.WorldToCell(P, Cx, Cy);
            if (Grid.IsBlockedCell(Cx, Cy)) bClear = false;
        }
        TestTrue(TEXT("nav: path waypoints are in open cells"), bClear);
        FVector2D Prev(-700.0f, -700.0f); float Len = 0.0f;
        for (const FVector2D& P : Path) { Len += FVector2D::Distance(Prev, P); Prev = P; }
        TestTrue(TEXT("nav: detour longer than straight line"), Len > 1400.5f);
        for (int32 y = 0; y < 8; ++y) Grid.SetBlocked(4, y, true);
        TArray<FVector2D> None;
        TestFalse(TEXT("nav: no path through a full wall"),
                  Grid.FindPath(FVector2D(-700.0f, -700.0f), FVector2D(700.0f, -700.0f), None));
        FDemonNavGrid Open; Open.Build(8, 8, 800.0f);
        TArray<FVector2D> Straight;
        TestTrue(TEXT("nav: open grid finds path"),
                 Open.FindPath(FVector2D(-700.0f, -700.0f), FVector2D(700.0f, -700.0f), Straight));
    }

    // --- Pistol state ---
    {
        FDemonWeaponState W;
        TestTrue(TEXT("weapon fires with ammo"), W.Fire());
        TestFalse(TEXT("weapon respects fire cooldown"), W.Fire());
        for (int32 i = 0; i < 12; ++i) { W.Tick(0.2f); W.Fire(); }
        TestEqual(TEXT("magazine empties after 12 shots"), W.Ammo, 0);
        TestFalse(TEXT("empty weapon cannot fire"), W.Fire());
        TestTrue(TEXT("reload starts"), W.StartReload());
        W.Tick(1.3f);
        TestTrue(TEXT("reload refills magazine"), W.Ammo == 12 && W.Reserve == 48 && !W.bReloading);
    }

    // --- Gameplay depth: four-weapon arsenal + archetype combat specs ---
    {
        TestEqual(TEXT("four weapon slots"), DemonWeaponCount(), 4);
        const FDemonWeaponSpec PistolSpec = GetDemonWeaponSpec(0);
        const FDemonWeaponSpec SmgSpec = GetDemonWeaponSpec(1);
        const FDemonWeaponSpec ShotgunSpec = GetDemonWeaponSpec(2);
        const FDemonWeaponSpec RifleSpec = GetDemonWeaponSpec(3);
        TestTrue(TEXT("SMG is automatic with a large magazine"), SmgSpec.bAuto && SmgSpec.MagSize >= 30);
        TestTrue(TEXT("shotgun fires multiple pellets"), ShotgunSpec.Pellets >= 7);
        TestTrue(TEXT("shotgun burst damage beats rifle per trigger pull"),
                 ShotgunSpec.Pellets * ShotgunSpec.Damage > RifleSpec.Damage);
        TestTrue(TEXT("rifle is the long-range weapon"),
                 RifleSpec.MaxRange > PistolSpec.MaxRange && RifleSpec.MaxRange > ShotgunSpec.MaxRange);

        FDemonWeaponState Sw;
        InitDemonWeaponState(Sw, ShotgunSpec);
        TestTrue(TEXT("shotgun starts full"), Sw.Ammo == ShotgunSpec.MagSize && Sw.Reserve == ShotgunSpec.StartReserve);
        TestTrue(TEXT("shotgun fires once"), Sw.Fire() && Sw.Ammo == ShotgunSpec.MagSize - 1);
        const int32 Added = DemonWeaponAddAmmo(Sw, ShotgunSpec, 999);
        TestTrue(TEXT("ammo resupply is clamped to max reserve"),
                 Sw.Reserve == ShotgunSpec.MaxReserve && Added == ShotgunSpec.MaxReserve - ShotgunSpec.StartReserve);

        const FDemonEnemySpec Yakuza = GetDemonEnemySpec(TEXT("yakuza"));
        const FDemonEnemySpec Racer = GetDemonEnemySpec(TEXT("racer"));
        const FDemonEnemySpec Spy = GetDemonEnemySpec(TEXT("corporate_spy"));
        const FDemonEnemySpec Boss = GetDemonEnemySpec(TEXT("final_boss"));
        TestTrue(TEXT("yakuza is ranged"), Yakuza.bRanged && Yakuza.RangedRange > 1500.0f);
        TestTrue(TEXT("corporate spy outranges yakuza"), Spy.bRanged && Spy.RangedRange > Yakuza.RangedRange);
        TestTrue(TEXT("racer is fast melee"), !Racer.bRanged && Racer.MoveSpeed > Yakuza.MoveSpeed);
        TestTrue(TEXT("final boss has a large health pool"), Boss.MaxHealth >= 400.0f && Boss.bRanged);

        TestTrue(TEXT("hostile archetype classification"),
                 DemonArchetypeIsHostile(TEXT("yakuza")) && DemonArchetypeIsHostile(TEXT("final_boss")) &&
                 !DemonArchetypeIsHostile(TEXT("civilian")) && DemonArchetypeIsPassive(TEXT("civilian")));

        const float Stationary = DemonNpcHitChance(0.62f, 900.0f, 1900.0f, 0.0f, false);
        const float Moving = DemonNpcHitChance(0.62f, 900.0f, 1900.0f, 780.0f, false);
        const float Distant = DemonNpcHitChance(0.62f, 1800.0f, 1900.0f, 0.0f, false);
        const float Enraged = DemonNpcHitChance(0.62f, 900.0f, 1900.0f, 0.0f, true);
        TestTrue(TEXT("moving player is harder to hit"), Moving < Stationary);
        TestTrue(TEXT("distance lowers hit chance"), Distant < Stationary);
        TestTrue(TEXT("enraged boss is more accurate"), Enraged > Stationary);
        TestTrue(TEXT("hit chance stays bounded"), Stationary >= 0.08f && Stationary <= 0.95f);
    }

    // --- Lateral grip model ---
    {
        const FVector2D Vel(1000.0f, 1000.0f);
        const FVector2D Gripped = DemonGripVelocity(Vel, 0.0f, 0.9f);
        TestTrue(TEXT("grip keeps forward speed"), FMath::IsNearlyEqual(Gripped.X, 1000.0f));
        TestTrue(TEXT("grip damps lateral speed"), FMath::IsNearlyEqual(Gripped.Y, 100.0f, 0.01f));
        const FVector2D Slide = DemonGripVelocity(Vel, 0.0f, 0.06f);
        TestTrue(TEXT("handbrake retains lateral slide"), Slide.Y > 900.0f);
    }
    return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDemonMapTest, "Demons.Map",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDemonMapTest::RunTest(const FString& Parameters)
{
    UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(TEXT("/Game/Maps/MainMap"));
    TestNotNull(TEXT("MainMap loads"), World);
    if (!World)
    {
        return false;
    }

    int32 Chapters = 0, Missions = 0, Vehicles = 0, Npcs = 0, PlayerStarts = 0,
          Buildings = 0, WorldActors = 0, CollisionFloors = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* A = *It;
        if (!A)
        {
            continue;
        }
        const FString Label = A->GetActorLabel();
        if (Label.StartsWith(TEXT("Chapter_"))) { ++Chapters; }
        else if (Label.StartsWith(TEXT("Mission_"))) { ++Missions; }
        else if (Label.StartsWith(TEXT("Vehicle_"))) { ++Vehicles; }
        else if (Label.StartsWith(TEXT("NPC_"))) { ++Npcs; }
        else if (Label.StartsWith(TEXT("Building_"))) { ++Buildings; }
        else if (Label.StartsWith(TEXT("World_"))) { ++WorldActors; if (Label.StartsWith(TEXT("World_CollisionFloor"))) { ++CollisionFloors; } }
        else if (Label.StartsWith(TEXT("PlayerStart"))) { ++PlayerStarts; }
    }
    TestTrue(TEXT(">= 8 chapter markers in MainMap"), Chapters >= 8);
    TestTrue(TEXT(">= 28 mission markers in MainMap"), Missions >= 28);
    TestTrue(TEXT(">= 16 vehicle actors in MainMap"), Vehicles >= 16);
    TestTrue(TEXT(">= 24 NPC actors in MainMap"), Npcs >= 24);
    TestTrue(TEXT(">= 180 building actors in MainMap"), Buildings >= 180);
    TestTrue(TEXT(">= 90 world actors in MainMap"), WorldActors >= 90);
    TestTrue(TEXT("collision floor present"), CollisionFloors >= 1);
    TestTrue(TEXT("PlayerStart present"), PlayerStarts >= 1);
    return true;
}
#endif

#endif // WITH_DEV_AUTOMATION_TESTS

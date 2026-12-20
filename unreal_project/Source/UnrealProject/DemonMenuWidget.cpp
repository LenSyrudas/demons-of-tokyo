#include "DemonMenuWidget.h"
#include "DemonGameMode.h"
#include "DemonCharacter.h"
#include "DemonGameState.h"
#include "DemonMenu.h"
#include "DemonTypes.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Styling/CoreStyle.h"

bool SDemonMenuWidget::IsSlateScreen(int32 Screen)
{
    return Screen == DemonMenu::Pause || Screen == DemonMenu::Title || Screen == DemonMenu::SaveSlots ||
           Screen == DemonMenu::Shop || Screen == DemonMenu::SideJobs || Screen == DemonMenu::Missions ||
           Screen == DemonMenu::Properties;
}

void SDemonMenuWidget::Construct(const FArguments& InArgs)
{
    GameState = InArgs._GameState;
    GameMode = InArgs._GameMode;
    SetVisibility(TAttribute<EVisibility>::CreateLambda([this]()
    {
        const ADemonGameState* GS = GameState.Get();
        return (GS && IsSlateScreen(GS->MenuScreen)) ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    ChildSlot
    [
        BuildContent()
    ];
}

void SDemonMenuWidget::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
    SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
    ADemonGameState* GS = GameState.Get();
    if (!GS)
    {
        return;
    }
    GS->bSlateMenuActive = IsSlateScreen(GS->MenuScreen);
    if (!GS->bSlateMenuActive)
    {
        return;
    }
    const FDemonCampaign& C = GS->Campaign;
    const float NowReal = GS->GetWorld() ? GS->GetWorld()->GetRealTimeSeconds() : 0.0f;
    const int32 NoticeTicks = FMath::CeilToInt(FMath::Max(0.0f, GS->MenuNoticeUntil - NowReal) * 4.0f);
    const FString Key = FString::Printf(TEXT("%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%s|%d"),
                                        GS->MenuScreen, GS->MenuIndex, C.Money, C.OwnedProperties.Num(),
                                        C.CompletedMissions.Num(), C.CollectiblesFound.Num(),
                                        GS->ActiveSaveSlot, C.bOwnsGarage ? 1 : 0,
                                        GS->bUsingGamepad ? 1 : 0, NoticeTicks, *GS->MenuNotice,
                                        C.CompletedMissions.Num() > 0 ? C.MissionBestSeconds.Num() : 0);
    if (Key != CachedKey)
    {
        CachedKey = Key;
        ChildSlot.DetachWidget();
        ChildSlot
        [
            BuildContent()
        ];
    }
}

TSharedRef<SWidget> SDemonMenuWidget::BuildContent()
{
    ADemonGameState* GS = GameState.Get();
    if (!GS)
    {
        return SNew(SSpacer);
    }
    const FDemonCampaign& C = GS->Campaign;
    const int32 Screen = GS->MenuScreen;
    FString Title = TEXT("PAUSED");
    FString Subtitle = TEXT("DEMONS OF TOKYO");
    TArray<FString> Labels;
    TArray<FString> Values;
    TArray<bool> OwnedRows;
    const bool bCompact = Screen == DemonMenu::Shop;

    if (Screen == DemonMenu::Pause)
    {
        Labels = {TEXT("RESUME"), TEXT("CITY MAP"), TEXT("SETTINGS"), TEXT("CONTROLS"), TEXT("BLACK MARKET"),
                  TEXT("SIDE JOBS"), TEXT("MISSION REPLAY"), TEXT("PROPERTIES"), TEXT("SAVE GAME"), TEXT("QUIT TO DESKTOP")};
        Values.Init(FString(), Labels.Num());
    }
    else if (Screen == DemonMenu::Title)
    {
        Title = TEXT("DEMONS OF TOKYO");
        Subtitle = FString::Printf(TEXT("NEO-KYOTO OPEN WORLD  -  SLOT %d  -  v1.27.0"), GS->ActiveSaveSlot);
        const int32 SlotIdx = FMath::Clamp(GS->ActiveSaveSlot, 1, 3) - 1;
        const bool bHasSave = GS->SaveSlotSummaries[SlotIdx] != TEXT("EMPTY");
        Labels = {TEXT("CONTINUE"), TEXT("NEW GAME"), TEXT("SAVE SLOTS"), TEXT("SETTINGS"), TEXT("CONTROLS"), TEXT("QUIT TO DESKTOP")};
        Values.Init(FString(), 6);
        Values[0] = FString::Printf(TEXT("SLOT %d  %s"), GS->ActiveSaveSlot, bHasSave ? TEXT("SAVED") : TEXT("EMPTY"));
        Values[1] = FString::Printf(TEXT("SLOT %d"), GS->ActiveSaveSlot);
        Values[2] = TEXT("3 SLOTS");
    }
    else if (Screen == DemonMenu::SaveSlots)
    {
        Title = TEXT("SAVE SLOTS");
        Subtitle = TEXT("SELECT A SLOT TO LOAD OR START A NEW GAME");
        Labels = {TEXT("SLOT 1"), TEXT("SLOT 2"), TEXT("SLOT 3"), TEXT("BACK")};
        for (int32 i = 0; i < 3; ++i)
        {
            const FString Summary = GS->SaveSlotSummaries[i];
            Values.Add((i + 1) == GS->ActiveSaveSlot ? FString::Printf(TEXT("ACTIVE  %s"), *Summary) : Summary);
        }
        Values.Add(FString());
    }
    else if (Screen == DemonMenu::Shop)
    {
        Title = TEXT("BLACK MARKET");
        int32 OwnedCount = 0;
        for (int32 i = 0; i < DemonWeaponCount(); ++i)
        {
            if (C.OwnedWeaponMask & (1 << i))
            {
                ++OwnedCount;
            }
        }
        Subtitle = FString::Printf(TEXT("CASH: $%d    WEAPONS: %d/4    VITAL: %d/2    CAR: E%d H%d A%d %s"),
                                   C.Money, OwnedCount, C.VitalLevel, C.VehicleEngineLevel,
                                   C.VehicleHandlingLevel, C.VehicleArmorLevel, DemonShop::PaintName(C.VehiclePaint));
        Labels = {TEXT("SMG"), TEXT("SHOTGUN"), TEXT("RIFLE"), TEXT("AMMO REFILL"), TEXT("ARMOR VEST"),
                  TEXT("TRAUMA KIT"), TEXT("VITAL UPGRADE"), TEXT("GARAGE PASS"), TEXT("REQUEST VEHICLE"),
                  TEXT("ENGINE TUNE"), TEXT("HANDLING KIT"), TEXT("ARMOR PLATING"), TEXT("RESPRAY"), TEXT("BACK")};
        auto Dollar = [](int32 Price) { return FString::Printf(TEXT("$%d"), Price); };
        const ADemonCharacter* StatsChar = nullptr;
        if (UWorld* W = GS->GetWorld())
        {
            if (APlayerController* PC = W->GetFirstPlayerController())
            {
                StatsChar = Cast<ADemonCharacter>(PC->GetPawn());
            }
        }
        Values.Add((C.OwnedWeaponMask & (1 << 1)) ? FString(TEXT("OWNED")) : Dollar(DemonShop::PriceForItem(DemonShop::BuySmg, C)));
        Values.Add((C.OwnedWeaponMask & (1 << 2)) ? FString(TEXT("OWNED")) : Dollar(DemonShop::PriceForItem(DemonShop::BuyShotgun, C)));
        Values.Add((C.OwnedWeaponMask & (1 << 3)) ? FString(TEXT("OWNED")) : Dollar(DemonShop::PriceForItem(DemonShop::BuyRifle, C)));
        Values.Add((StatsChar && StatsChar->IsAmmoFull()) ? FString(TEXT("FULL")) : Dollar(DemonShop::PriceForItem(DemonShop::AmmoRefill, C)));
        Values.Add((StatsChar && StatsChar->IsArmorFull()) ? FString(TEXT("FULL")) : Dollar(DemonShop::PriceForItem(DemonShop::ArmorRefill, C)));
        Values.Add((StatsChar && StatsChar->IsHealthFull()) ? FString(TEXT("FULL")) : Dollar(DemonShop::PriceForItem(DemonShop::TraumaKit, C)));
        Values.Add(C.VitalLevel >= DemonShop::MaxVitalLevel ? FString(TEXT("MAXED"))
            : FString::Printf(TEXT("$%d  RANK %d/2"), DemonShop::PriceForItem(DemonShop::VitalUpgrade, C), C.VitalLevel));
        Values.Add(C.bOwnsGarage ? FString(TEXT("OWNED")) : Dollar(DemonShop::PriceForItem(DemonShop::GaragePass, C)));
        Values.Add(!C.bOwnsGarage ? FString(TEXT("NEEDS GARAGE")) : Dollar(DemonShop::PriceForItem(DemonShop::RequestCar, C)));
        Values.Add(C.VehicleEngineLevel >= DemonShop::MaxVehicleLevel ? FString(TEXT("MAXED"))
            : FString::Printf(TEXT("$%d  RANK %d/2"), DemonShop::PriceForItem(DemonShop::EngineTune, C), C.VehicleEngineLevel));
        Values.Add(C.VehicleHandlingLevel >= DemonShop::MaxVehicleLevel ? FString(TEXT("MAXED"))
            : FString::Printf(TEXT("$%d  RANK %d/2"), DemonShop::PriceForItem(DemonShop::HandlingKit, C), C.VehicleHandlingLevel));
        Values.Add(C.VehicleArmorLevel >= DemonShop::MaxVehicleLevel ? FString(TEXT("MAXED"))
            : FString::Printf(TEXT("$%d  RANK %d/2"), DemonShop::PriceForItem(DemonShop::ArmorPlating, C), C.VehicleArmorLevel));
        Values.Add(FString::Printf(TEXT("%s  $%d"), DemonShop::PaintName(C.VehiclePaint), DemonShop::ResprayPrice));
        Values.Add(FString());
        OwnedRows.Init(false, Labels.Num());
        OwnedRows[0] = (C.OwnedWeaponMask & (1 << 1)) != 0;
        OwnedRows[1] = (C.OwnedWeaponMask & (1 << 2)) != 0;
        OwnedRows[2] = (C.OwnedWeaponMask & (1 << 3)) != 0;
        OwnedRows[7] = C.bOwnsGarage;
    }
    else if (Screen == DemonMenu::SideJobs)
    {
        Title = TEXT("SIDE JOBS");
        Subtitle = FString::Printf(TEXT("COMPLETED: %d    REPEATABLE WORK - PAID ON SUCCESS"), C.SideJobsCompleted);
        Labels = {TEXT("TAXI RUN"), TEXT("COURIER RUN"), TEXT("STREET RACE"), TEXT("HIT CONTRACT"), TEXT("RAMPAGE"), TEXT("BACK")};
        for (int32 i = 0; i < DemonSideJob::JobCount; ++i)
        {
            Values.Add(FString::Printf(TEXT("$%d   +%d XP"), DemonSideJob::RewardMoney(i + 1), DemonSideJob::RewardXP(i + 1)));
        }
        Values.Add(FString());
    }
    else if (Screen == DemonMenu::Missions)
    {
        Title = TEXT("MISSION REPLAY");
        int32 Completed = 0;
        for (const FDemonChapter& Chap : C.Chapters)
        {
            for (const FDemonMission& M : Chap.Missions)
            {
                const FString Key = FString::Printf(TEXT("%d.%d"), Chap.Id, M.Id);
                if (!C.CompletedMissions.Contains(Key))
                {
                    continue;
                }
                ++Completed;
                Labels.Add(FString::Printf(TEXT("%d.%d  %s"), Chap.Id, M.Id, *M.Title));
                const float* Best = C.MissionBestSeconds.Find(Key);
                const FString* Rank = C.MissionBestRanks.Find(Key);
                Values.Add((Best && Rank)
                    ? FString::Printf(TEXT("BEST %s   RANK %s"), *DemonReplay::FormatTime(*Best), **Rank)
                    : FString(TEXT("NO RECORD")));
            }
        }
        Subtitle = FString::Printf(TEXT("COMPLETED %d  -  REPLAY FOR 50%% REWARDS  -  BEST TIME & RANK"), Completed);
        Labels.Add(TEXT("BACK"));
        Values.Add(FString());
    }
    else if (Screen == DemonMenu::Properties)
    {
        Title = TEXT("PROPERTIES");
        Subtitle = FString::Printf(TEXT("OWNED %d/%d  -  PASSIVE INCOME EVERY %ds  -  EACH PROPERTY INCLUDES A PERK"),
                                   C.OwnedProperties.Num(), DemonProperty::Count, DemonProperty::IncomeIntervalSeconds);
        static const TCHAR* PerkText[] = {
            TEXT("SAFEHOUSE  +25 RESPAWN ARMOR"),
            TEXT("INCLUDES GARAGE PASS  FREE CAR DELIVERY"),
            TEXT("+10% STREET EVENT & NEKO CASH")};
        for (int32 i = 0; i < DemonProperty::Count; ++i)
        {
            const DemonProperty::FDef& Def = DemonProperty::Def(i);
            const bool bOwned = C.OwnedProperties.Contains(i);
            Labels.Add(FString::Printf(TEXT("%s  -  %s"), Def.Name, PerkText[FMath::Clamp(i, 0, 2)]));
            Values.Add(bOwned ? FString::Printf(TEXT("OWNED   +$%d / MIN"), Def.IncomePerMinute)
                              : FString::Printf(TEXT("$%d   +$%d / MIN"), Def.Price, Def.IncomePerMinute));
            OwnedRows.Add(bOwned);
        }
        Labels.Add(TEXT("BACK"));
        Values.Add(FString());
        OwnedRows.Add(false);
    }

    TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
    for (int32 i = 0; i < Labels.Num(); ++i)
    {
        const bool bSel = GS->MenuIndex == i;
        const bool bOwnedRow = OwnedRows.IsValidIndex(i) && OwnedRows[i];
        const FLinearColor RowBg = bSel ? FLinearColor(0.36f, 0.27f, 0.07f, 0.95f) : FLinearColor(0.065f, 0.085f, 0.13f, 0.86f);
        const FLinearColor LabelCol = bSel ? FLinearColor(1.0f, 0.94f, 0.72f, 1.0f)
            : (bOwnedRow ? FLinearColor(0.52f, 0.68f, 0.58f, 0.95f) : FLinearColor(0.82f, 0.86f, 0.93f, 0.95f));
        const FLinearColor ValueCol = bSel ? FLinearColor(1.0f, 0.84f, 0.25f, 1.0f)
            : (bOwnedRow ? FLinearColor(0.42f, 1.0f, 0.58f, 0.95f) : FLinearColor(0.66f, 0.72f, 0.82f, 0.95f));
        const FString LabelText = Labels[i];
        const FString ValueText = Values.IsValidIndex(i) ? Values[i] : FString();
        TSharedRef<SHorizontalBox> RowContent = SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(18.0f, bCompact ? 5.0f : 9.0f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(LabelText))
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", bCompact ? 14 : 17))
                .ColorAndOpacity(FSlateColor(LabelCol))
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12.0f, bCompact ? 5.0f : 9.0f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(ValueText))
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", bCompact ? 13 : 16))
                .ColorAndOpacity(FSlateColor(ValueCol))
            ];
        Rows->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
        [
            SNew(SButton)
            .ButtonColorAndOpacity(RowBg)
            .ContentPadding(FMargin(0.0f))
            .OnHovered_Lambda([WeakGS = TWeakObjectPtr<ADemonGameState>(GS), i]()
            {
                if (ADemonGameState* G = WeakGS.Get())
                {
                    if (G->MenuIndex != i)
                    {
                        G->MenuIndex = i;
                        G->bUsingGamepad = false;
                    }
                }
            })
            .OnClicked_Lambda([WeakGS = TWeakObjectPtr<ADemonGameState>(GS), WeakGM = GameMode, i]()
            {
                if (ADemonGameState* G = WeakGS.Get())
                {
                    G->MenuIndex = i;
                    if (ADemonGameMode* M = WeakGM.Get())
                    {
                        M->SlateActivateMenuItem();
                    }
                }
                return FReply::Handled();
            })
            [
                RowContent
            ]
        ];
    }

    FString Footer = TEXT("W/S or D-Pad: Select    Enter / A: Confirm    Esc / B: Back");
    if (Screen == DemonMenu::Shop)
    {
        Footer = TEXT("W/S or Mouse: Select    Enter / Click: Buy    Esc or B: Back");
    }
    else if (Screen == DemonMenu::Properties)
    {
        Footer = TEXT("W/S or Mouse: Select Property    Enter / Click: Buy    Esc: Back");
    }
    else if (Screen == DemonMenu::Missions)
    {
        Footer = TEXT("W/S or Mouse: Select Mission    Enter / Click: Start Replay    Esc: Back");
    }
    else if (Screen == DemonMenu::Pause)
    {
        Footer = TEXT("W/S or Mouse: Select    Enter / Click: Confirm    Esc / P: Resume");
    }

    const float NoticeAlpha = (GS->MenuNoticeUntil > 0.0f && GS->GetWorld() && GS->GetWorld()->GetRealTimeSeconds() < GS->MenuNoticeUntil) ? 1.0f : 0.0f;
    return SNew(SOverlay)
        + SOverlay::Slot()
        [
            SNew(SBorder)
            .BorderBackgroundColor(FLinearColor(0.01f, 0.014f, 0.028f, 0.80f))
            [
                SNew(SSpacer)
            ]
        ]
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(SBox).WidthOverride(780.0f)
            [
                SNew(SBorder)
                .BorderBackgroundColor(FLinearColor(0.03f, 0.042f, 0.072f, 0.98f))
                .Padding(FMargin(28.0f, 22.0f))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(Title))
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 32))
                        .ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.84f, 0.22f, 1.0f)))
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 6.0f, 0.0f, 8.0f)
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(Subtitle))
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                        .ColorAndOpacity(FSlateColor(FLinearColor(0.72f, 0.80f, 0.92f, 0.95f)))
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
                    [
                        SNew(SBorder)
                        .BorderBackgroundColor(FLinearColor(1.0f, 0.78f, 0.18f, 0.85f))
                        .Padding(FMargin(0.0f, 1.0f))
                        [ SNew(SSpacer) ]
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        Rows
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 12.0f, 0.0f, 0.0f)
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(Footer))
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                        .ColorAndOpacity(FSlateColor(FLinearColor(0.62f, 0.72f, 0.86f, 0.9f)))
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 8.0f, 0.0f, 0.0f)
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(GS->MenuNotice))
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
                        .ColorAndOpacity(FSlateColor(FLinearColor(0.32f, 1.0f, 0.52f, NoticeAlpha)))
                        .Visibility(NoticeAlpha > 0.0f ? EVisibility::Visible : EVisibility::Collapsed)
                    ]
                ]
            ]
        ];
}

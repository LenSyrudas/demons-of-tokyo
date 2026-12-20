#include "DemonHUD.h"
#include "DemonCharacter.h"
#include "DemonCar.h"
#include "DemonNPC.h"
#include "DemonGameState.h"
#include "DemonMenu.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

namespace
{
    void DrawSolidTri(UCanvas* Canvas, const FVector2D& A, const FVector2D& B, const FVector2D& C,
                      const FLinearColor& Color)
    {
        FCanvasTriangleItem Tri(A, B, C, GWhiteTexture);
        Tri.SetColor(Color);
        Canvas->DrawItem(Tri);
    }

    /** Five-point GTA-style wanted star from a triangle fan. */
    void DrawStar(UCanvas* Canvas, float CX, float CY, float R, const FLinearColor& Color)
    {
        const float Inner = R * 0.44f;
        FVector2D V[10];
        for (int32 i = 0; i < 10; ++i)
        {
            const float Ang = -PI * 0.5f + i * (2.0f * PI / 10.0f);
            const float Rad = (i % 2 == 0) ? R : Inner;
            V[i] = FVector2D(CX + FMath::Cos(Ang) * Rad, CY + FMath::Sin(Ang) * Rad);
        }
        const FVector2D Center(CX, CY);
        for (int32 i = 0; i < 10; ++i)
        {
            DrawSolidTri(Canvas, Center, V[i], V[(i + 1) % 10], Color);
        }
    }
}

void ADemonHUD::DrawHUD()
{
    Super::DrawHUD();
    if (!Canvas)
    {
        return;
    }
    UWorld* World = GetWorld();
    ADemonGameState* GS = World ? World->GetGameState<ADemonGameState>() : nullptr;
    if (!GS || !GS->Campaign.bLoaded)
    {
        return;
    }
    UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;
    if (!Font)
    {
        return;
    }

    const FDemonCampaign& C = GS->Campaign;
    const float UIScale = FMath::Clamp(C.UIScale, 0.8f, 1.3f);
    const bool bScaled = !FMath::IsNearlyEqual(UIScale, 1.0f, 0.001f);
    if (bScaled && Canvas->Canvas)
    {
        FMatrix ScaleM = FMatrix::Identity;
        ScaleM.M[0][0] = UIScale;
        ScaleM.M[1][1] = UIScale;
        Canvas->Canvas->PushRelativeTransform(ScaleM);
    }
    const float W = (float)Canvas->SizeX / UIScale;
    const float H = (float)Canvas->SizeY / UIScale;

    auto Text = [this, Font, &C](float X, float Y, const FString& Str, const FLinearColor& Color,
                                 bool bCentered = false, bool bRight = false)
    {
        float TW = 0.0f, TH = 0.0f;
        Canvas->TextSize(Font, Str, TW, TH);
        float PX = X;
        if (bCentered)
        {
            PX = X - TW * 0.5f;
        }
        else if (bRight)
        {
            PX = X - TW;
        }
        FCanvasTextItem Item(FVector2D(PX, Y), FText::FromString(Str), Font,
                             DemonAccessibility::AdjustColor(Color, C.ColorblindMode));
        if (bCentered || bRight)
        {
            Item.bCentreX = false;
        }
        Canvas->DrawItem(Item);
    };

    // ---------------- Photo mode overlay (free camera, rule-of-thirds grid) ----------------
    if (GS->bPhotoMode)
    {
        const float NowReal = World->GetRealTimeSeconds();
        if (GS->bPhotoHud && NowReal > GS->PhotoHideHudUntil)
        {
            const FLinearColor GridCol(1.0f, 1.0f, 1.0f, 0.22f);
            for (int32 g = 1; g <= 2; ++g)
            {
                DrawRect(GridCol, W * g / 3.0f, 0.0f, 1.0f, H);
                DrawRect(GridCol, 0.0f, H * g / 3.0f, W, 1.0f);
            }
            DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.45f), 0.0f, 0.0f, W, 46.0f);
            DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.45f), 0.0f, H - 42.0f, W, 42.0f);
            Text(28.0f, 14.0f, TEXT("PHOTO MODE"), FLinearColor(1.0f, 0.84f, 0.22f, 1.0f));
            Text(W - 28.0f, 14.0f, FString::Printf(TEXT("FOV %.0f   %s"), GS->PhotoFov,
                                                   GS->bPhotoHud ? TEXT("H: HIDE HUD") : TEXT("H: SHOW HUD")),
                 FLinearColor(0.85f, 0.90f, 0.98f, 0.95f), false, true);
            Text(W * 0.5f, H - 30.0f,
                 TEXT("WASD move   Q/E down/up   Shift fast   Mouse/Arrows look   Wheel or Z/X FOV   H hide HUD   Enter capture   F9 / Esc exit"),
                 FLinearColor(0.85f, 0.90f, 0.98f, 0.95f), true);
            if (!GS->PhotoNotice.IsEmpty() && NowReal < GS->PhotoNoticeUntil)
            {
                Text(W * 0.5f, 58.0f, GS->PhotoNotice, FLinearColor(0.40f, 1.0f, 0.55f, 0.98f), true);
            }
        }
        if (bScaled && Canvas->Canvas)
        {
            Canvas->Canvas->PopTransform();
        }
        return;
    }

    const APlayerController* PC = GetOwningPlayerController();
    const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    const ADemonCharacter* Ch = Cast<ADemonCharacter>(Pawn);
    const ADemonCar* Car = Cast<ADemonCar>(Pawn);
    const ADemonCharacter* StatsChar = Ch ? Ch : (Car ? Car->Driver.Get() : nullptr);
    const float Health = StatsChar ? FMath::Max(0.0f, StatsChar->Health) : 100.0f;
    const float Armor = StatsChar ? FMath::Max(0.0f, StatsChar->Armor) : 0.0f;
    const float MaxHp = StatsChar ? FMath::Max(1.0f, StatsChar->MaxHealth) : 100.0f;
    const float MaxArmorVal = StatsChar ? FMath::Max(1.0f, StatsChar->MaxArmor) : 50.0f;
    const FVector PlayerLoc = Pawn ? Pawn->GetActorLocation()
                                   : (GS->ActiveMarkerWorld.IsZero() ? FVector::ZeroVector
                                                                     : FVector(GS->ActiveMarkerWorld.X, GS->ActiveMarkerWorld.Y, 0.0f));

    const bool bTitleScreen = GS->MenuScreen == DemonMenu::Title || GS->MenuScreen == DemonMenu::SaveSlots;
    if (!bTitleScreen)
    {
    // ---------------- Damage feedback: red hurt vignette + low-health pulse ----------------
    {
        const float Low = (StatsChar && Health < MaxHp * 0.35f && Health > 0.0f)
                              ? (0.18f + 0.10f * FMath::Sin(World->GetTimeSeconds() * 6.0f))
                              : 0.0f;
        const float VAlpha = FMath::Clamp(GS->HurtFlashTimer * 0.55f + Low, 0.0f, 0.70f);
        if (VAlpha > 0.01f)
        {
            const float Band = 110.0f;
            for (int32 i = 0; i < 4; ++i)
            {
                const float A = VAlpha * (1.0f - (float)i / 4.0f) * 0.42f;
                const float D0 = (float)i * (Band / 4.0f);
                const float BS = Band / 4.0f;
                const FLinearColor Edge(0.72f, 0.02f, 0.02f, A);
                DrawRect(Edge, 0.0f, D0, W, BS);
                DrawRect(Edge, 0.0f, H - D0 - BS, W, BS);
                DrawRect(Edge, D0, 0.0f, BS, H);
                DrawRect(Edge, W - D0 - BS, 0.0f, BS, H);
            }
        }
    }

    // ---------------- Top-left: title, chapter, objective ----------------
    Text(36.0f, 24.0f, TEXT("DEMONS OF TOKYO"), FLinearColor(1.0f, 0.82f, 0.15f, 1.0f));
    Text(36.0f, 54.0f, FString::Printf(TEXT("Ch.%d %s   Unlocked %d/%d"),
                                       C.CurrentChapter, *C.GetChapterName(C.CurrentChapter),
                                       C.UnlockedChapter, C.Chapters.Num()),
         FLinearColor(0.9f, 0.9f, 0.9f, 1.0f));
    FString ObjLine = GS->ActiveMissionText;
    if (!GS->ActiveMarkerWorld.IsZero())
    {
        const float DistM = FVector2D::Distance(FVector2D(PlayerLoc.X, PlayerLoc.Y),
                                                GS->ActiveMarkerWorld) / 100.0f;
        ObjLine += FString::Printf(TEXT("   [%.0f m]"), DistM);
    }
    if (!GS->ScheduleText.IsEmpty())
    {
        Text(36.0f, 78.0f, GS->ScheduleText,
             GS->bNightlifeOpen ? FLinearColor(1.0f, 0.42f, 0.92f, 1.0f) : FLinearColor(0.62f, 0.70f, 0.84f, 0.9f));
    }
    Text(36.0f, 106.0f, ObjLine, FLinearColor(0.98f, 0.92f, 0.55f, 1.0f));
    if (!GS->SideJobText.IsEmpty())
    {
        Text(36.0f, 134.0f, GS->SideJobText, FLinearColor(1.0f, 0.62f, 0.16f, 1.0f));
    }
    float NextHudY = 162.0f;
    if (!GS->StreetEventText.IsEmpty())
    {
        Text(36.0f, NextHudY, GS->StreetEventText, FLinearColor(1.0f, 0.36f, 0.88f, 1.0f));
        NextHudY += 28.0f;
    }
    if (GS->bHasWaypoint)
    {
        const float WpDist = FVector2D::Distance(FVector2D(PlayerLoc.X, PlayerLoc.Y), GS->WaypointWorld);
        const FString CleanWp = GS->WaypointName.Replace(TEXT("_"), TEXT(" ")).ToUpper();
        Text(36.0f, NextHudY, FString::Printf(TEXT("WAYPOINT: %s  %.0f m"), *CleanWp, WpDist / 100.0f),
             FLinearColor(0.25f, 0.9f, 1.0f, 1.0f));
    }

    // ---------------- Top-right: money, XP, wanted stars ----------------
    Text(W - 36.0f, 24.0f, FString::Printf(TEXT("$%d"), C.Money),
         FLinearColor(0.35f, 0.95f, 0.45f, 1.0f), false, true);
    Text(W - 36.0f, 54.0f, FString::Printf(TEXT("XP %d"), C.XP),
         FLinearColor(0.75f, 0.85f, 1.0f, 1.0f), false, true);
    Text(W - 36.0f, 82.0f, FString::Printf(TEXT("SIDE JOBS %d"), C.SideJobsCompleted),
         FLinearColor(0.72f, 0.72f, 0.78f, 0.9f), false, true);
    Text(W - 36.0f, 108.0f, FString::Printf(TEXT("NEKO %d/%d"), C.CollectiblesFound.Num(), DemonCollectible::Count),
         FLinearColor(1.0f, 0.78f, 0.22f, 0.95f), false, true);
    Text(W - 36.0f, 134.0f, FString::Printf(TEXT("PROPS %d/%d"), C.OwnedProperties.Num(), DemonProperty::Count),
         FLinearColor(0.55f, 0.95f, 0.72f, 0.95f), false, true);
    for (int32 i = 0; i < 5; ++i)
    {
        const float SX = W - 48.0f - (float)(4 - i) * 34.0f;
        const float SY = 160.0f;
        if (i < C.WantedLevel)
        {
            DrawStar(Canvas, SX, SY, 14.0f, FLinearColor(1.0f, 0.84f, 0.12f, 0.98f));
        }
        else
        {
            DrawStar(Canvas, SX, SY, 14.0f, FLinearColor(0.22f, 0.22f, 0.22f, 0.55f));
        }
    }

    // ---------------- Bottom-left: circular GTA radar ----------------
    const float RadarR = 118.0f;
    const float CX = 36.0f + RadarR;
    const float CY = H - 100.0f - RadarR;
    const float PxPerM = 1.05f;   // radar displays ~110 m radius

    // filled disc
    const int32 Segs = 40;
    const FVector2D Center(CX, CY);
    for (int32 i = 0; i < Segs; ++i)
    {
        const float A0 = (float)i / Segs * 2.0f * PI;
        const float A1 = (float)(i + 1) / Segs * 2.0f * PI;
        const FVector2D P0(CX + FMath::Cos(A0) * RadarR, CY + FMath::Sin(A0) * RadarR);
        const FVector2D P1(CX + FMath::Cos(A1) * RadarR, CY + FMath::Sin(A1) * RadarR);
        DrawSolidTri(Canvas, Center, P0, P1, FLinearColor(0.02f, 0.03f, 0.05f, 0.62f));
    }
    // ring outline
    for (int32 i = 0; i < Segs; ++i)
    {
        const float A0 = (float)i / Segs * 2.0f * PI;
        const float A1 = (float)(i + 1) / Segs * 2.0f * PI;
        DrawLine(CX + FMath::Cos(A0) * RadarR, CY + FMath::Sin(A0) * RadarR,
                 CX + FMath::Cos(A1) * RadarR, CY + FMath::Sin(A1) * RadarR,
                 FLinearColor(0.85f, 0.88f, 0.92f, 0.8f), 2.0f);
    }

    // Radar is player-centred and rotates with the camera: camera forward = up.
    float CamYaw = 0.0f;
    if (Car)
    {
        CamYaw = Car->GetActorRotation().Yaw;
    }
    else if (PC)
    {
        CamYaw = PC->GetControlRotation().Yaw;
    }
    const float YawRad = FMath::DegreesToRadians(CamYaw);
    const float SinY = FMath::Sin(YawRad);
    const float CosY = FMath::Cos(YawRad);

    auto RadarPoint = [&](const FVector2D& WorldPos, bool bClampToEdge, FVector2D& OutScreen) -> bool
    {
        const float DXm = (WorldPos.X - PlayerLoc.X) * 0.01f;
        const float DYm = (WorldPos.Y - PlayerLoc.Y) * 0.01f;
        const float Right = DXm * (-SinY) + DYm * CosY;
        const float Ahead = DXm * CosY + DYm * SinY;
        float PX = Right * PxPerM;
        float PY = -Ahead * PxPerM;
        const float Len = FMath::Sqrt(PX * PX + PY * PY);
        if (Len > RadarR - 10.0f)
        {
            if (!bClampToEdge)
            {
                return false;
            }
            const float Scale = (RadarR - 12.0f) / FMath::Max(1.0f, Len);
            PX *= Scale;
            PY *= Scale;
        }
        OutScreen = FVector2D(CX + PX, CY + PY);
        return true;
    };

    auto Blip = [&](const FVector2D& WorldPos, const FLinearColor& Color, float Size, bool bClamp)
    {
        FVector2D P;
        if (RadarPoint(WorldPos, bClamp, P))
        {
            DrawRect(Color, P.X - Size * 0.5f, P.Y - Size * 0.5f, Size, Size);
        }
    };

    // Uncollected Neon Neko statues: gold blips inside radar range.
    for (const FVector2D& Nk : GS->CollectibleMarkers)
    {
        FVector2D P;
        if (RadarPoint(Nk, false, P))
        {
            DrawRect(FLinearColor(0.04f, 0.03f, 0.0f, 0.9f), P.X - 4.5f, P.Y - 4.5f, 9.0f, 9.0f);
            DrawRect(FLinearColor(1.0f, 0.78f, 0.12f, 1.0f), P.X - 3.0f, P.Y - 3.0f, 6.0f, 6.0f);
        }
    }
    // Other mission markers: only ones actually near (the rest are other districts).
    for (const FVector2D& Mk : GS->MinimapMarkers)
    {
        if (FVector2D::Distance(Mk, FVector2D(PlayerLoc.X, PlayerLoc.Y)) < 12000.0f)
        {
            Blip(Mk, FLinearColor(1.0f, 1.0f, 1.0f, 0.85f), 5.0f, false);
        }
    }
    // Active mission + race checkpoints (clamped to the rim like a waypoint).
    if (GS->ActiveMarkerWorld.X != 0.0f || GS->ActiveMarkerWorld.Y != 0.0f)
    {
        Blip(GS->ActiveMarkerWorld, FLinearColor(1.0f, 0.85f, 0.08f, 1.0f), 9.0f, true);
    }
    if (!GS->SideJobText.IsEmpty())
    {
        Blip(GS->SideJobMarkerWorld, FLinearColor(1.0f, 0.55f, 0.1f, 1.0f), 10.0f, true);
    }
    if (!GS->StreetEventText.IsEmpty())
    {
        FVector2D Ep;
        if (RadarPoint(GS->StreetEventMarkerWorld, true, Ep))
        {
            DrawRect(FLinearColor(0.05f, 0.0f, 0.04f, 0.95f), Ep.X - 7.0f, Ep.Y - 7.0f, 14.0f, 14.0f);
            DrawRect(FLinearColor(1.0f, 0.30f, 0.85f, 1.0f), Ep.X - 5.0f, Ep.Y - 5.0f, 10.0f, 10.0f);
        }
    }
    if (GS->bHasWaypoint)
    {
        FVector2D Wp;
        if (RadarPoint(GS->WaypointWorld, true, Wp))
        {
            DrawLine(CX, CY, Wp.X, Wp.Y, FLinearColor(0.2f, 0.85f, 1.0f, 0.5f), 1.5f);
            DrawRect(FLinearColor(0.18f, 0.85f, 1.0f, 1.0f), Wp.X - 6.0f, Wp.Y - 6.0f, 12.0f, 12.0f);
            DrawRect(FLinearColor(0.02f, 0.08f, 0.12f, 0.9f), Wp.X - 2.5f, Wp.Y - 2.5f, 5.0f, 5.0f);
        }
    }
    for (const FVector2D& Cp : GS->ActiveCheckpoints)
    {
        Blip(Cp, FLinearColor(0.2f, 0.9f, 1.0f, 1.0f), 7.0f, true);
    }
    // Ambient vehicles and pedestrians inside radar range.
    if (World)
    {
        for (TActorIterator<ADemonCar> It(World); It; ++It)
        {
            const ADemonCar* Other = *It;
            if (Other && Other != Car && !Other->IsHidden())
            {
                const FVector L = Other->GetActorLocation();
                Blip(FVector2D(L.X, L.Y), FLinearColor(0.25f, 0.85f, 1.0f, 0.95f), 6.0f, false);
            }
        }
        for (TActorIterator<ADemonNPC> It(World); It; ++It)
        {
            const ADemonNPC* Npc = *It;
            if (Npc && !Npc->bDead)
            {
                const FVector L = Npc->GetActorLocation();
                Blip(FVector2D(L.X, L.Y), FLinearColor(1.0f, 0.28f, 0.25f, 0.95f), 4.0f, false);
            }
        }
    }

    // Player's own car (last entered) shown as a bright green blip, clamped to
    // the rim when it is off-radar.
    if (Ch && Ch->PersonalCar.IsValid() && Ch->PersonalCar.Get() != Car)
    {
        const FVector CL = Ch->PersonalCar->GetActorLocation();
        Blip(FVector2D(CL.X, CL.Y), FLinearColor(0.25f, 1.0f, 0.45f, 1.0f), 9.0f, true);
    }

    // North marker on the rim ("N" sits toward world +Y).
    {
        const float NX = CX + CosY * (RadarR - 20.0f);
        const float NY = CY - SinY * (RadarR - 20.0f);
        Text(NX, NY - 12.0f, TEXT("N"), FLinearColor(1.0f, 1.0f, 1.0f, 0.95f), true);
    }

    // Player arrow (always pointing up because the radar rotates with the camera).
    {
        const FLinearColor ArrowCol(1.0f, 1.0f, 1.0f, 0.98f);
        DrawSolidTri(Canvas, FVector2D(CX, CY - 12.0f), FVector2D(CX - 8.0f, CY + 8.0f),
                     FVector2D(CX + 8.0f, CY + 8.0f), ArrowCol);
        DrawSolidTri(Canvas, FVector2D(CX, CY + 2.0f), FVector2D(CX - 4.0f, CY + 10.0f),
                     FVector2D(CX + 4.0f, CY + 10.0f), FLinearColor(0.02f, 0.03f, 0.05f, 0.85f));
    }

    // ---------------- Enemy health bars + boss bar ----------------
    {
        const float Now = World->GetTimeSeconds();
        const ADemonNPC* Boss = nullptr;
        float BossDist = 1.0e9f;
        int32 Bars = 0;
        for (TActorIterator<ADemonNPC> It(World); It; ++It)
        {
            ADemonNPC* Npc = *It;
            if (!Npc || Npc->bDead || !DemonArchetypeIsHostile(Npc->Archetype))
            {
                continue;
            }
            const FVector NL = Npc->GetActorLocation();
            const float D = FVector::Dist2D(NL, PlayerLoc);
            if (Npc->bIsBoss && D < 15000.0f && D < BossDist)
            {
                BossDist = D;
                Boss = Npc;
            }
            if (D > 5200.0f || Bars >= 14)
            {
                continue;
            }
            const bool bRecentlyHit = Npc->LastDamageTime > 0.0f && (Now - Npc->LastDamageTime) < 6.0f;
            const bool bFighting = Npc->Behavior == EDemonBehavior::Combat ||
                                   Npc->Behavior == EDemonBehavior::Chase ||
                                   Npc->Behavior == EDemonBehavior::YakuzaCombat ||
                                   Npc->Behavior == EDemonBehavior::CorporateSpy ||
                                   Npc->Behavior == EDemonBehavior::RacingRival;
            if (!bRecentlyHit && !bFighting && Npc->GetHealthFraction() > 0.999f)
            {
                continue;
            }
            const FVector P = Project(NL + FVector(0.0f, 0.0f, 120.0f), false);
            if (P.Z <= 0.0f || P.X < -40.0f || P.X > W + 40.0f || P.Y < -40.0f || P.Y > H + 40.0f)
            {
                continue;
            }
            const float Frac = Npc->GetHealthFraction();
            const float BW = 58.0f;
            const float BH = 6.0f;
            DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.72f), P.X - BW * 0.5f - 1.5f, P.Y - BH - 1.5f, BW + 3.0f, BH + 3.0f);
            const FLinearColor BarCol = Npc->bEnraged ? FLinearColor(1.0f, 0.32f, 0.08f, 0.95f)
                                                      : FLinearColor(0.95f, 0.18f, 0.15f, 0.95f);
            DrawRect(BarCol, P.X - BW * 0.5f, P.Y - BH, BW * Frac, BH);
            ++Bars;
        }
        if (Boss)
        {
            const float BW = 460.0f;
            const float BH = 18.0f;
            const float BX = W * 0.5f - BW * 0.5f;
            const float BY = 36.0f;
            const FString BaseTitle = Boss->Archetype == TEXT("final_boss")
                                          ? FString(TEXT("ENFORCER - FINAL BOSS"))
                                          : FString::Printf(TEXT("%s - BOSS"), *Boss->Archetype.ToUpper());
            const FString Title = Boss->bEnraged ? (BaseTitle + TEXT("   [ENRAGED]")) : BaseTitle;
            Text(W * 0.5f, BY - 24.0f, Title,
                 Boss->bEnraged ? FLinearColor(1.0f, 0.35f, 0.15f, 1.0f) : FLinearColor(1.0f, 0.82f, 0.2f, 1.0f), true);
            DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.75f), BX - 2.0f, BY - 2.0f, BW + 4.0f, BH + 4.0f);
            DrawRect(Boss->bEnraged ? FLinearColor(1.0f, 0.25f, 0.08f, 0.98f) : FLinearColor(0.85f, 0.15f, 0.14f, 0.98f),
                     BX, BY, BW * Boss->GetHealthFraction(), BH);
            DrawRect(FLinearColor(1.0f, 1.0f, 1.0f, 0.35f), BX, BY, BW, 1.5f);
        }
    }

    // ---------------- Health / armor bars above the radar ----------------
    const float BarX = 36.0f;
    const float BarW = RadarR * 2.0f;
    const float BarH = 14.0f;
    const float BarsY = CY - RadarR - 44.0f;
    DrawRect(FLinearColor(0.02f, 0.02f, 0.02f, 0.70f), BarX, BarsY, BarW, BarH);
    DrawRect(FLinearColor(0.25f, 0.95f, 0.35f, 0.95f), BarX, BarsY, BarW * FMath::Clamp(Health / MaxHp, 0.0f, 1.0f), BarH);
    Text(BarX + BarW + 8.0f, BarsY - 6.0f, FString::Printf(TEXT("%.0f"), Health), FLinearColor::White);
    // armor bar
    DrawRect(FLinearColor(0.12f, 0.16f, 0.25f, 0.75f), BarX, BarsY + BarH + 4.0f, BarW, BarH);
    DrawRect(FLinearColor(0.25f, 0.55f, 0.98f, 0.95f), BarX, BarsY + BarH + 4.0f, BarW * FMath::Clamp(Armor / MaxArmorVal, 0.0f, 1.0f), BarH);
    Text(BarX + BarW + 8.0f, BarsY + BarH - 2.0f, FString::Printf(TEXT("%.0f"), Armor), FLinearColor::White);

    // ---------------- Bottom-right: weapon / speed ammo ----------------
    if (Car)
    {
        // km/h readout while driving.
        const float Kmh = FMath::Abs(Car->State.Speed) * 0.036f;
        Text(W - 36.0f, H - 92.0f, FString::Printf(TEXT("%.0f km/h"), Kmh),
             FLinearColor(0.85f, 0.9f, 0.6f, 1.0f), false, true);
    }
    {
        const ADemonCharacter* Armed = Ch ? Ch : (Car ? Car->Driver.Get() : nullptr);
        if (Armed)
        {
            const float WeaponY = Ch ? (H - 92.0f) : (H - 124.0f);
            const int32 WIdx = Armed->GetWeaponIndex();
            Text(W - 36.0f, WeaponY,
                 FString::Printf(TEXT("%s  %d / %d%s"), *Armed->GetWeaponName(),
                                 Armed->GetSlotAmmo(WIdx), Armed->GetSlotReserve(WIdx),
                                 Armed->Weapon.bReloading ? TEXT("  RELOADING") : TEXT("")),
                 FLinearColor(0.85f, 0.9f, 1.0f, 1.0f), false, true);
            const FString GrenadeKey = DemonInput::KeyLabel(DemonInput::KeyFor(C.KeyBindings, DemonInput::ThrowGrenade));
            Text(W - 36.0f, WeaponY - 24.0f,
                 FString::Printf(TEXT("GRENADES %d/%d  [%s]"), Armed->GetGrenades(), Armed->GetMaxGrenades(), *GrenadeKey),
                 FLinearColor(1.0f, 0.62f, 0.20f, 0.95f), false, true);
            if (Armed->IsInCover())
            {
                const FString CoverKey = DemonInput::KeyLabel(DemonInput::KeyFor(C.KeyBindings, DemonInput::Cover));
                Text(W - 36.0f, WeaponY - 48.0f,
                     FString::Printf(TEXT("IN COVER  -45%% DMG  [%s] exit"), *CoverKey),
                     FLinearColor(0.35f, 1.0f, 0.55f, 0.98f), false, true);
            }
            // Compact four-slot strip, current slot highlighted.
            float SlotX = W - 36.0f;
            for (int32 i = DemonWeaponCount() - 1; i >= 0; --i)
            {
                const FDemonWeaponSpec SlotSpec = GetDemonWeaponSpec(i);
                const bool bOwned = (C.OwnedWeaponMask & (1 << i)) != 0;
                const FString Label = bOwned ? FString::Printf(TEXT("%d %s"), i + 1, SlotSpec.Name)
                                             : FString::Printf(TEXT("%d LOCKED"), i + 1);
                float TW = 0.0f, TH = 0.0f;
                Canvas->TextSize(Font, Label, TW, TH);
                SlotX -= TW;
                const bool bActive = bOwned && WIdx == i;
                const FLinearColor SlotCol = bActive ? FLinearColor(1.0f, 0.86f, 0.25f, 1.0f)
                                          : (bOwned ? FLinearColor(0.55f, 0.62f, 0.72f, 0.85f)
                                                    : FLinearColor(0.34f, 0.37f, 0.44f, 0.65f));
                Text(SlotX, H - 58.0f, Label, SlotCol);
                SlotX -= 22.0f;
            }
        }
    }

    // ---------------- Crosshair while aiming (RMB, on foot or drive-by) ----------------
    if ((Ch && Ch->IsAiming()) || (Car && Car->IsDriveAiming()))
    {
        const float MX = W * 0.5f;
        const float MY = H * 0.5f;
        const FLinearColor AimCol(1.0f, 1.0f, 1.0f, 0.92f);
        const FLinearColor Shade(0.0f, 0.0f, 0.0f, 0.7f);
        auto Tick = [&](float X0, float Y0, float X1, float Y1)
        {
            DrawLine(X0, Y0, X1, Y1, Shade, 4.0f);
            DrawLine(X0, Y0, X1, Y1, AimCol, 2.0f);
        };
        Tick(MX - 16.0f, MY, MX - 6.0f, MY);
        Tick(MX + 6.0f, MY, MX + 16.0f, MY);
        Tick(MX, MY - 16.0f, MX, MY - 6.0f);
        Tick(MX, MY + 6.0f, MX, MY + 16.0f);
        DrawRect(Shade, MX - 2.5f, MY - 2.5f, 5.0f, 5.0f);
        DrawRect(AimCol, MX - 1.5f, MY - 1.5f, 3.0f, 3.0f);
    }

    // ---------------- Hit marker (X) after damaging an enemy ----------------
    if (GS->HitMarkerTimer > 0.0f)
    {
        const float A = FMath::Clamp(GS->HitMarkerTimer / 0.22f, 0.0f, 1.0f);
        const FLinearColor Col = GS->bHitMarkerKill ? FLinearColor(1.0f, 0.30f, 0.18f, A)
                                                    : FLinearColor(1.0f, 1.0f, 1.0f, A);
        const FLinearColor Shade(0.0f, 0.0f, 0.0f, 0.65f * A);
        const float MX = W * 0.5f;
        const float MY = H * 0.5f;
        const float InD = 8.0f + (1.0f - A) * 4.0f;
        const float OutD = 22.0f;
        auto HitTick = [&](float X0, float Y0, float X1, float Y1)
        {
            DrawLine(X0, Y0, X1, Y1, Shade, 5.0f);
            DrawLine(X0, Y0, X1, Y1, Col, 2.5f);
        };
        HitTick(MX - OutD, MY - OutD, MX - InD, MY - InD);
        HitTick(MX + InD, MY - InD, MX + OutD, MY - OutD);
        HitTick(MX - OutD, MY + OutD, MX - InD, MY + InD);
        HitTick(MX + InD, MY + InD, MX + OutD, MY + OutD);
    }

    // ---------------- GTA-style centre banner (MISSION PASSED / WASTED / BUSTED) ----------------
    if (GS->BannerTimer > 0.0f && !GS->BannerText.IsEmpty())
    {
        const float Fade = FMath::Clamp(GS->BannerTimer, 0.0f, 1.0f);
        FLinearColor Col(1.0f, 0.84f, 0.15f, Fade);
        if (GS->BannerStyle == 1)
        {
            Col = FLinearColor(1.0f, 0.16f, 0.1f, Fade);     // WASTED red
        }
        else if (GS->BannerStyle == 2)
        {
            Col = FLinearColor(0.25f, 0.55f, 1.0f, Fade);    // BUSTED blue
        }
        float TW = 0.0f, TH = 0.0f;
        Canvas->TextSize(Font, GS->BannerText, TW, TH);
        const float Scale = 2.6f;
        const float BX = W * 0.5f - TW * Scale * 0.5f;
        const float BY = H * 0.24f;
        FCanvasTextItem ShadowItem(FVector2D(BX + 4.0f, BY + 4.0f), FText::FromString(GS->BannerText), Font,
                                   FLinearColor(0.0f, 0.0f, 0.0f, 0.75f * Fade));
        ShadowItem.Scale = FVector2D(Scale, Scale);
        Canvas->DrawItem(ShadowItem);
        FCanvasTextItem BannerItem(FVector2D(BX, BY), FText::FromString(GS->BannerText), Font, Col);
        BannerItem.Scale = FVector2D(Scale, Scale);
        Canvas->DrawItem(BannerItem);
    }

    // ---------------- Bottom-centre control hint (dim) ----------------
    if (C.bShowHints && GS->MenuScreen == DemonMenu::None)
    {
        FString Hint;
        if (GS->bUsingGamepad)
        {
            Hint = TEXT("LS move/drive  A jump/handbrake  LT aim  RT fire  B melee  Y reload  X interact  RS-DOWN grenade  RS-LEFT cover  R3 exit  D-LEFT shop  D-RIGHT jobs  D-UP map  START pause");
        }
        else
        {
            auto Bound = [&C](int32 Action) { return DemonInput::KeyLabel(DemonInput::KeyFor(C.KeyBindings, Action)); };
            Hint = FString::Printf(
                TEXT("%s%s%s%s move/drive  %s jump/handbrake  %s aim  %s shoot/punch  %s melee  %s grenade  %s cover  %s reload  %s%s enter/exit  %s shop  %s jobs  %s map  %s pause  F9 photo"),
                *Bound(DemonInput::Forward), *Bound(DemonInput::Back), *Bound(DemonInput::Left), *Bound(DemonInput::Right),
                *Bound(DemonInput::Jump), *Bound(DemonInput::Aim), *Bound(DemonInput::Fire), *Bound(DemonInput::Melee),
                *Bound(DemonInput::ThrowGrenade), *Bound(DemonInput::Cover),
                *Bound(DemonInput::Reload), *Bound(DemonInput::Interact), *Bound(DemonInput::ExitVehicle),
                *Bound(DemonInput::Shop), *Bound(DemonInput::SideJobs), *Bound(DemonInput::CityMap), *Bound(DemonInput::Pause));
        }
        Text(W * 0.5f, H - 26.0f, Hint, FLinearColor(0.65f, 0.78f, 0.95f, 0.75f), true);
    }

    // ---------------- Cinematic mission intro card ----------------
    if (GS->MissionIntroTimer > 0.0f && GS->MenuScreen == DemonMenu::None && !GS->MissionIntroTitle.IsEmpty())
    {
        const float Total = 4.8f;
        const float Elapsed = Total - GS->MissionIntroTimer;
        const float Alpha = FMath::Clamp(Elapsed / 0.45f, 0.0f, 1.0f) *
                            FMath::Clamp(GS->MissionIntroTimer / 0.7f, 0.0f, 1.0f);
        const float LetterH = 64.0f * Alpha;
        DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.88f * Alpha), 0.0f, 0.0f, W, LetterH);
        DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.88f * Alpha), 0.0f, H - LetterH, W, LetterH);
        DrawRect(FLinearColor(1.0f, 0.78f, 0.18f, 0.85f * Alpha), 0.0f, LetterH, W, 2.0f);
        DrawRect(FLinearColor(1.0f, 0.78f, 0.18f, 0.85f * Alpha), 0.0f, H - LetterH - 2.0f, W, 2.0f);
        // Centered title + chapter/type/reward subtitle.
        {
            float TW = 0.0f, TH = 0.0f;
            Canvas->TextSize(Font, GS->MissionIntroTitle, TW, TH);
            const float S = 2.1f;
            const float TX = W * 0.5f - TW * S * 0.5f;
            const float TY = H * 0.28f;
            FCanvasTextItem Shadow(FVector2D(TX + 4.0f, TY + 4.0f), FText::FromString(GS->MissionIntroTitle), Font,
                                   FLinearColor(0.0f, 0.0f, 0.0f, 0.75f * Alpha));
            Shadow.Scale = FVector2D(S, S);
            Canvas->DrawItem(Shadow);
            FCanvasTextItem Item(FVector2D(TX, TY), FText::FromString(GS->MissionIntroTitle), Font,
                                 DemonAccessibility::AdjustColor(FLinearColor(1.0f, 0.84f, 0.22f, Alpha), C.ColorblindMode));
            Item.Scale = FVector2D(S, S);
            Canvas->DrawItem(Item);
        }
        Text(W * 0.5f, H * 0.28f + 72.0f, GS->MissionIntroSub,
             FLinearColor(0.80f, 0.88f, 0.98f, Alpha), true);
        Text(W * 0.5f, H * 0.28f + 100.0f, TEXT("NEO-KYOTO METRO POLICE SCANNER  //  INCOMING CONTRACT"),
             FLinearColor(0.55f, 0.68f, 0.85f, 0.85f * Alpha), true);
    }

    // ---------------- Subtitles / radio captions ----------------
    if (C.bSubtitles && !GS->SubtitleText.IsEmpty() && World->GetRealTimeSeconds() < GS->SubtitleUntil)
    {
        const float TW = 0.0f, TH = 24.0f;
        (void)TW;
        DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.55f), W * 0.5f - 230.0f, H - 74.0f, 460.0f, 26.0f);
        Text(W * 0.5f, H - 70.0f, GS->SubtitleText, FLinearColor(0.95f, 0.95f, 0.82f, 0.98f), true);
        (void)TH;
    }
    } // !bTitleScreen

    // ---------------- Pause / Settings / Controls overlay ----------------
    if (GS->MenuScreen != DemonMenu::None && !GS->bSlateMenuActive)
    {
        const int32 Screen = GS->MenuScreen;
        const int32 Items = DemonMenu::ItemCountFor(Screen);
        const DemonMenu::FRect P = DemonMenu::PanelRect(W, H, Screen);

        auto MText = [this, Font, &C](float X, float Y, const FString& Str, const FLinearColor& Col,
                                      float Scale = 1.0f, bool bCentered = false, bool bRight = false)
        {
            float TW = 0.0f, TH = 0.0f;
            Canvas->TextSize(Font, Str, TW, TH);
            float PX = X;
            if (bCentered)
            {
                PX = X - TW * Scale * 0.5f;
            }
            else if (bRight)
            {
                PX = X - TW * Scale;
            }
            FCanvasTextItem Item(FVector2D(PX, Y), FText::FromString(Str), Font,
                                 DemonAccessibility::AdjustColor(Col, C.ColorblindMode));
            Item.Scale = FVector2D(Scale, Scale);
            Canvas->DrawItem(Item);
        };

        // UMG-style menu transition: eased fade/rise, pulsing selection, gold sweep line.
        const float MenuEase = 1.0f - FMath::Square(1.0f - FMath::Clamp(GS->MenuAnimTime / 0.16f, 0.0f, 1.0f));
        const float SelPulse = 0.80f + 0.20f * FMath::Sin(World->GetRealTimeSeconds() * 5.0f);
        // Dim the world behind the panel; panel with dark fill + gold accents.
        const float DimAlpha = ((Screen == DemonMenu::Title || Screen == DemonMenu::SaveSlots) ? 0.88f : 0.74f) * (0.35f + 0.65f * MenuEase);
        DrawRect(FLinearColor(0.01f, 0.014f, 0.028f, DimAlpha), 0.0f, 0.0f, W, H);
        DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.55f), P.X + 7.0f, P.Y + 9.0f, P.W, P.H);
        DrawRect(FLinearColor(0.03f, 0.042f, 0.072f, 0.98f), P.X, P.Y, P.W, P.H);
        DrawRect(FLinearColor(1.0f, 0.78f, 0.18f, 0.95f), P.X, P.Y, P.W, 3.0f);
        DrawRect(FLinearColor(1.0f, 0.78f, 0.18f, 0.28f), P.X, P.Y + P.H - 2.0f, P.W, 2.0f);
        DrawRect(FLinearColor(0.55f, 0.62f, 0.75f, 0.35f), P.X, P.Y, 1.0f, P.H);
        DrawRect(FLinearColor(0.55f, 0.62f, 0.75f, 0.35f), P.X + P.W - 1.0f, P.Y, 1.0f, P.H);

        FString Title = TEXT("PAUSED");
        FString Subtitle = TEXT("DEMONS OF TOKYO");
        if (Screen == DemonMenu::Settings)
        {
            Title = TEXT("SETTINGS");
            Subtitle = TEXT("OPTIONS - changes apply immediately");
        }
        else if (Screen == DemonMenu::Controls)
        {
            Title = TEXT("CONTROLS");
            if (GS->bRebinding && GS->RebindAction >= 0 && GS->RebindAction < DemonInput::ActionCount)
            {
                Subtitle = FString::Printf(TEXT("PRESS A KEY FOR %s  -  ESC CANCELS"), DemonInput::ActionName(GS->RebindAction));
            }
            else
            {
                Subtitle = TEXT("SELECT AN ACTION + ENTER TO REBIND  -  KEYS SAVE AUTOMATICALLY");
            }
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
                                       C.VehicleHandlingLevel, C.VehicleArmorLevel,
                                       DemonShop::PaintName(C.VehiclePaint));
        }
        else if (Screen == DemonMenu::SideJobs)
        {
            Title = TEXT("SIDE JOBS");
            Subtitle = FString::Printf(TEXT("COMPLETED: %d    REPEATABLE WORK - PAID ON SUCCESS"), C.SideJobsCompleted);
        }
        else if (Screen == DemonMenu::Map)
        {
            Title = TEXT("CITY MAP");
            int32 OpenDistricts = 0;
            for (const FDemonChapter& Chap : C.Chapters)
            {
                if (Chap.Id <= C.UnlockedChapter)
                {
                    ++OpenDistricts;
                }
            }
            Subtitle = FString::Printf(TEXT("WORLD %.2f x %.2f KM    DISTRICTS %d/%d OPEN    TRANSIT $%d"),
                                       DemonWorld::MapSizeKm, DemonWorld::MapSizeKm, OpenDistricts,
                                       C.Chapters.Num(), DemonWorld::FastTravelCost);
        }
        else if (Screen == DemonMenu::Missions)
        {
            Title = TEXT("MISSION REPLAY");
            int32 Completed = 0;
            for (const FDemonChapter& Chap : C.Chapters)
            {
                for (const FDemonMission& M : Chap.Missions)
                {
                    if (C.CompletedMissions.Contains(FString::Printf(TEXT("%d.%d"), Chap.Id, M.Id)))
                    {
                        ++Completed;
                    }
                }
            }
            Subtitle = FString::Printf(TEXT("COMPLETED %d  -  REPLAY FOR 50%% REWARDS  -  BEST TIME & RANK"), Completed);
        }
        else if (Screen == DemonMenu::Properties)
        {
            Title = TEXT("PROPERTIES");
            Subtitle = FString::Printf(TEXT("OWNED %d/%d  -  PASSIVE INCOME EVERY %ds  -  EACH PROPERTY INCLUDES A PERK"),
                                       C.OwnedProperties.Num(), DemonProperty::Count,
                                       DemonProperty::IncomeIntervalSeconds);
        }
        else if (Screen == DemonMenu::Title)
        {
            Title = TEXT("DEMONS OF TOKYO");
            Subtitle = FString::Printf(TEXT("NEO-KYOTO OPEN WORLD  -  SLOT %d  -  v1.27.0"), GS->ActiveSaveSlot);
        }
        else if (Screen == DemonMenu::SaveSlots)
        {
            Title = TEXT("SAVE SLOTS");
            Subtitle = TEXT("SELECT A SLOT TO LOAD OR START A NEW GAME");
        }
        MText(W * 0.5f, P.Y + 18.0f, Title, FLinearColor(1.0f, 0.84f, 0.22f, 1.0f), 1.9f, true);
        MText(W * 0.5f, P.Y + 76.0f, Subtitle, FLinearColor(0.72f, 0.80f, 0.92f, 0.95f), 0.88f, true);
        DrawRect(FLinearColor(0.35f, 0.42f, 0.55f, 0.55f), P.X + 36.0f, P.Y + 108.0f, P.W - 72.0f, 1.5f);
        DrawRect(FLinearColor(1.0f, 0.78f, 0.18f, 0.85f * MenuEase), P.X + 36.0f, P.Y + 107.5f,
                 (P.W - 72.0f) * MenuEase, 2.0f);

        TArray<FString> Labels;
        TArray<FString> Values;
        if (Screen == DemonMenu::Pause)
        {
            Labels = {TEXT("RESUME"), TEXT("CITY MAP"), TEXT("SETTINGS"), TEXT("CONTROLS"), TEXT("BLACK MARKET"), TEXT("SIDE JOBS"), TEXT("MISSION REPLAY"), TEXT("PROPERTIES"), TEXT("SAVE GAME"), TEXT("QUIT TO DESKTOP")};
            Values.Init(FString(), Labels.Num());
        }
        else if (Screen == DemonMenu::Settings)
        {
            const FDemonCampaign& Opt = GS->Campaign;
            Labels = {TEXT("MOUSE SENSITIVITY"), TEXT("INVERT Y"), TEXT("TOGGLE AIM"), TEXT("DIFFICULTY"),
                      TEXT("MASTER VOLUME"), TEXT("MUSIC VOLUME"), TEXT("SFX VOLUME"), TEXT("HUD HINTS"),
                      TEXT("SUBTITLES"), TEXT("DISPLAY MODE"), TEXT("RESOLUTION"), TEXT("VSYNC"),
                      TEXT("GRAPHICS QUALITY"), TEXT("FIELD OF VIEW"), TEXT("BRIGHTNESS"), TEXT("COLORBLIND MODE"),
                      TEXT("UI SCALE"), TEXT("WEATHER"), TEXT("BACK")};
            Values.Add(FString::Printf(TEXT("< %.1fx >"), Opt.MouseSensitivity));
            Values.Add(Opt.bInvertY ? TEXT("< ON >") : TEXT("< OFF >"));
            Values.Add(Opt.bToggleAim ? TEXT("< ON >") : TEXT("< OFF >"));
            Values.Add(FString::Printf(TEXT("< %s >"), *DemonMenu::DifficultyLabel(Opt.Difficulty)));
            Values.Add(FString::Printf(TEXT("< %d%% >"), FMath::RoundToInt(Opt.MasterVolume * 100.0f)));
            Values.Add(FString::Printf(TEXT("< %d%% >"), FMath::RoundToInt(Opt.MusicVolume * 100.0f)));
            Values.Add(FString::Printf(TEXT("< %d%% >"), FMath::RoundToInt(Opt.SfxVolume * 100.0f)));
            Values.Add(Opt.bShowHints ? TEXT("< ON >") : TEXT("< OFF >"));
            Values.Add(Opt.bSubtitles ? TEXT("< ON >") : TEXT("< OFF >"));
            Values.Add(FString::Printf(TEXT("< %s >"), DemonDisplay::WindowModeLabel(Opt.WindowMode)));
            Values.Add(FString::Printf(TEXT("< %s >"), *DemonDisplay::ResolutionLabel(Opt.ResolutionIndex)));
            Values.Add(Opt.bVSync ? TEXT("< ON >") : TEXT("< OFF >"));
            Values.Add(FString::Printf(TEXT("< %s >"), DemonDisplay::QualityLabel(Opt.GraphicsQuality)));
            Values.Add(FString::Printf(TEXT("< %.0f DEG >"), Opt.FieldOfView));
            Values.Add(FString::Printf(TEXT("< %d%% >"), FMath::RoundToInt(Opt.Brightness * 100.0f)));
            Values.Add(FString::Printf(TEXT("< %s >"), DemonAccessibility::ColorblindLabel(Opt.ColorblindMode)));
            Values.Add(FString::Printf(TEXT("< %d%% >"), FMath::RoundToInt(Opt.UIScale * 100.0f)));
            Values.Add(Opt.WeatherMode == 1 ? TEXT("< RAIN >") : TEXT("< CLEAR >"));
            Values.Add(TEXT(""));
        }
        else if (Screen == DemonMenu::Controls)
        {
            const bool bPadPage = GS->ControlsPage == 1;
            Labels.Reserve(DemonMenu::ControlsItemCount);
            Values.Reserve(DemonMenu::ControlsItemCount);
            for (int32 i = 0; i < DemonInput::ActionCount; ++i)
            {
                Labels.Add(FString(DemonInput::ActionName(i)));
                const bool bCapturing = GS->bRebinding && GS->RebindAction == i;
                const FKey Key = bPadPage ? DemonInput::GamepadKeyFor(C.GamepadBindings, i)
                                          : DemonInput::KeyFor(C.KeyBindings, i);
                Values.Add(bCapturing ? FString(TEXT("PRESS KEY...")) : DemonInput::KeyLabel(Key));
            }
            Labels.Add(TEXT("BINDING PAGE"));
            Values.Add(bPadPage ? TEXT("< GAMEPAD >") : TEXT("< KEYBOARD / MOUSE >"));
            Labels.Add(TEXT("RESET DEFAULTS"));
            Values.Add(TEXT(""));
            Labels.Add(TEXT("BACK"));
            Values.Add(TEXT(""));
        }
        else if (Screen == DemonMenu::Title)
        {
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
            Labels = {TEXT("SLOT 1"), TEXT("SLOT 2"), TEXT("SLOT 3"), TEXT("BACK")};
            for (int32 i = 0; i < 3; ++i)
            {
                const FString Summary = GS->SaveSlotSummaries[i];
                Values.Add((i + 1) == GS->ActiveSaveSlot ? FString::Printf(TEXT("ACTIVE  %s"), *Summary) : Summary);
            }
            Values.Add(TEXT(""));
        }
        else if (Screen == DemonMenu::Shop)
        {
            Labels = {TEXT("SMG"), TEXT("SHOTGUN"), TEXT("RIFLE"), TEXT("AMMO REFILL"), TEXT("ARMOR VEST"),
                      TEXT("TRAUMA KIT"), TEXT("VITAL UPGRADE"), TEXT("GARAGE PASS"), TEXT("REQUEST VEHICLE"),
                      TEXT("ENGINE TUNE"), TEXT("HANDLING KIT"), TEXT("ARMOR PLATING"), TEXT("RESPRAY"),
                      TEXT("BACK")};
            auto Dollar = [](int32 Price) { return FString::Printf(TEXT("$%d"), Price); };
            Values.Add((C.OwnedWeaponMask & (1 << 1)) ? FString(TEXT("OWNED")) : Dollar(DemonShop::PriceForItem(DemonShop::BuySmg, C)));
            Values.Add((C.OwnedWeaponMask & (1 << 2)) ? FString(TEXT("OWNED")) : Dollar(DemonShop::PriceForItem(DemonShop::BuyShotgun, C)));
            Values.Add((C.OwnedWeaponMask & (1 << 3)) ? FString(TEXT("OWNED")) : Dollar(DemonShop::PriceForItem(DemonShop::BuyRifle, C)));
            Values.Add((StatsChar && StatsChar->IsAmmoFull()) ? FString(TEXT("FULL")) : Dollar(DemonShop::PriceForItem(DemonShop::AmmoRefill, C)));
            Values.Add((StatsChar && StatsChar->IsArmorFull()) ? FString(TEXT("FULL")) : Dollar(DemonShop::PriceForItem(DemonShop::ArmorRefill, C)));
            Values.Add((StatsChar && StatsChar->IsHealthFull()) ? FString(TEXT("FULL")) : Dollar(DemonShop::PriceForItem(DemonShop::TraumaKit, C)));
            Values.Add(C.VitalLevel >= DemonShop::MaxVitalLevel
                           ? FString(TEXT("MAXED"))
                           : FString::Printf(TEXT("$%d  RANK %d/2"), DemonShop::PriceForItem(DemonShop::VitalUpgrade, C), C.VitalLevel));
            Values.Add(C.bOwnsGarage ? FString(TEXT("OWNED")) : Dollar(DemonShop::PriceForItem(DemonShop::GaragePass, C)));
            Values.Add(!C.bOwnsGarage ? FString(TEXT("NEEDS GARAGE")) : Dollar(DemonShop::PriceForItem(DemonShop::RequestCar, C)));
            Values.Add(C.VehicleEngineLevel >= DemonShop::MaxVehicleLevel
                           ? FString(TEXT("MAXED"))
                           : FString::Printf(TEXT("$%d  RANK %d/2"), DemonShop::PriceForItem(DemonShop::EngineTune, C), C.VehicleEngineLevel));
            Values.Add(C.VehicleHandlingLevel >= DemonShop::MaxVehicleLevel
                           ? FString(TEXT("MAXED"))
                           : FString::Printf(TEXT("$%d  RANK %d/2"), DemonShop::PriceForItem(DemonShop::HandlingKit, C), C.VehicleHandlingLevel));
            Values.Add(C.VehicleArmorLevel >= DemonShop::MaxVehicleLevel
                           ? FString(TEXT("MAXED"))
                           : FString::Printf(TEXT("$%d  RANK %d/2"), DemonShop::PriceForItem(DemonShop::ArmorPlating, C), C.VehicleArmorLevel));
            Values.Add(FString::Printf(TEXT("%s  $%d"), DemonShop::PaintName(C.VehiclePaint), DemonShop::ResprayPrice));
            Values.Add(FString());
        }
        else if (Screen == DemonMenu::SideJobs)
        {
            Labels = {TEXT("TAXI RUN"), TEXT("COURIER RUN"), TEXT("STREET RACE"), TEXT("HIT CONTRACT"), TEXT("RAMPAGE"), TEXT("BACK")};
            for (int32 i = 0; i < DemonSideJob::JobCount; ++i)
            {
                Values.Add(FString::Printf(TEXT("$%d   +%d XP"), DemonSideJob::RewardMoney(i + 1), DemonSideJob::RewardXP(i + 1)));
            }
            Values.Add(FString());
        }

        if (Screen == DemonMenu::Map)
        {
            // Left: district selection rows. Right: metro map square + legend.
            const float LX = P.X + 36.0f;
            const float LY = P.Y + 132.0f;
            const float LW = 300.0f;
            const float RowH = 48.0f;
            for (int32 i = 0; i < DemonMenu::MapDistrictCount; ++i)
            {
                const FDemonChapter* D = C.Chapters.IsValidIndex(i) ? &C.Chapters[i] : nullptr;
                const bool bOpen = D && D->Id <= C.UnlockedChapter;
                const bool bSel = GS->MenuIndex == i;
                const bool bWp = GS->bHasWaypoint && D && GS->WaypointName == D->Name;
                const float RY = LY + i * RowH;
                DrawRect(bSel ? FLinearColor(0.95f, 0.72f, 0.15f, 0.26f) : FLinearColor(0.065f, 0.085f, 0.13f, 0.82f),
                         LX, RY, LW, RowH - 6.0f);
                if (bSel)
                {
                    DrawRect(FLinearColor(1.0f, 0.80f, 0.20f, 0.98f), LX, RY, 5.0f, RowH - 6.0f);
                }
                else
                {
                    DrawRect(FLinearColor(0.35f, 0.42f, 0.55f, 0.28f), LX, RY, LW, 1.0f);
                }
                const FString DName = D ? D->Name.Replace(TEXT("_"), TEXT(" ")).ToUpper() : FString(TEXT("UNKNOWN"));
                MText(LX + 16.0f, RY + 10.0f, FString::Printf(TEXT("%d  %s"), i + 1, *DName),
                      bSel ? FLinearColor(1.0f, 0.95f, 0.78f, 1.0f)
                           : (bOpen ? FLinearColor(0.84f, 0.89f, 0.96f, 0.96f) : FLinearColor(0.48f, 0.52f, 0.6f, 0.85f)),
                      0.78f);
                const TCHAR* Tag = !bOpen ? TEXT("LOCKED") : (bWp ? TEXT("WAYPOINT") : TEXT("OPEN"));
                MText(LX + LW - 12.0f, RY + 13.0f, Tag,
                      !bOpen ? FLinearColor(0.55f, 0.56f, 0.6f, 0.9f)
                             : (bWp ? FLinearColor(0.25f, 0.9f, 1.0f, 0.98f) : FLinearColor(0.42f, 0.85f, 0.58f, 0.95f)),
                      0.60f, false, true);
            }

            const float MX = LX + LW + 24.0f;
            const float MY = LY;
            const float MS = FMath::Min(P.H - 132.0f - 88.0f, P.W - 72.0f - LW - 24.0f - 150.0f);
            const float RangeKm = 4.6f;
            DrawRect(FLinearColor(0.02f, 0.032f, 0.055f, 0.98f), MX, MY, MS, MS);
            DrawRect(FLinearColor(0.35f, 0.42f, 0.55f, 0.65f), MX, MY, MS, 1.5f);
            DrawRect(FLinearColor(0.35f, 0.42f, 0.55f, 0.65f), MX, MY + MS - 1.5f, MS, 1.5f);
            DrawRect(FLinearColor(0.35f, 0.42f, 0.55f, 0.65f), MX, MY, 1.5f, MS);
            DrawRect(FLinearColor(0.35f, 0.42f, 0.55f, 0.65f), MX + MS - 1.5f, MY, 1.5f, MS);
            auto MapPoint = [&](const FVector2D& WorldCm) -> FVector2D
            {
                const float Kx = WorldCm.X / DemonWorld::CmPerKm;
                const float Ky = WorldCm.Y / DemonWorld::CmPerKm;
                return FVector2D(MX + MS * 0.5f + (Kx / RangeKm) * MS * 0.5f,
                                 MY + MS * 0.5f - (Ky / RangeKm) * MS * 0.5f);
            };
            for (int32 G = -4; G <= 4; ++G)
            {
                const float GP = MS * 0.5f * ((float)G / RangeKm);
                const FLinearColor GridCol = G == 0 ? FLinearColor(0.25f, 0.45f, 0.65f, 0.35f)
                                                    : FLinearColor(0.22f, 0.30f, 0.42f, 0.22f);
                DrawLine(MX + MS * 0.5f + GP, MY, MX + MS * 0.5f + GP, MY + MS, GridCol, 1.0f);
                DrawLine(MX, MY + MS * 0.5f + GP, MX + MS, MY + MS * 0.5f + GP, GridCol, 1.0f);
            }

            // District zones (selected = gold border, waypoint = cyan border).
            for (int32 i = 0; i < DemonMenu::MapDistrictCount; ++i)
            {
                const FDemonChapter* D = C.Chapters.IsValidIndex(i) ? &C.Chapters[i] : nullptr;
                if (!D)
                {
                    continue;
                }
                const bool bOpen = D->Id <= C.UnlockedChapter;
                const bool bSel = GS->MenuIndex == i;
                const bool bWp = GS->bHasWaypoint && GS->WaypointName == D->Name;
                const FVector2D ZC = MapPoint(D->ZoneKm * DemonWorld::CmPerKm);
                const float Half = (0.58f / RangeKm) * MS * 0.5f;
                DrawRect(bOpen ? FLinearColor(0.10f, 0.22f, 0.36f, 0.88f) : FLinearColor(0.10f, 0.11f, 0.14f, 0.88f),
                         ZC.X - Half, ZC.Y - Half, Half * 2.0f, Half * 2.0f);
                const FLinearColor Edge = bSel ? FLinearColor(1.0f, 0.80f, 0.20f, 1.0f)
                                               : (bWp ? FLinearColor(0.25f, 0.9f, 1.0f, 1.0f)
                                                      : FLinearColor(0.25f, 0.45f, 0.62f, 0.7f));
                const float ET = bSel ? 2.5f : 1.5f;
                DrawRect(Edge, ZC.X - Half, ZC.Y - Half, Half * 2.0f, ET);
                DrawRect(Edge, ZC.X - Half, ZC.Y + Half - ET, Half * 2.0f, ET);
                DrawRect(Edge, ZC.X - Half, ZC.Y - Half, ET, Half * 2.0f);
                DrawRect(Edge, ZC.X + Half - ET, ZC.Y - Half, ET, Half * 2.0f);
                const FString DName = D->Name.Replace(TEXT("_"), TEXT(" ")).ToUpper();
                MText(ZC.X, ZC.Y + Half + 4.0f, DName,
                      bOpen ? FLinearColor(0.88f, 0.92f, 0.98f, 0.95f) : FLinearColor(0.5f, 0.52f, 0.58f, 0.85f),
                      0.55f, true);
            }

            // Waypoint route line from the player, then markers.
            const FVector2D Player2D(PlayerLoc.X, PlayerLoc.Y);
            const FVector2D PlayerMp = MapPoint(Player2D);
            if (GS->bHasWaypoint)
            {
                const FVector2D WpMp = MapPoint(GS->WaypointWorld);
                DrawLine(PlayerMp.X, PlayerMp.Y, WpMp.X, WpMp.Y, FLinearColor(0.2f, 0.85f, 1.0f, 0.55f), 2.0f);
            }
            for (const FVector2D& Mk : GS->MinimapMarkers)
            {
                const FVector2D P2 = MapPoint(Mk);
                if (P2.X >= MX && P2.X <= MX + MS && P2.Y >= MY && P2.Y <= MY + MS)
                {
                    DrawRect(FLinearColor(1.0f, 1.0f, 1.0f, 0.7f), P2.X - 2.0f, P2.Y - 2.0f, 4.0f, 4.0f);
                }
            }
            if (!GS->ActiveMarkerWorld.IsNearlyZero())
            {
                const FVector2D MP = MapPoint(GS->ActiveMarkerWorld);
                DrawRect(FLinearColor(1.0f, 0.85f, 0.08f, 1.0f), MP.X - 4.5f, MP.Y - 4.5f, 9.0f, 9.0f);
                MText(MP.X + 7.0f, MP.Y - 7.0f, TEXT("M"), FLinearColor(1.0f, 0.85f, 0.08f, 1.0f), 0.55f);
            }
            if (!GS->SideJobText.IsEmpty())
            {
                const FVector2D SP = MapPoint(GS->SideJobMarkerWorld);
                DrawRect(FLinearColor(1.0f, 0.55f, 0.1f, 1.0f), SP.X - 4.5f, SP.Y - 4.5f, 9.0f, 9.0f);
                MText(SP.X + 7.0f, SP.Y - 7.0f, TEXT("S"), FLinearColor(1.0f, 0.55f, 0.1f, 1.0f), 0.55f);
            }
            if (GS->bHasWaypoint)
            {
                const FVector2D WP = MapPoint(GS->WaypointWorld);
                DrawRect(FLinearColor(0.25f, 0.9f, 1.0f, 1.0f), WP.X - 6.0f, WP.Y - 6.0f, 12.0f, 12.0f);
                DrawRect(FLinearColor(0.02f, 0.08f, 0.12f, 0.95f), WP.X - 2.5f, WP.Y - 2.5f, 5.0f, 5.0f);
            }
            DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.85f), PlayerMp.X - 6.0f, PlayerMp.Y - 6.0f, 12.0f, 12.0f);
            DrawRect(FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), PlayerMp.X - 4.0f, PlayerMp.Y - 4.0f, 8.0f, 8.0f);
            MText(PlayerMp.X + 8.0f, PlayerMp.Y - 8.0f, TEXT("YOU"), FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), 0.55f);

            // Legend column to the right of the map.
            const float LegX = MX + MS + 14.0f;
            float LegY = MY + 8.0f;
            auto Legend = [&](const FLinearColor& Col, const TCHAR* Label)
            {
                DrawRect(Col, LegX, LegY + 4.0f, 10.0f, 10.0f);
                MText(LegX + 17.0f, LegY, Label, FLinearColor(0.80f, 0.86f, 0.94f, 0.95f), 0.58f);
                LegY += 27.0f;
            };
            Legend(FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), TEXT("YOU"));
            Legend(FLinearColor(1.0f, 0.85f, 0.08f, 1.0f), TEXT("MISSION"));
            Legend(FLinearColor(1.0f, 0.55f, 0.1f, 1.0f), TEXT("SIDE JOB"));
            Legend(FLinearColor(0.25f, 0.9f, 1.0f, 1.0f), TEXT("WAYPOINT"));
            Legend(FLinearColor(0.10f, 0.22f, 0.36f, 1.0f), TEXT("OPEN"));
            Legend(FLinearColor(0.16f, 0.17f, 0.2f, 1.0f), TEXT("LOCKED"));
            LegY += 8.0f;
            MText(LegX, LegY, TEXT("N ^"), FLinearColor(0.55f, 0.75f, 0.9f, 0.9f), 0.62f);
            LegY += 24.0f;
            MText(LegX, LegY, FString::Printf(TEXT("TRANSIT $%d"), DemonWorld::FastTravelCost), FLinearColor(1.0f, 0.78f, 0.25f, 0.95f), 0.62f);
        }
        if (Screen == DemonMenu::Missions)
        {
            // Mission replay list: completed missions + BACK, 12-row scrolling window.
            TArray<FString> MLabels;
            TArray<FString> MValues;
            for (const FDemonChapter& Chap : C.Chapters)
            {
                for (const FDemonMission& M : Chap.Missions)
                {
                    const FString Key = FString::Printf(TEXT("%d.%d"), Chap.Id, M.Id);
                    if (!C.CompletedMissions.Contains(Key))
                    {
                        continue;
                    }
                    MLabels.Add(FString::Printf(TEXT("%d.%d  %s"), Chap.Id, M.Id, *M.Title));
                    const float* Best = C.MissionBestSeconds.Find(Key);
                    const FString* Rank = C.MissionBestRanks.Find(Key);
                    MValues.Add((Best && Rank)
                        ? FString::Printf(TEXT("BEST %s   RANK %s"), *DemonReplay::FormatTime(*Best), **Rank)
                        : FString(TEXT("NO RECORD")));
                }
            }
            MLabels.Add(TEXT("BACK"));
            MValues.Add(FString());
            const int32 Rows = 12;
            const int32 TotalRows = MLabels.Num();
            const int32 Sel = FMath::Clamp(GS->MenuIndex, 0, FMath::Max(0, TotalRows - 1));
            const int32 First = FMath::Clamp(Sel - Rows / 2, 0, FMath::Max(0, TotalRows - Rows));
            const float LX = P.X + 36.0f;
            const float LY = P.Y + 132.0f;
            const float LW = P.W - 72.0f;
            const float RowH = 40.0f;
            for (int32 Row = 0; Row < Rows && First + Row < TotalRows; ++Row)
            {
                const int32 i = First + Row;
                const float RY = LY + Row * RowH;
                const bool bSel = i == Sel;
                DrawRect(bSel ? FLinearColor(0.95f, 0.72f, 0.15f, 0.24f) : FLinearColor(0.065f, 0.085f, 0.13f, 0.78f),
                         LX, RY, LW, RowH - 4.0f);
                if (bSel)
                {
                    DrawRect(FLinearColor(1.0f, 0.80f, 0.20f, 0.98f), LX, RY, 5.0f, RowH - 4.0f);
                }
                MText(LX + 18.0f, RY + 7.0f, MLabels[i],
                      bSel ? FLinearColor(1.0f, 0.90f, 0.55f, 1.0f) : FLinearColor(0.82f, 0.86f, 0.93f, 0.95f), 0.82f);
                if (!MValues[i].IsEmpty())
                {
                    MText(LX + LW - 18.0f, RY + 7.0f, MValues[i],
                          bSel ? FLinearColor(1.0f, 0.84f, 0.25f, 1.0f) : FLinearColor(0.66f, 0.72f, 0.82f, 0.95f), 0.78f, false, true);
                }
            }
        }
        if (Screen == DemonMenu::Properties)
        {
            TArray<FString> PLabels;
            TArray<FString> PValues;
            for (int32 i = 0; i < DemonProperty::Count; ++i)
            {
                const DemonProperty::FDef& Def = DemonProperty::Def(i);
                const bool bOwned = C.OwnedProperties.Contains(i);
                static const TCHAR* PerkText[] = {
                    TEXT("SAFEHOUSE  +25 RESPAWN ARMOR"),
                    TEXT("INCLUDES GARAGE PASS  FREE CAR DELIVERY"),
                    TEXT("+10% STREET EVENT & NEKO CASH")};
                PLabels.Add(FString::Printf(TEXT("%s  -  %s"), Def.Name, PerkText[FMath::Clamp(i, 0, 2)]));
                PValues.Add(bOwned
                    ? FString::Printf(TEXT("OWNED   +$%d / MIN"), Def.IncomePerMinute)
                    : FString::Printf(TEXT("$%d   +$%d / MIN"), Def.Price, Def.IncomePerMinute));
            }
            PLabels.Add(TEXT("BACK"));
            PValues.Add(FString());
            const float LX = P.X + 36.0f;
            const float LY = P.Y + 132.0f;
            const float LW = P.W - 72.0f;
            const float RowH = 52.0f;
            for (int32 i = 0; i < PLabels.Num(); ++i)
            {
                const float RY = LY + i * RowH;
                const bool bSel = GS->MenuIndex == i;
                const bool bOwnedRow = i < DemonProperty::Count && C.OwnedProperties.Contains(i);
                DrawRect(bSel ? FLinearColor(0.95f, 0.72f, 0.15f, 0.24f * SelPulse) : FLinearColor(0.065f, 0.085f, 0.13f, 0.78f),
                         LX, RY, LW, RowH - 6.0f);
                if (bSel)
                {
                    DrawRect(FLinearColor(1.0f, 0.80f, 0.20f, 0.98f), LX, RY, 5.0f, RowH - 6.0f);
                }
                MText(LX + 18.0f, RY + 10.0f, PLabels[i],
                      bSel ? FLinearColor(1.0f, 0.90f, 0.55f, 1.0f) : FLinearColor(0.82f, 0.86f, 0.93f, 0.95f), 0.88f);
                if (!PValues[i].IsEmpty())
                {
                    MText(LX + LW - 18.0f, RY + 10.0f, PValues[i],
                          bOwnedRow ? FLinearColor(0.42f, 1.0f, 0.58f, 0.98f)
                                    : (bSel ? FLinearColor(1.0f, 0.84f, 0.25f, 1.0f) : FLinearColor(0.66f, 0.72f, 0.82f, 0.95f)),
                          0.84f, false, true);
                }
            }
        }
        if (Screen != DemonMenu::Map && Screen != DemonMenu::Missions && Screen != DemonMenu::Properties)
        {
        for (int32 i = 0; i < Items; ++i)
        {
            const DemonMenu::FRect R = DemonMenu::ItemRect(W, H, Screen, i);
            const bool bSel = GS->MenuIndex == i;
            DrawRect(bSel ? FLinearColor(0.95f, 0.72f, 0.15f, 0.24f * SelPulse) : FLinearColor(0.065f, 0.085f, 0.13f, 0.78f),
                     R.X, R.Y, R.W, R.H);
            if (bSel)
            {
                DrawRect(FLinearColor(1.0f, 0.80f, 0.20f, 0.98f), R.X, R.Y, 5.0f, R.H);
                DrawRect(FLinearColor(1.0f, 0.80f, 0.20f, 0.55f), R.X, R.Y, R.W, 1.5f);
                DrawRect(FLinearColor(1.0f, 0.80f, 0.20f, 0.55f), R.X, R.Y + R.H - 1.5f, R.W, 1.5f);
            }
            else
            {
                DrawRect(FLinearColor(0.35f, 0.42f, 0.55f, 0.28f), R.X, R.Y, R.W, 1.0f);
            }
            const FString& Label = Labels.IsValidIndex(i) ? Labels[i] : FString();
            const FString& Value = Values.IsValidIndex(i) ? Values[i] : FString();
            const bool bShop = Screen == DemonMenu::Shop;
            const bool bCompact = bShop || Screen == DemonMenu::Settings || Screen == DemonMenu::Controls;
            const float RowTextY = R.Y + (bCompact ? 6.0f : 10.0f);
            const float LabelScale = bShop ? 0.95f : (Screen == DemonMenu::Controls ? 0.86f : (Screen == DemonMenu::Settings ? 0.92f : 1.08f));
            const float ValueScale = bCompact ? 0.90f : 1.05f;
            const bool bOwnedRow = bShop && ((i == 0 && (C.OwnedWeaponMask & (1 << 1))) ||
                                             (i == 1 && (C.OwnedWeaponMask & (1 << 2))) ||
                                             (i == 2 && (C.OwnedWeaponMask & (1 << 3))) ||
                                             (i == 7 && C.bOwnsGarage) || (i == 6 && C.VitalLevel >= DemonShop::MaxVitalLevel));
            MText(R.X + 22.0f, RowTextY, Label,
                  bSel ? FLinearColor(1.0f, 0.95f, 0.78f, 1.0f)
                       : (bShop && bOwnedRow ? FLinearColor(0.52f, 0.68f, 0.58f, 0.95f) : FLinearColor(0.82f, 0.86f, 0.93f, 0.95f)),
                  LabelScale);
            if (!Value.IsEmpty())
            {
                MText(R.X + R.W - 22.0f, RowTextY, Value,
                      bSel ? FLinearColor(1.0f, 0.84f, 0.25f, 1.0f) : FLinearColor(0.66f, 0.72f, 0.82f, 0.95f),
                      ValueScale, false, true);
            }
        }
        }

        FString Footer;
        if (GS->bUsingGamepad)
        {
            if (Screen == DemonMenu::Title || Screen == DemonMenu::SaveSlots)
            {
                Footer = TEXT("D-PAD: Select    A: Confirm    B: Back");
            }
            else if (Screen == DemonMenu::Controls)
            {
                Footer = TEXT("D-PAD: Select    A: Rebind / Change Page    Y: Reset Key    B: Back");
            }
            else if (Screen == DemonMenu::Settings)
            {
                Footer = TEXT("D-PAD: Select / Adjust    A: Confirm    B: Back");
            }
            else
            {
                Footer = TEXT("D-PAD: Select    A: Confirm    B: Back / Resume");
            }
        }
        else
        {
            Footer = (Screen == DemonMenu::Pause)
                ? TEXT("W/S or Mouse: Select    Enter / Click: Confirm    Esc / P: Resume")
                : (Screen == DemonMenu::Map
                       ? TEXT("W/S or A/D: Select District    Enter: Set / Clear Waypoint    T: Fast Travel ($150)    M: Close    Esc: Back")
                       : (Screen == DemonMenu::Missions
                              ? TEXT("W/S: Select Mission    Enter: Start Replay (50% rewards)    Esc: Back")
                              : (Screen == DemonMenu::Properties
                                     ? TEXT("W/S: Select Property    Enter: Buy (passive income every 60 s)    Esc: Back")
                                     : (Screen == DemonMenu::Shop
                              ? TEXT("W/S or Mouse: Select    Enter / Click: Buy    Esc or B: Back")
                              : (Screen == DemonMenu::SideJobs
                                     ? TEXT("W/S or Mouse: Select    Enter / Click: Start Job    Esc or J: Back")
                                     : (Screen == DemonMenu::Title
                                            ? TEXT("W/S or Mouse: Select    Enter / Click: Confirm")
                                            : (Screen == DemonMenu::SaveSlots
                                                   ? TEXT("W/S or Mouse: Select Slot    Enter / Click: Load / New Game    Esc: Back")
                                                   : (Screen == DemonMenu::Controls
                                                          ? TEXT("W/S/A/D or Mouse: Select    Enter / Click: Rebind / Change Page    Delete: Reset Key    Esc: Back")
                                                          : TEXT("W/S: Select    A/D or Arrows: Adjust    Enter / Click: Confirm    Esc: Back")))))))));
        }
        MText(W * 0.5f, P.Y + P.H - 44.0f, Footer, FLinearColor(0.62f, 0.72f, 0.86f, 0.9f), 0.72f, true);

        if (!GS->MenuNotice.IsEmpty() && World->GetRealTimeSeconds() < GS->MenuNoticeUntil)
        {
            const float Left = GS->MenuNoticeUntil - World->GetRealTimeSeconds();
            const float Alpha = FMath::Clamp(Left / 0.5f, 0.0f, 1.0f);
            const bool bFailed = GS->MenuNotice.Contains(TEXT("FAILED")) || GS->MenuNotice.Contains(TEXT("NOT ENOUGH")) ||
                                 GS->MenuNotice.Contains(TEXT("ALREADY")) || GS->MenuNotice.Contains(TEXT("MAXED")) ||
                                 GS->MenuNotice.Contains(TEXT("REQUIRED")) || GS->MenuNotice.Contains(TEXT("LOCKED")) ||
                                 GS->MenuNotice.Contains(TEXT("BLOCKED")) || GS->MenuNotice.Contains(TEXT("CAN NOT")) ||
                                 GS->MenuNotice.Contains(TEXT("NOT SUPPORTED"));
            const float NoticeY = Screen == DemonMenu::Map ? P.Y + P.H - 70.0f : P.Y + P.H + 16.0f;
            MText(W * 0.5f, NoticeY, GS->MenuNotice,
                  bFailed ? FLinearColor(1.0f, 0.35f, 0.3f, Alpha) : FLinearColor(0.32f, 1.0f, 0.52f, Alpha),
                  Screen == DemonMenu::Map ? 0.88f : 1.05f, true);
        }
    }
    if (bScaled && Canvas->Canvas)
    {
        Canvas->Canvas->PopTransform();
    }
}

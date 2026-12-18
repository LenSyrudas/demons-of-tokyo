#include "DemonHUD.h"
#include "DemonCharacter.h"
#include "DemonCar.h"
#include "DemonNPC.h"
#include "DemonGameState.h"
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

    const float W = (float)Canvas->SizeX;
    const float H = (float)Canvas->SizeY;
    const FDemonCampaign& C = GS->Campaign;

    auto Text = [this, Font](float X, float Y, const FString& Str, const FLinearColor& Color,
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
        FCanvasTextItem Item(FVector2D(PX, Y), FText::FromString(Str), Font, Color);
        if (bCentered || bRight)
        {
            Item.bCentreX = false;
        }
        Canvas->DrawItem(Item);
    };

    const APlayerController* PC = GetOwningPlayerController();
    const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    const ADemonCharacter* Ch = Cast<ADemonCharacter>(Pawn);
    const ADemonCar* Car = Cast<ADemonCar>(Pawn);
    const ADemonCharacter* StatsChar = Ch ? Ch : (Car ? Car->Driver.Get() : nullptr);
    const float Health = StatsChar ? FMath::Max(0.0f, StatsChar->Health) : 100.0f;
    const float Armor = StatsChar ? FMath::Max(0.0f, StatsChar->Armor) : 0.0f;
    const FVector PlayerLoc = Pawn ? Pawn->GetActorLocation()
                                   : (GS->ActiveMarkerWorld.IsZero() ? FVector::ZeroVector
                                                                     : FVector(GS->ActiveMarkerWorld.X, GS->ActiveMarkerWorld.Y, 0.0f));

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
    Text(36.0f, 82.0f, ObjLine, FLinearColor(0.98f, 0.92f, 0.55f, 1.0f));

    // ---------------- Top-right: money, XP, wanted stars ----------------
    Text(W - 36.0f, 24.0f, FString::Printf(TEXT("$%d"), C.Money),
         FLinearColor(0.35f, 0.95f, 0.45f, 1.0f), false, true);
    Text(W - 36.0f, 54.0f, FString::Printf(TEXT("XP %d"), C.XP),
         FLinearColor(0.75f, 0.85f, 1.0f, 1.0f), false, true);
    for (int32 i = 0; i < 5; ++i)
    {
        const float SX = W - 48.0f - (float)(4 - i) * 34.0f;
        const float SY = 108.0f;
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

    // ---------------- Health / armor bars above the radar ----------------
    const float BarX = 36.0f;
    const float BarW = RadarR * 2.0f;
    const float BarH = 14.0f;
    const float BarsY = CY - RadarR - 44.0f;
    DrawRect(FLinearColor(0.02f, 0.02f, 0.02f, 0.70f), BarX, BarsY, BarW, BarH);
    DrawRect(FLinearColor(0.25f, 0.95f, 0.35f, 0.95f), BarX, BarsY, BarW * FMath::Clamp(Health / 100.0f, 0.0f, 1.0f), BarH);
    Text(BarX + BarW + 8.0f, BarsY - 6.0f, FString::Printf(TEXT("%.0f"), Health), FLinearColor::White);
    DrawRect(FLinearColor(0.02f, 0.02f, 0.02f, 0.70f), BarX, BarsY + BarH + 4.0f, BarW, BarH);
    DrawRect(FLinearColor(0.25f, 0.55f, 0.98f, 0.95f), BarX, BarsY + BarH + 4.0f, BarW * FMath::Clamp(Armor / 50.0f, 0.0f, 1.0f), BarH);
    Text(BarX + BarW + 8.0f, BarsY + BarH - 2.0f, FString::Printf(TEXT("%.0f"), Armor), FLinearColor::White);

    // ---------------- Bottom-right: weapon / speed ammo ----------------
    if (Ch)
    {
        Text(W - 36.0f, H - 92.0f,
             FString::Printf(TEXT("%s  %d / %d%s"), *Ch->GetWeaponName(), Ch->Weapon.Ammo, Ch->Weapon.Reserve,
                             Ch->Weapon.bReloading ? TEXT("  RELOADING") : TEXT("")),
             FLinearColor(0.85f, 0.9f, 1.0f, 1.0f), false, true);
    }
    if (Car)
    {
        // km/h readout while driving.
        const float Kmh = FMath::Abs(Car->State.Speed) * 0.036f;
        Text(W - 36.0f, H - 92.0f, FString::Printf(TEXT("%.0f km/h"), Kmh),
             FLinearColor(0.85f, 0.9f, 0.6f, 1.0f), false, true);
    }

    // ---------------- Crosshair while aiming (RMB) ----------------
    if (Ch && Ch->IsAiming())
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
    {
        const FString Hint = TEXT("WASD move  Shift sprint  Space jump  RMB aim + LMB shoot  LMB punch  Q melee  1/2/Tab weapon  wheel zoom  R reload  F interact/enter/carjack  E exit  Drive: W/S  A/D  Space handbrake");
        Text(W * 0.5f, H - 26.0f, Hint, FLinearColor(0.65f, 0.78f, 0.95f, 0.75f), true);
    }
}

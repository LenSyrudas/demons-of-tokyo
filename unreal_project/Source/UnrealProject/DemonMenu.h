#pragma once

#include "CoreMinimal.h"
#include "DemonTypes.h"

/** Shared pause-menu layout + screen ids used by ADemonGameMode (input/hit
 *  testing) and ADemonHUD (drawing). Keep both sides on the same rectangles. */
namespace DemonMenu
{
    enum EMenuScreen : int32
    {
        None = 0,
        Pause = 1,
        Settings = 2,
        Controls = 3,
        Shop = 4,
        SideJobs = 5,
        Map = 6,
        Title = 7,
        SaveSlots = 8,
        Missions = 9,
        Properties = 10
    };

    enum ESettingsRow : int32
    {
        SetSensitivity = 0,
        SetInvertY,
        SetToggleAim,
        SetDifficulty,
        SetMasterVolume,
        SetMusicVolume,
        SetSfxVolume,
        SetHints,
        SetSubtitles,
        SetDisplayMode,
        SetResolution,
        SetVSync,
        SetQuality,
        SetFOV,
        SetBrightness,
        SetColorblind,
        SetUIScale,
        SetWeather,
        SetBack,
        SettingsItemCount
    };

    enum EControlsRow : int32
    {
        CtrlLayout = DemonInput::ActionCount,
        CtrlResetDefaults = DemonInput::ActionCount + 1,
        CtrlBack = DemonInput::ActionCount + 2,
        ControlsItemCount = DemonInput::ActionCount + 3
    };

    constexpr int32 PauseItemCount = 10;
    constexpr int32 TitleItemCount = 6;
    constexpr int32 SaveSlotItemCount = 4;
    constexpr int32 ShopItemCount = DemonShop::Count;
    constexpr int32 SideJobsItemCount = DemonSideJob::JobCount + 1;
    constexpr int32 MapDistrictCount = DemonWorld::DistrictCount;
    constexpr float RowHeight = 54.0f;
    constexpr float ShopRowHeight = 36.0f;
    constexpr float SettingsRowHeight = 40.0f;
    constexpr float ControlsRowHeight = 40.0f;
    constexpr int32 ControlsColumns = 2;
    constexpr int32 SettingsColumns = 2;

    inline float RowHeightFor(int32 Screen)
    {
        if (Screen == Settings)
        {
            return SettingsRowHeight;
        }
        if (Screen == Controls)
        {
            return ControlsRowHeight;
        }
        if (Screen == Shop)
        {
            return ShopRowHeight;
        }
        return RowHeight;
    }

    struct FRect
    {
        float X = 0.0f;
        float Y = 0.0f;
        float W = 0.0f;
        float H = 0.0f;

        bool Contains(float PX, float PY) const
        {
            return PX >= X && PX <= X + W && PY >= Y && PY <= Y + H;
        }
    };

    inline int32 ItemCountFor(int32 Screen)
    {
        if (Screen == Settings)
        {
            return SettingsItemCount;
        }
        if (Screen == Controls)
        {
            return ControlsItemCount;
        }
        if (Screen == Shop)
        {
            return ShopItemCount;
        }
        if (Screen == SideJobs)
        {
            return SideJobsItemCount;
        }
        if (Screen == Map)
        {
            return MapDistrictCount;
        }
        if (Screen == Title)
        {
            return TitleItemCount;
        }
        if (Screen == SaveSlots)
        {
            return SaveSlotItemCount;
        }
        return Screen == Pause ? PauseItemCount : 0;
    }

    inline int32 ControlsRowsPerColumn()
    {
        return (ControlsItemCount + ControlsColumns - 1) / ControlsColumns;
    }

    inline int32 SettingsRowsPerColumn()
    {
        return (SettingsItemCount + SettingsColumns - 1) / SettingsColumns;
    }

    inline float PanelWidth(float ViewW, int32 Screen = Pause)
    {
        if (Screen == Controls || Screen == Settings)
        {
            return FMath::Clamp(ViewW * 0.68f, 820.0f, 1040.0f);
        }
        return FMath::Clamp(ViewW * 0.42f, 540.0f, 760.0f);
    }

    inline float ContentOffset(int32 Screen)
    {
        return 0.0f;
    }

    inline FRect PanelRect(float ViewW, float ViewH, int32 Screen)
    {
        if (Screen == Map)
        {
            const float PW = FMath::Clamp(ViewW * 0.74f, 960.0f, 1240.0f);
            const float PH = FMath::Clamp(ViewH - 100.0f, 640.0f, 790.0f);
            return FRect{(ViewW - PW) * 0.5f, (ViewH - PH) * 0.5f, PW, PH};
        }
        if (Screen == Missions)
        {
            const float PW = FMath::Clamp(ViewW * 0.66f, 860.0f, 1080.0f);
            const float PH = FMath::Clamp(ViewH - 100.0f, 600.0f, 760.0f);
            return FRect{(ViewW - PW) * 0.5f, (ViewH - PH) * 0.5f, PW, PH};
        }
        if (Screen == Properties)
        {
            const float PW = FMath::Clamp(ViewW * 0.60f, 780.0f, 1000.0f);
            const float PH = FMath::Clamp(ViewH - 140.0f, 560.0f, 680.0f);
            return FRect{(ViewW - PW) * 0.5f, (ViewH - PH) * 0.5f, PW, PH};
        }
        int32 Items = ItemCountFor(Screen);
        if (Screen == Controls)
        {
            Items = ControlsRowsPerColumn();
        }
        else if (Screen == Settings)
        {
            Items = SettingsRowsPerColumn();
        }
        const float PW = PanelWidth(ViewW, Screen);
        const float PH = 128.0f + ContentOffset(Screen) + Items * RowHeightFor(Screen) + 64.0f;
        return FRect{(ViewW - PW) * 0.5f, (ViewH - PH) * 0.5f, PW, PH};
    }

    inline FRect ItemRect(float ViewW, float ViewH, int32 Screen, int32 Index)
    {
        const FRect P = PanelRect(ViewW, ViewH, Screen);
        const float RH = RowHeightFor(Screen);
        if (Screen == Controls || Screen == Settings)
        {
            const int32 Rows = Screen == Controls ? ControlsRowsPerColumn() : SettingsRowsPerColumn();
            const int32 Col = FMath::Clamp(Index / Rows, 0, 1);
            const int32 Row = Index % Rows;
            const float Gap = 18.0f;
            const float ColW = (P.W - 72.0f - Gap) * 0.5f;
            return FRect{P.X + 36.0f + Col * (ColW + Gap),
                         P.Y + 128.0f + ContentOffset(Screen) + Row * RH,
                         ColW,
                         RH - 6.0f};
        }
        return FRect{P.X + 36.0f,
                     P.Y + 128.0f + ContentOffset(Screen) + Index * RH,
                     P.W - 72.0f,
                     RH - 8.0f};
    }

    inline FString DifficultyLabel(int32 Difficulty)
    {
        if (Difficulty <= 0)
        {
            return TEXT("EASY");
        }
        if (Difficulty >= 2)
        {
            return TEXT("HARD");
        }
        return TEXT("NORMAL");
    }
}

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
        SideJobs = 5
    };

    constexpr int32 PauseItemCount = 7;
    constexpr int32 SettingsItemCount = 6;
    constexpr int32 ControlsItemCount = 1;
    constexpr int32 ControlsInfoLines = 10;
    constexpr int32 ShopItemCount = DemonShop::Count;
    constexpr int32 SideJobsItemCount = DemonSideJob::JobCount + 1;
    constexpr float RowHeight = 54.0f;
    constexpr float ShopRowHeight = 44.0f;

    inline float RowHeightFor(int32 Screen)
    {
        return Screen == Shop ? ShopRowHeight : RowHeight;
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
        return Screen == Pause ? PauseItemCount : 0;
    }

    inline float PanelWidth(float ViewW)
    {
        return FMath::Clamp(ViewW * 0.42f, 540.0f, 760.0f);
    }

    inline float ContentOffset(int32 Screen)
    {
        return Screen == Controls ? (22.0f + ControlsInfoLines * 30.0f) : 0.0f;
    }

    inline FRect PanelRect(float ViewW, float ViewH, int32 Screen)
    {
        const int32 Items = ItemCountFor(Screen);
        const float PW = PanelWidth(ViewW);
        const float PH = 128.0f + ContentOffset(Screen) + Items * RowHeightFor(Screen) + 64.0f;
        return FRect{(ViewW - PW) * 0.5f, (ViewH - PH) * 0.5f, PW, PH};
    }

    inline FRect ItemRect(float ViewW, float ViewH, int32 Screen, int32 Index)
    {
        const FRect P = PanelRect(ViewW, ViewH, Screen);
        const float RH = RowHeightFor(Screen);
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

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class ADemonGameState;
class ADemonGameMode;

/** Slate menu shell (v1.26.0): renders the list-based menus with real Slate
 *  widgets (SOverlay / SBorder / SVerticalBox / SButton / STextBlock) instead
 *  of the canvas HUD.  Keyboard/gamepad input stays in ADemonGameMode; mouse
 *  clicks are handled by SButton -> SlateActivateMenuItem().  Settings,
 *  Controls and the City Map remain on the canvas overlay until their custom
 *  layouts are ported. */
class SDemonMenuWidget : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SDemonMenuWidget) {}
        SLATE_ARGUMENT(TWeakObjectPtr<ADemonGameState>, GameState)
        SLATE_ARGUMENT(TWeakObjectPtr<ADemonGameMode>, GameMode)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs);
    virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

    static bool IsSlateScreen(int32 Screen);

private:
    TSharedRef<SWidget> BuildContent();
    TWeakObjectPtr<ADemonGameState> GameState;
    TWeakObjectPtr<ADemonGameMode> GameMode;
    FString CachedKey;
};

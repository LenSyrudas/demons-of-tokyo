#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "DemonTypes.h"

/** Player input helpers backed by the campaign's remappable key bindings. */
inline FKey DemonActionKey(const FDemonCampaign* Campaign, int32 Action)
{
    if (Campaign && Campaign->KeyBindings.IsValidIndex(Action))
    {
        return Campaign->KeyBindings[Action];
    }
    return DemonInput::DefaultKey(Action);
}

inline bool DemonActionDown(const APlayerController* PC, const FDemonCampaign* Campaign, int32 Action)
{
    const FKey Key = DemonActionKey(Campaign, Action);
    return PC && Key.IsValid() && PC->IsInputKeyDown(Key);
}

inline bool DemonActionPressed(const APlayerController* PC, const FDemonCampaign* Campaign, int32 Action)
{
    const FKey Key = DemonActionKey(Campaign, Action);
    return PC && Key.IsValid() && PC->WasInputKeyJustPressed(Key);
}

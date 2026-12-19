#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "DemonTypes.h"

/** Player input helpers backed by the campaign's remappable keyboard/mouse
 *  and gamepad bindings. */
inline FKey DemonActionKey(const FDemonCampaign* Campaign, int32 Action)
{
    if (Campaign && Campaign->KeyBindings.IsValidIndex(Action))
    {
        return Campaign->KeyBindings[Action];
    }
    return DemonInput::DefaultKey(Action);
}

inline FKey DemonGamepadKey(const FDemonCampaign* Campaign, int32 Action)
{
    if (Campaign && Campaign->GamepadBindings.IsValidIndex(Action))
    {
        return Campaign->GamepadBindings[Action];
    }
    const TArray<FKey> Defaults = DemonInput::DefaultGamepadBindings();
    return Defaults.IsValidIndex(Action) ? Defaults[Action] : FKey();
}

inline bool DemonActionDown(const APlayerController* PC, const FDemonCampaign* Campaign, int32 Action)
{
    if (!PC)
    {
        return false;
    }
    const FKey Key = DemonActionKey(Campaign, Action);
    if (Key.IsValid() && PC->IsInputKeyDown(Key))
    {
        return true;
    }
    const FKey PadKey = DemonGamepadKey(Campaign, Action);
    return PadKey.IsValid() && PC->IsInputKeyDown(PadKey);
}

inline bool DemonActionPressed(const APlayerController* PC, const FDemonCampaign* Campaign, int32 Action)
{
    if (!PC)
    {
        return false;
    }
    const FKey Key = DemonActionKey(Campaign, Action);
    if (Key.IsValid() && PC->WasInputKeyJustPressed(Key))
    {
        return true;
    }
    const FKey PadKey = DemonGamepadKey(Campaign, Action);
    return PadKey.IsValid() && PC->WasInputKeyJustPressed(PadKey);
}

/** True when any common gamepad input is currently active (for prompts). */
inline bool DemonGamepadInputActive(const APlayerController* PC)
{
    if (!PC)
    {
        return false;
    }
    if (FMath::Abs(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX)) > 0.25f ||
        FMath::Abs(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY)) > 0.25f ||
        FMath::Abs(PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX)) > 0.25f ||
        FMath::Abs(PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY)) > 0.25f ||
        FMath::Abs(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis)) > 0.15f ||
        FMath::Abs(PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis)) > 0.15f)
    {
        return true;
    }
    static const FKey Buttons[] = {
        EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right,
        EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Top,
        EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_RightShoulder,
        EKeys::Gamepad_LeftTrigger, EKeys::Gamepad_RightTrigger,
        EKeys::Gamepad_LeftThumbstick, EKeys::Gamepad_RightThumbstick,
        EKeys::Gamepad_Special_Left, EKeys::Gamepad_Special_Right,
        EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down,
        EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right};
    for (const FKey& Key : Buttons)
    {
        if (PC->IsInputKeyDown(Key))
        {
            return true;
        }
    }
    return false;
}

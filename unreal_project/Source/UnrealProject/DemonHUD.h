#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "DemonHUD.generated.h"

/** Canvas HUD: chapter, current objective, money, XP, wanted level, controls. */
UCLASS()
class UNREALPROJECT_API ADemonHUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void DrawHUD() override;
};

#pragma once

#include "CoreMinimal.h"

class UAudioComponent;
class USceneComponent;
class USoundBase;

/** Sound helpers: resolves /Game/Audio/SW_* SoundWaves (synthesized by
 *  build_unreal.ensure_audio) and plays one-shots / looping components. */
namespace DemonAudio
{
    USoundBase* Get(const FString& Name);

    /** Non-spatial one-shot (weapons, UI, mission stings). */
    void Play(const UObject* Ctx, const FString& Name, float Volume = 1.0f, float Pitch = 1.0f);

    /** Spatialised one-shot with a transient attenuation radius (cm). */
    void PlayAt(const UObject* Ctx, const FString& Name, const FVector& Loc,
                float Volume = 1.0f, float Pitch = 1.0f, float Radius = 6000.0f);

    /** Create a looping UAudioComponent attached to Owner/Attach (not started). */
    UAudioComponent* CreateLoop(AActor* Owner, USceneComponent* Attach, const FString& Name,
                                float Volume = 1.0f, float Radius = 5000.0f);

    /** Engine-wide transient master volume (0..1) driven by the settings menu. */
    void SetMasterVolume(float Volume);
}

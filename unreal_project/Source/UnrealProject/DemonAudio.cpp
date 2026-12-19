#include "DemonAudio.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "AudioDevice.h"
#include "Kismet/GameplayStatics.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"

USoundBase* DemonAudio::Get(const FString& Name)
{
    const FString Path = FString::Printf(TEXT("/Game/Audio/%s.%s"), *Name, *Name);
    USoundBase* Sound = LoadObject<USoundBase>(nullptr, *Path);
    if (!Sound)
    {
        UE_LOG(LogTemp, Warning, TEXT("DEMON AUDIO missing=%s"), *Name);
    }
    return Sound;
}

static USoundAttenuation* DemonMakeAttenuation(const UObject* Ctx, float Radius)
{
    USoundAttenuation* Att = NewObject<USoundAttenuation>(const_cast<UObject*>(Ctx));
    if (Att)
    {
        Att->Attenuation.bAttenuate = true;
        Att->Attenuation.bSpatialize = true;
        Att->Attenuation.FalloffDistance = FMath::Max(200.0f, Radius);
        Att->Attenuation.AttenuationShapeExtents = FVector(FMath::Max(50.0f, Radius * 0.15f), 0.0f, 0.0f);
    }
    return Att;
}

static float GDemonMusicVolume = 1.0f;
static float GDemonSfxVolume = 1.0f;

void DemonAudio::Play(const UObject* Ctx, const FString& Name, float Volume, float Pitch)
{
    if (!Ctx)
    {
        return;
    }
    USoundBase* Sound = Get(Name);
    if (!Sound)
    {
        return;
    }
    UGameplayStatics::PlaySound2D(Ctx, Sound, Volume * GDemonSfxVolume, Pitch);
    UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO play=%s"), *Name);
}

void DemonAudio::PlayAt(const UObject* Ctx, const FString& Name, const FVector& Loc,
                        float Volume, float Pitch, float Radius)
{
    UWorld* World = Ctx ? Ctx->GetWorld() : nullptr;
    USoundBase* Sound = Get(Name);
    if (!World || !Sound)
    {
        return;
    }
    USoundAttenuation* Att = DemonMakeAttenuation(Ctx, Radius);
    UGameplayStatics::PlaySoundAtLocation(World, Sound, Loc, FRotator::ZeroRotator, Volume * GDemonSfxVolume, Pitch, 0.0f, Att);
    UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO play_at=%s"), *Name);
}

UAudioComponent* DemonAudio::CreateLoop(AActor* Owner, USceneComponent* Attach, const FString& Name,
                                        float Volume, float Radius)
{
    if (!Owner)
    {
        return nullptr;
    }
    USoundBase* Sound = Get(Name);
    if (!Sound)
    {
        return nullptr;
    }
    UAudioComponent* AC = NewObject<UAudioComponent>(Owner);
    if (!AC)
    {
        return nullptr;
    }
    AC->bAutoActivate = false;
    AC->SetSound(Sound);
    AC->RegisterComponent();
    if (Attach)
    {
        AC->AttachToComponent(Attach, FAttachmentTransformRules::KeepRelativeTransform);
    }
    AC->SetVolumeMultiplier(Volume);
    AC->bOverrideAttenuation = true;
    AC->AttenuationOverrides.bAttenuate = true;
    AC->AttenuationOverrides.bSpatialize = true;
    AC->AttenuationOverrides.FalloffDistance = FMath::Max(200.0f, Radius);
    AC->AttenuationOverrides.AttenuationShapeExtents = FVector(FMath::Max(50.0f, Radius * 0.15f), 0.0f, 0.0f);
    return AC;
}

void DemonAudio::SetMasterVolume(float Volume)
{
    const float V = FMath::Clamp(Volume, 0.0f, 1.0f);
    if (GEngine)
    {
        if (FAudioDevice* Device = GEngine->GetMainAudioDeviceRaw())
        {
            Device->SetTransientPrimaryVolume(V);
        }
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO master=%.2f"), V);
}

void DemonAudio::SetMusicVolume(float Volume)
{
    GDemonMusicVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
    UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO music=%.2f"), GDemonMusicVolume);
}

void DemonAudio::SetSfxVolume(float Volume)
{
    GDemonSfxVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
    UE_LOG(LogTemp, Display, TEXT("DEMON AUDIO sfx=%.2f"), GDemonSfxVolume);
}

float DemonAudio::GetMusicVolume()
{
    return GDemonMusicVolume;
}

float DemonAudio::GetSfxVolume()
{
    return GDemonSfxVolume;
}

void DemonAudio::ApplyVolumes(float Master, float Music, float Sfx)
{
    SetMasterVolume(Master);
    SetMusicVolume(Music);
    SetSfxVolume(Sfx);
}

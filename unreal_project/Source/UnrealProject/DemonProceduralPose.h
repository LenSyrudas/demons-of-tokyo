#pragma once

#include "CoreMinimal.h"

class UPoseableMeshComponent;
class AActor;
struct FDemonAnimClip;

/** Real mocap animation playback for Rocketbox Bip01 avatars.
 *
 *  Clips are offline-retargeted from Quaternius Universal Animation Library
 *  1/2 (CC0) onto the 80-bone Rocketbox Bip01 skeleton and baked into
 *  Content/Anim/demon_real_anims.bin as per-bone world-delta quaternions
 *  (relative to the avatar rest pose) plus normalised pelvis translation.
 *  The deltas are applied top-down to each avatar's own rest skeleton through
 *  UPoseableMeshComponent, so proportion differences between avatars work
 *  without a shared UE skeleton. If the clip library is unavailable the old
 *  procedural gait remains as a fallback. */
struct FRealAvatarPose
{
    bool bCached = false;
    TMap<FName, FTransform> Rest;
    TArray<FName> BoneOrder;
    TArray<int32> ParentIndex;
    TArray<FTransform> LocalRest;
    TArray<FQuat> WorkRot;
    TArray<FVector> WorkPos;
    FName PelvisName;

    FString IdleClip = TEXT("Idle_Loop");
    FString CurrentClipName;
    const struct FDemonAnimClip* Current = nullptr;
    float ClipTime = 0.0f;
    FString OneShotClip;
    float OneShotTime = 0.0f;
    float AimOverlayTime = 0.0f;

    // Snapshot of the previous frame's pose used to cross-fade clip changes.
    TArray<FQuat> LastRot;
    TArray<FVector> LastPos;
    float BlendRemaining = 0.0f;
    float BlendDuration = 0.14f;
    bool bHasLastPose = false;

    // Procedural fallback state (used only when the mocap library is missing).
    float Phase = 0.0f;
    float IdleTime = 0.0f;

    void Reset()
    {
        bCached = false;
        Rest.Reset();
        BoneOrder.Reset();
        ParentIndex.Reset();
        LocalRest.Reset();
        WorkRot.Reset();
        WorkPos.Reset();
        PelvisName = NAME_None;
        IdleClip = TEXT("Idle_Loop");
        CurrentClipName.Reset();
        Current = nullptr;
        ClipTime = 0.0f;
        OneShotClip.Reset();
        OneShotTime = 0.0f;
        AimOverlayTime = 0.0f;
        LastRot.Reset();
        LastPos.Reset();
        BlendRemaining = 0.0f;
        bHasLastPose = false;
        Phase = 0.0f;
        IdleTime = 0.0f;
    }

    bool EnsureCached(UPoseableMeshComponent* Mesh);
    void SetIdleClip(const FString& ClipName) { IdleClip = ClipName; }
    void PlayOneShot(const FString& ClipName, float Duration);
    void StopOneShot();
    void Apply(UPoseableMeshComponent* Mesh, const AActor* Owner, float Dt, float Speed, bool bAiming,
               bool bInAir = false);

private:
    void EvalPose(const FDemonAnimClip& Clip, float Time, const FDemonAnimClip* Overlay, float OverlayTime);
    void WritePose(UPoseableMeshComponent* Mesh);
    void ApplyProcedural(UPoseableMeshComponent* Mesh, const AActor* Owner, float Dt, float Speed, bool bAiming);
};

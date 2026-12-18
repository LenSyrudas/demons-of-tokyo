#pragma once

#include "CoreMinimal.h"

class UPoseableMeshComponent;
class AActor;

/** Lightweight procedural locomotion for real rigged humans (Microsoft
 *  Rocketbox Bip01 skeleton imported from plain GLB). The skeleton's rest pose
 *  is a T-pose; this applies arms-down/idle, a walk/run gait (alternating thigh
 *  swing, knee bend, foot counter-rotation, arm swing) and an aim pose directly
 *  through UPoseableMeshComponent in component space. */
struct FRealAvatarPose
{
    bool bCached = false;
    float Phase = 0.0f;
    float IdleTime = 0.0f;
    TMap<FName, FTransform> Rest;

    void Reset()
    {
        bCached = false;
        Phase = 0.0f;
        IdleTime = 0.0f;
        Rest.Reset();
    }

    bool EnsureCached(UPoseableMeshComponent* Mesh);
    void Apply(UPoseableMeshComponent* Mesh, const AActor* Owner, float Dt, float Speed, bool bAiming);
};

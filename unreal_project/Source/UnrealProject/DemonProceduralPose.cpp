#include "DemonProceduralPose.h"
#include "Components/PoseableMeshComponent.h"
#include "GameFramework/Actor.h"

namespace
{
    enum EBoneIdx : int32
    {
        LTHIGH = 0, RTHIGH, LCALF, RCALF, LFOOT, RFOOT,
        LUPPER, RUPPER, LFORE, RFORE, SPINE, BONE_COUNT
    };

    // Unreal sanitises the Bip01 names from "Bip01 L Thigh" to "Bip01-L-Thigh".
    const TCHAR* PoseBoneNames[BONE_COUNT] = {
        TEXT("Bip01-L-Thigh"), TEXT("Bip01-R-Thigh"),
        TEXT("Bip01-L-Calf"), TEXT("Bip01-R-Calf"),
        TEXT("Bip01-L-Foot"), TEXT("Bip01-R-Foot"),
        TEXT("Bip01-L-UpperArm"), TEXT("Bip01-R-UpperArm"),
        TEXT("Bip01-L-Forearm"), TEXT("Bip01-R-Forearm"),
        TEXT("Bip01-Spine"),
    };
}

bool FRealAvatarPose::EnsureCached(UPoseableMeshComponent* Mesh)
{
    if (bCached)
    {
        return true;
    }
    if (!Mesh)
    {
        return false;
    }
    for (int32 i = 0; i < BONE_COUNT; ++i)
    {
        const FName Bone(PoseBoneNames[i]);
        const FTransform T = Mesh->GetBoneTransformByName(Bone, EBoneSpaces::ComponentSpace);
        // A missing bone returns the identity transform; all posed bones sit
        // away from the component origin, so a tiny location means "not ready".
        if (T.GetLocation().SizeSquared() < 1.0f)
        {
            return false;
        }
        Rest.Add(Bone, T);
    }
    bCached = Rest.Num() == BONE_COUNT;
    if (bCached)
    {
        UE_LOG(LogTemp, Display, TEXT("DEMON POSE: cached %d Bip01 pose bones (LThigh loc=%.1f,%.1f,%.1f scale=%.3f)"),
               Rest.Num(),
               Rest.FindChecked(FName(PoseBoneNames[LTHIGH])).GetLocation().X,
               Rest.FindChecked(FName(PoseBoneNames[LTHIGH])).GetLocation().Y,
               Rest.FindChecked(FName(PoseBoneNames[LTHIGH])).GetLocation().Z,
               Rest.FindChecked(FName(PoseBoneNames[LTHIGH])).GetScale3D().X);
    }
    return bCached;
}

void FRealAvatarPose::Apply(UPoseableMeshComponent* Mesh, const AActor* Owner, float Dt, float Speed, bool bAiming)
{
    if (!Mesh || !Owner || !EnsureCached(Mesh))
    {
        return;
    }
    const FTransform CompXf = Mesh->GetComponentTransform();
    const FVector Right = CompXf.InverseTransformVectorNoScale(Owner->GetActorRightVector()).GetSafeNormal();
    const FVector Fwd = CompXf.InverseTransformVectorNoScale(Owner->GetActorForwardVector()).GetSafeNormal();
    if (Right.IsNearlyZero() || Fwd.IsNearlyZero())
    {
        return;
    }

    const float Sp = FMath::Max(0.0f, Speed);
    const bool bMoving = Sp > 15.0f;
    const bool bRun = Sp > 360.0f;
    IdleTime += Dt;
    if (bMoving)
    {
        Phase += Dt * (bRun ? 9.2f : 6.4f) * FMath::Clamp(Sp / (bRun ? 480.0f : 230.0f), 0.35f, 1.25f);
        if (Phase > 2.0f * PI * 64.0f)
        {
            Phase -= 2.0f * PI * 64.0f;
        }
    }
    else
    {
        Phase = 0.0f;
    }

    const float MoveScale = bMoving ? FMath::Clamp(Sp / (bRun ? 480.0f : 230.0f), 0.25f, 1.0f) : 0.0f;
    const float SinP = FMath::Sin(Phase);

    // Legs: negative angle around actor right = swing forward, positive calf =
    // knee bend backward. Feet counter-rotate to stay near flat.
    const float LegAmp = (bRun ? 0.78f : 0.44f) * MoveScale;
    const float SwingL = -LegAmp * SinP;
    const float SwingR = LegAmp * SinP;
    const float KneeAmp = (bRun ? 1.02f : 0.52f) * MoveScale;
    const float KneeL = 0.06f + KneeAmp * FMath::Max(0.0f, FMath::Sin(Phase + 2.1f));
    const float KneeR = 0.06f + KneeAmp * FMath::Max(0.0f, FMath::Sin(Phase + 2.1f + PI));

    // Arms: T-pose rolled down to the sides (left +roll, right -roll around
    // actor forward), swung opposite the legs, elbow bent forward.
    const float IdleSway = 0.012f * FMath::Sin(IdleTime * 1.7f);
    const float ArmAmp = (bRun ? 0.62f : 0.34f) * MoveScale;
    float RollL = 1.12f + IdleSway;
    float RollR = -1.12f - IdleSway;
    float SwingL_Arm = ArmAmp * SinP;
    float SwingR_Arm = -ArmAmp * SinP;
    float ElbowL = -0.18f - (bRun ? 0.78f : 0.22f) * MoveScale;
    float ElbowR = -0.18f - (bRun ? 0.78f : 0.22f) * MoveScale;
    if (bAiming)
    {
        // Right arm raised forward holding the pistol; left arm braces.
        RollR = -0.82f;
        SwingR_Arm = -1.18f;
        ElbowR = -0.50f;
        RollL = 0.95f;
        SwingL_Arm = -0.40f;
        ElbowL = -0.62f;
    }

    const float SpineLean = bMoving ? (bRun ? 0.18f : 0.06f) : 0.012f + 0.009f * FMath::Sin(IdleTime * 1.6f);

    auto SetBone = [&](int32 Idx, const FQuat& Delta, const FVector& Pos)
    {
        const FTransform& R = Rest.FindChecked(FName(PoseBoneNames[Idx]));
        const FTransform NewT(Delta * R.GetRotation(), Pos, R.GetScale3D());
        Mesh->SetBoneTransformByName(FName(PoseBoneNames[Idx]), NewT, EBoneSpaces::ComponentSpace);
    };

    // Spine lean first (children follow).
    {
        const FTransform& R = Rest.FindChecked(FName(PoseBoneNames[SPINE]));
        SetBone(SPINE, FQuat(Right, SpineLean), R.GetLocation());
    }

    // Legs (hip -> knee -> ankle) for each side.
    auto PoseLeg = [&](int32 ThighIdx, int32 CalfIdx, int32 FootIdx, float Swing, float Knee)
    {
        const FTransform& RT = Rest.FindChecked(FName(PoseBoneNames[ThighIdx]));
        const FTransform& RC = Rest.FindChecked(FName(PoseBoneNames[CalfIdx]));
        const FTransform& RF = Rest.FindChecked(FName(PoseBoneNames[FootIdx]));
        const FVector Hip = RT.GetLocation();
        const FQuat DT = FQuat(Right, Swing);
        SetBone(ThighIdx, DT, Hip);
        const FVector KneePos = Hip + DT.RotateVector(RC.GetLocation() - Hip);
        const FQuat DC = DT * FQuat(Right, Knee);
        SetBone(CalfIdx, DC, KneePos);
        const FVector AnklePos = KneePos + DC.RotateVector(RF.GetLocation() - KneePos);
        const FQuat DF = DC * FQuat(Right, -0.80f * (Swing + Knee));
        SetBone(FootIdx, DF, AnklePos);
    };
    PoseLeg(LTHIGH, LCALF, LFOOT, SwingL, KneeL);
    PoseLeg(RTHIGH, RCALF, RFOOT, SwingR, KneeR);

    // Arms (shoulder -> elbow) for each side.
    auto PoseArm = [&](int32 UpperIdx, int32 ForeIdx, float Roll, float Swing, float Elbow)
    {
        const FTransform& RU = Rest.FindChecked(FName(PoseBoneNames[UpperIdx]));
        const FTransform& RF = Rest.FindChecked(FName(PoseBoneNames[ForeIdx]));
        const FVector Sh = RU.GetLocation();
        const FQuat DU = FQuat(Right, Swing) * FQuat(Fwd, Roll);
        SetBone(UpperIdx, DU, Sh);
        const FVector ElbowPos = Sh + DU.RotateVector(RF.GetLocation() - Sh);
        const FQuat DF = DU * FQuat(Right, Elbow);
        SetBone(ForeIdx, DF, ElbowPos);
    };
    PoseArm(LUPPER, LFORE, RollL, SwingL_Arm, ElbowL);
    PoseArm(RUPPER, RFORE, RollR, SwingR_Arm, ElbowR);

    Mesh->MarkRefreshTransformDirty();
}

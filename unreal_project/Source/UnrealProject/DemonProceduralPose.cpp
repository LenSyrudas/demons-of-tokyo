#include "DemonProceduralPose.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"
#include "GameFramework/Actor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

/** One retargeted clip: per-frame per-bone world-delta quaternions relative
 *  to the avatar rest pose, plus a pelvis translation normalised to pelvis
 *  rest height. Axis convention: UE component space (cm, X forward, Y right,
 *  Z up). */
struct FDemonAnimClip
{
    FString Name;
    int32 Frames = 0;
    bool bLoop = true;
    int32 BoneCount = 0;
    TArray<FName> BoneNames;
    TArray<int32> BoneOrderMap;      // clip bone index per cached skeleton bone
    TArray<FQuat> BoneDeltas;        // Frames * BoneCount
    TArray<FVector> PelvisDeltas;    // Frames
};

struct FDemonAnimLibrary
{
    bool bLoaded = false;
    float Fps = 30.0f;
    TMap<FString, FDemonAnimClip> Clips;
    int32 TotalFrames = 0;
};

namespace
{
    FDemonAnimLibrary GAnimLibrary;

    struct FBinReader
    {
        const uint8* Data = nullptr;
        int64 Size = 0;
        int64 Pos = 0;

        bool Has(int64 N) const { return Pos + N <= Size; }
        uint8 U8() { return Has(1) ? Data[Pos++] : 0; }
        uint16 U16()
        {
            uint16 V = 0;
            if (Has(2)) { FMemory::Memcpy(&V, Data + Pos, 2); Pos += 2; }
            return V;
        }
        uint32 U32()
        {
            uint32 V = 0;
            if (Has(4)) { FMemory::Memcpy(&V, Data + Pos, 4); Pos += 4; }
            return V;
        }
        float F32()
        {
            float V = 0.0f;
            if (Has(4)) { FMemory::Memcpy(&V, Data + Pos, 4); Pos += 4; }
            return V;
        }
        FString Str()
        {
            const uint16 Len = U16();
            if (!Has(Len))
            {
                Pos = Size;
                return FString();
            }
            TArray<char> Tmp;
            Tmp.SetNumZeroed(Len + 1);
            FMemory::Memcpy(Tmp.GetData(), Data + Pos, Len);
            Pos += Len;
            return FString(ANSI_TO_TCHAR(Tmp.GetData()));
        }
    };

    /** Merge an extra DRNA v1 clip file (e.g. the bespoke pipeline output)
     *  into the global library.  Clips with the same name replace earlier ones;
     *  a missing file is non-fatal. */
    void MergeAnimLibraryFile(FDemonAnimLibrary& Lib, const FString& Path)
    {
        TArray<uint8> Raw;
        if (!FFileHelper::LoadFileToArray(Raw, *Path))
        {
            UE_LOG(LogTemp, Display, TEXT("DEMON ANIM: no optional clip library at %s"), *Path);
            return;
        }
        FBinReader R{Raw.GetData(), Raw.Num(), 0};
        if (!(R.U8() == 'D' && R.U8() == 'R' && R.U8() == 'N' && R.U8() == 'A'))
        {
            UE_LOG(LogTemp, Warning, TEXT("DEMON ANIM: bad magic in %s"), *Path);
            return;
        }
        const uint32 Version = R.U32();
        const float FileFps = static_cast<float>(R.U32());
        const uint32 ClipCount = R.U32();
        if (Version != 1 || FileFps <= 0.0f)
        {
            UE_LOG(LogTemp, Warning, TEXT("DEMON ANIM: unsupported version %u in %s"), Version, *Path);
            return;
        }
        if (Lib.Fps <= 0.0f)
        {
            Lib.Fps = FileFps;
        }
        int32 Added = 0;
        for (uint32 c = 0; c < ClipCount; ++c)
        {
            FDemonAnimClip Clip;
            Clip.Name = R.Str();
            Clip.Frames = static_cast<int32>(R.U32());
            Clip.bLoop = R.U8() != 0;
            Clip.BoneCount = static_cast<int32>(R.U32());
            if (Clip.Frames <= 0 || Clip.BoneCount <= 0 || Clip.Frames > 100000 || Clip.BoneCount > 512)
            {
                break;
            }
            Clip.BoneNames.Reserve(Clip.BoneCount);
            for (int32 b = 0; b < Clip.BoneCount; ++b)
            {
                Clip.BoneNames.Add(FName(*R.Str()));
            }
            Clip.BoneDeltas.SetNumUninitialized(Clip.Frames * Clip.BoneCount);
            Clip.PelvisDeltas.SetNumUninitialized(Clip.Frames);
            for (int32 f = 0; f < Clip.Frames; ++f)
            {
                const float PX = R.F32();
                const float PY = R.F32();
                const float PZ = R.F32();
                Clip.PelvisDeltas[f] = FVector(PX, PY, PZ);
                const int32 Base = f * Clip.BoneCount;
                for (int32 b = 0; b < Clip.BoneCount; ++b)
                {
                    const float QX = R.F32();
                    const float QY = R.F32();
                    const float QZ = R.F32();
                    const float QW = R.F32();
                    Clip.BoneDeltas[Base + b] = FQuat(QX, QY, QZ, QW);
                }
            }
            Lib.TotalFrames += Clip.Frames;
            const FString Key = Clip.Name;
            Lib.Clips.Add(Key, MoveTemp(Clip));
            ++Added;
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON ANIM: merged %d bespoke clips from %s (fps=%.0f)"),
               Added, *Path, FileFps);
    }

    FDemonAnimLibrary& LoadAnimLibrary()
    {
        if (GAnimLibrary.bLoaded)
        {
            return GAnimLibrary;
        }
        GAnimLibrary.bLoaded = true;
        const FString Path = FPaths::ProjectContentDir() / TEXT("Anim/demon_real_anims.bin");
        TArray<uint8> Raw;
        if (!FFileHelper::LoadFileToArray(Raw, *Path))
        {
            UE_LOG(LogTemp, Warning, TEXT("DEMON ANIM: failed to load %s; keeping procedural pose fallback"), *Path);
            return GAnimLibrary;
        }
        FBinReader R{Raw.GetData(), Raw.Num(), 0};
        if (!(R.U8() == 'D' && R.U8() == 'R' && R.U8() == 'N' && R.U8() == 'A'))
        {
            UE_LOG(LogTemp, Warning, TEXT("DEMON ANIM: bad magic in %s"), *Path);
            return GAnimLibrary;
        }
        const uint32 Version = R.U32();
        GAnimLibrary.Fps = R.U32();
        const uint32 ClipCount = R.U32();
        if (Version != 1 || GAnimLibrary.Fps <= 0.0f)
        {
            UE_LOG(LogTemp, Warning, TEXT("DEMON ANIM: unsupported version %u in %s"), Version, *Path);
            return GAnimLibrary;
        }
        for (uint32 c = 0; c < ClipCount; ++c)
        {
            FDemonAnimClip Clip;
            Clip.Name = R.Str();
            Clip.Frames = static_cast<int32>(R.U32());
            Clip.bLoop = R.U8() != 0;
            Clip.BoneCount = static_cast<int32>(R.U32());
            if (Clip.Frames <= 0 || Clip.BoneCount <= 0 || Clip.Frames > 100000 || Clip.BoneCount > 512)
            {
                break;
            }
            Clip.BoneNames.Reserve(Clip.BoneCount);
            for (int32 b = 0; b < Clip.BoneCount; ++b)
            {
                Clip.BoneNames.Add(FName(*R.Str()));
            }
            Clip.BoneDeltas.SetNumUninitialized(Clip.Frames * Clip.BoneCount);
            Clip.PelvisDeltas.SetNumUninitialized(Clip.Frames);
            for (int32 f = 0; f < Clip.Frames; ++f)
            {
                const float PX = R.F32();
                const float PY = R.F32();
                const float PZ = R.F32();
                Clip.PelvisDeltas[f] = FVector(PX, PY, PZ);
                const int32 Base = f * Clip.BoneCount;
                for (int32 b = 0; b < Clip.BoneCount; ++b)
                {
                    const float QX = R.F32();
                    const float QY = R.F32();
                    const float QZ = R.F32();
                    const float QW = R.F32();
                    Clip.BoneDeltas[Base + b] = FQuat(QX, QY, QZ, QW);
                }
            }
            GAnimLibrary.TotalFrames += Clip.Frames;
            const FString Key = Clip.Name;
            GAnimLibrary.Clips.Add(Key, MoveTemp(Clip));
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON ANIM: loaded %d real mocap clips (%d frames, %.0f fps) from %s"),
               GAnimLibrary.Clips.Num(), GAnimLibrary.TotalFrames, GAnimLibrary.Fps, *Path);
        // Merge the bespoke pipeline clips (Bespoke_Victory_Loop, Bespoke_Dance_Loop,
        // Bespoke_Bow, Bespoke_Shopkeeper_Loop, Bespoke_Boss_Loop).
        MergeAnimLibraryFile(GAnimLibrary, FPaths::ProjectContentDir() / TEXT("Anim/demon_bespoke_anims.bin"));
        UE_LOG(LogTemp, Display, TEXT("DEMON ANIM: %d total clips after bespoke merge (%d frames)"),
               GAnimLibrary.Clips.Num(), GAnimLibrary.TotalFrames);
        return GAnimLibrary;
    }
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
    USkeletalMesh* Skinned = Cast<USkeletalMesh>(Mesh->GetSkinnedAsset());
    USkeleton* Skeleton = Skinned ? Skinned->GetSkeleton() : nullptr;
    if (!Skeleton)
    {
        return false;
    }
    const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
    const int32 Num = Ref.GetNum();
    if (Num <= 0)
    {
        return false;
    }
    const TArray<FMeshBoneInfo>& Info = Ref.GetRefBoneInfo();
    // Wait until the skinned asset has refreshed bone transforms (first frame).
    FTransform First = Mesh->GetBoneTransformByName(Ref.GetBoneName(0), EBoneSpaces::ComponentSpace);
    if (First.GetLocation().SizeSquared() < 1.0f && Num > 1)
    {
        FTransform Any = Mesh->GetBoneTransformByName(FName(TEXT("Bip01-Pelvis")), EBoneSpaces::ComponentSpace);
        if (Any.GetLocation().SizeSquared() < 1.0f)
        {
            return false;
        }
    }
    WorkRot.SetNum(Num);
    WorkPos.SetNum(Num);
    BoneOrder.Reserve(Num);
    ParentIndex.Reserve(Num);
    LocalRest.Reserve(Num);
    Rest.Reserve(Num);
    for (int32 i = 0; i < Num; ++i)
    {
        const FName Name = Ref.GetBoneName(i);
        const FTransform T = Mesh->GetBoneTransformByName(Name, EBoneSpaces::ComponentSpace);
        Rest.Add(Name, T);
        BoneOrder.Add(Name);
        const int32 PIdx = Info.IsValidIndex(i) ? Info[i].ParentIndex : INDEX_NONE;
        ParentIndex.Add(PIdx);
        if (PIdx >= 0 && Rest.Contains(Ref.GetBoneName(PIdx)))
        {
            const FName PName = Ref.GetBoneName(PIdx);
            // FTransform A*B applies A then B (B is the outer/parent transform).
            LocalRest.Add(T * Rest.FindChecked(PName).Inverse());
        }
        else
        {
            LocalRest.Add(T);
        }
        if (Name == FName(TEXT("Bip01-Pelvis")))
        {
            PelvisName = Name;
        }
    }
    if (PelvisName.IsNone())
    {
        PelvisName = Ref.GetBoneName(0);
    }
    bCached = Rest.Num() == Num;
    // Check how many cached bones match the mocap clip data.
    int32 Matched = 0;
    FDemonAnimLibrary& Lib = LoadAnimLibrary();
    if (FDemonAnimClip* Idle = Lib.Clips.Find(TEXT("Idle_Loop")))
    {
        for (const FName& BN : Idle->BoneNames)
        {
            if (Rest.Contains(BN))
            {
                ++Matched;
            }
        }
    }
    if (bCached)
    {
        const FTransform& Pelvis = Rest.FindChecked(PelvisName);
        int32 ZeroRest = 0;
        for (const auto& Pair : Rest)
        {
            if (Pair.Value.GetLocation().SizeSquared() < 1.0f && Pair.Key != PelvisName)
            {
                ++ZeroRest;
            }
        }
        UE_LOG(LogTemp, Display, TEXT("DEMON POSE: cached %d Bip01 bones (pelvis z=%.1f cm, mocap matched=%d, zero_rest=%d)"),
               Rest.Num(), Pelvis.GetLocation().Z, Matched, ZeroRest);
        if (FPlatformMisc::GetEnvironmentVariable(TEXT("DEMON_ANIM_DEBUG")).Len() > 0)
        {
            for (const TCHAR* BN : { TEXT("Bip01-Pelvis"), TEXT("Bip01-Spine"), TEXT("Bip01-L-Thigh"), TEXT("Bip01-Head"), TEXT("Bip01-R-Hand") })
            {
                if (const FTransform* T = Rest.Find(FName(BN)))
                {
                    const FVector L = T->GetLocation();
                    const FQuat Q = T->GetRotation();
                    UE_LOG(LogTemp, Display, TEXT("DEMON POSE DBG rest %s loc=(%.1f,%.1f,%.1f) q=(%.3f,%.3f,%.3f,%.3f) scale=(%.2f,%.2f,%.2f)"),
                           BN, L.X, L.Y, L.Z, Q.X, Q.Y, Q.Z, Q.W, T->GetScale3D().X, T->GetScale3D().Y, T->GetScale3D().Z);
                }
            }
        }
    }
    return bCached;
}

void FRealAvatarPose::PlayOneShot(const FString& ClipName, float Duration)
{
    if (ClipName.IsEmpty() || Duration <= 0.0f)
    {
        return;
    }
    OneShotClip = ClipName;
    OneShotTime = Duration;
    CurrentClipName.Reset();
}

void FRealAvatarPose::StopOneShot()
{
    if (OneShotTime > 0.0f)
    {
        OneShotTime = 0.0f;
        OneShotClip.Reset();
        CurrentClipName.Reset();
    }
}

static bool DemonIsUpperBodyBone(const FName& Name)
{
    const FString S = Name.ToString();
    return !(S.Contains(TEXT("Pelvis")) || S.Contains(TEXT("Thigh")) ||
             S.Contains(TEXT("Calf")) || S.Contains(TEXT("Foot")) ||
             S.Contains(TEXT("Toe")));
}

void FRealAvatarPose::EvalPose(const FDemonAnimClip& Clip, float Time, const FDemonAnimClip* Overlay, float OverlayTime)
{
    if (Clip.Frames <= 0 || Clip.BoneCount <= 0 || BoneOrder.Num() == 0)
    {
        return;
    }
    const float Fps = GAnimLibrary.Fps > 0.0f ? GAnimLibrary.Fps : 30.0f;
    auto FrameIndex = [Fps](const FDemonAnimClip& C, float T)
    {
        int32 Frame = 0;
        if (C.bLoop)
        {
            Frame = FMath::FloorToInt(FMath::Fmod(FMath::Max(0.0f, T * Fps), static_cast<float>(C.Frames)));
        }
        else
        {
            Frame = FMath::Clamp(FMath::FloorToInt(T * Fps), 0, C.Frames - 1);
        }
        return FMath::Clamp(Frame, 0, C.Frames - 1);
    };
    const int32 Frame = FrameIndex(Clip, Time);
    const int32 Num = BoneOrder.Num();
    const float PelvisZ = Rest.FindChecked(PelvisName).GetLocation().Z;
    const FVector PelvisDelta = Clip.PelvisDeltas[Frame] * PelvisZ;
    const int32 Base = Frame * Clip.BoneCount;
    const bool bOverlay = Overlay != nullptr && Overlay->Frames > 0 && Overlay->BoneCount > 0;
    const int32 OverBase = bOverlay ? FrameIndex(*Overlay, OverlayTime) * Overlay->BoneCount : 0;

    for (int32 i = 0; i < Num; ++i)
    {
        const FName Name = BoneOrder[i];
        const FTransform& RestT = Rest.FindChecked(Name);
        int32 ClipBone = Clip.BoneOrderMap.IsValidIndex(i) ? Clip.BoneOrderMap[i] : INDEX_NONE;
        FQuat D = ClipBone >= 0 ? Clip.BoneDeltas[Base + ClipBone] : FQuat::Identity;
        if (bOverlay && DemonIsUpperBodyBone(Name) && Overlay->BoneOrderMap.IsValidIndex(i))
        {
            const int32 OverBone = Overlay->BoneOrderMap[i];
            if (OverBone >= 0 && Overlay->BoneDeltas.IsValidIndex(OverBase + OverBone))
            {
                D = Overlay->BoneDeltas[OverBase + OverBone];
            }
        }
        const FQuat Desired = (D * RestT.GetRotation()).GetNormalized();
        const int32 PIdx = ParentIndex[i];
        FVector Pos;
        if (PIdx >= 0 && WorkRot.IsValidIndex(PIdx))
        {
            const FTransform& L = LocalRest[i];
            Pos = WorkPos[PIdx] + WorkRot[PIdx].RotateVector(L.GetLocation());
        }
        else
        {
            Pos = RestT.GetLocation();
            if (Name == PelvisName)
            {
                Pos += PelvisDelta;
            }
        }
        WorkRot[i] = Desired;
        WorkPos[i] = Pos;
    }
}

void FRealAvatarPose::WritePose(UPoseableMeshComponent* Mesh)
{
    if (!Mesh)
    {
        return;
    }
    const int32 Num = BoneOrder.Num();
    for (int32 i = 0; i < Num; ++i)
    {
        const FName Name = BoneOrder[i];
        const FTransform& RestT = Rest.FindChecked(Name);
        Mesh->SetBoneTransformByName(Name, FTransform(WorkRot[i], WorkPos[i], RestT.GetScale3D()),
                                     EBoneSpaces::ComponentSpace);
    }
    Mesh->MarkRefreshTransformDirty();
}

void FRealAvatarPose::Apply(UPoseableMeshComponent* Mesh, const AActor* Owner, float Dt, float Speed, bool bAiming,
                            bool bInAir)
{
    if (!Mesh || !Owner || !EnsureCached(Mesh))
    {
        return;
    }
    FDemonAnimLibrary& Lib = LoadAnimLibrary();
    if (Lib.Clips.Num() == 0)
    {
        ApplyProcedural(Mesh, Owner, Dt, Speed, bAiming);
        return;
    }
    // Build per-bone clip order maps lazily (clip order -> cached skeleton order).
    for (auto& Pair : Lib.Clips)
    {
        FDemonAnimClip& Clip = Pair.Value;
        if (Clip.BoneOrderMap.Num() == BoneOrder.Num())
        {
            continue;
        }
        Clip.BoneOrderMap.SetNum(BoneOrder.Num());
        for (int32 i = 0; i < BoneOrder.Num(); ++i)
        {
            Clip.BoneOrderMap[i] = INDEX_NONE;
            for (int32 b = 0; b < Clip.BoneNames.Num(); ++b)
            {
                if (Clip.BoneNames[b] == BoneOrder[i])
                {
                    Clip.BoneOrderMap[i] = b;
                    break;
                }
            }
        }
    }

    const float Sp = FMath::Max(0.0f, Speed);
    FString Want;
    float Rate = 1.0f;
    bool bOneShotActive = OneShotTime > 0.0f;
    if (bOneShotActive)
    {
        OneShotTime -= Dt;
        if (OneShotTime > 0.0f)
        {
            Want = OneShotClip;
        }
        else
        {
            OneShotClip.Reset();
            OneShotTime = 0.0f;
            Current = nullptr;
            CurrentClipName.Reset();
            bOneShotActive = false;
        }
    }
    if (!bOneShotActive)
    {
        if (bInAir)
        {
            Want = TEXT("Jump_Loop");
            Rate = 1.0f;
        }
        else if (bAiming && Sp < 15.0f)
        {
            Want = TEXT("Pistol_Idle_Loop");
            Rate = 1.0f;
        }
        else if (Sp > 640.0f)
        {
            Want = TEXT("Sprint_Loop");
            Rate = FMath::Clamp(Sp / 720.0f, 0.85f, 1.35f);
        }
        else if (Sp > 350.0f)
        {
            Want = TEXT("Jog_Fwd_Loop");
            Rate = FMath::Clamp(Sp / 420.0f, 0.70f, 1.35f);
        }
        else if (Sp > 15.0f)
        {
            Want = TEXT("Walk_Loop");
            Rate = FMath::Clamp(Sp / 190.0f, 0.70f, 1.60f);
        }
        else
        {
            Want = IdleClip.IsEmpty() ? FString(TEXT("Idle_Loop")) : IdleClip;
            Rate = 1.0f;
        }
    }
    if (CurrentClipName != Want || Current == nullptr)
    {
        const bool bHadPose = bHasLastPose;
        CurrentClipName = Want;
        Current = Lib.Clips.Find(Want);
        if (!Current)
        {
            Current = Lib.Clips.Find(TEXT("Idle_Loop"));
            CurrentClipName = TEXT("Idle_Loop");
        }
        ClipTime = 0.0f;
        if (bHadPose)
        {
            BlendRemaining = BlendDuration;
        }
    }
    if (!Current)
    {
        ApplyProcedural(Mesh, Owner, Dt, Speed, bAiming);
        return;
    }
    ClipTime += Dt * Rate;
    if (!Current->bLoop)
    {
        const float Length = static_cast<float>(Current->Frames) / FMath::Max(1.0f, Lib.Fps);
        ClipTime = FMath::Min(ClipTime, Length * 0.999f);
    }

    // While aiming and moving, keep the walk/jog leg cycle but drive the
    // upper body (spine/arms/head/fingers) from the pistol hold clip.
    const FDemonAnimClip* Overlay = nullptr;
    if (!bOneShotActive && !bInAir && bAiming && Sp > 15.0f &&
        (CurrentClipName == TEXT("Walk_Loop") || CurrentClipName == TEXT("Jog_Fwd_Loop") ||
         CurrentClipName == TEXT("Sprint_Loop")))
    {
        Overlay = Lib.Clips.Find(TEXT("Pistol_Idle_Loop"));
    }
    if (Overlay)
    {
        AimOverlayTime += Dt;
    }
    else
    {
        AimOverlayTime = 0.0f;
    }

    EvalPose(*Current, ClipTime, Overlay, AimOverlayTime);

    // Cross-fade from the previous frame's pose whenever the active clip
    // changes (idle<->walk<->jog<->sprint, one-shots and back).
    const int32 Num = BoneOrder.Num();
    if (bHasLastPose && BlendRemaining > 0.0f && LastRot.Num() == Num && LastPos.Num() == Num)
    {
        const float Alpha = 1.0f - FMath::Clamp(BlendRemaining / FMath::Max(BlendDuration, 0.01f), 0.0f, 1.0f);
        for (int32 i = 0; i < Num; ++i)
        {
            WorkRot[i] = FQuat::Slerp(LastRot[i], WorkRot[i], Alpha).GetNormalized();
            WorkPos[i] = FMath::Lerp(LastPos[i], WorkPos[i], Alpha);
        }
        BlendRemaining = FMath::Max(0.0f, BlendRemaining - Dt);
    }
    else
    {
        BlendRemaining = 0.0f;
    }
    WritePose(Mesh);
    LastRot = WorkRot;
    LastPos = WorkPos;
    bHasLastPose = true;
}

// ---------------------------------------------------------------------------
// Procedural fallback (used only when Content/Anim/demon_real_anims.bin is
// missing). The real playback above replaces this during normal play.
// ---------------------------------------------------------------------------
namespace
{
    enum EBoneIdx : int32
    {
        LTHIGH = 0, RTHIGH, LCALF, RCALF, LFOOT, RFOOT,
        LUPPER, RUPPER, LFORE, RFORE, SPINE, BONE_COUNT
    };
    const TCHAR* PoseBoneNames[BONE_COUNT] = {
        TEXT("Bip01-L-Thigh"), TEXT("Bip01-R-Thigh"),
        TEXT("Bip01-L-Calf"), TEXT("Bip01-R-Calf"),
        TEXT("Bip01-L-Foot"), TEXT("Bip01-R-Foot"),
        TEXT("Bip01-L-UpperArm"), TEXT("Bip01-R-UpperArm"),
        TEXT("Bip01-L-Forearm"), TEXT("Bip01-R-Forearm"),
        TEXT("Bip01-Spine"),
    };
}

void FRealAvatarPose::ApplyProcedural(UPoseableMeshComponent* Mesh, const AActor* Owner, float Dt, float Speed, bool bAiming)
{
    if (!Mesh || !Owner)
    {
        return;
    }
    for (int32 i = 0; i < BONE_COUNT; ++i)
    {
        if (!Rest.Contains(FName(PoseBoneNames[i])))
        {
            return;
        }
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
    const float LegAmp = (bRun ? 0.78f : 0.44f) * MoveScale;
    const float SwingL = -LegAmp * SinP;
    const float SwingR = LegAmp * SinP;
    const float KneeAmp = (bRun ? 1.02f : 0.52f) * MoveScale;
    const float KneeL = 0.06f + KneeAmp * FMath::Max(0.0f, FMath::Sin(Phase + 2.1f));
    const float KneeR = 0.06f + KneeAmp * FMath::Max(0.0f, FMath::Sin(Phase + 2.1f + PI));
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
        RollR = -0.82f; SwingR_Arm = -1.18f; ElbowR = -0.50f;
        RollL = 0.95f; SwingL_Arm = -0.40f; ElbowL = -0.62f;
    }
    const float SpineLean = bMoving ? (bRun ? 0.18f : 0.06f) : 0.012f + 0.009f * FMath::Sin(IdleTime * 1.6f);
    auto SetBone = [&](int32 Idx, const FQuat& Delta, const FVector& Pos)
    {
        const FTransform& R = Rest.FindChecked(FName(PoseBoneNames[Idx]));
        const FTransform NewT(Delta * R.GetRotation(), Pos, R.GetScale3D());
        Mesh->SetBoneTransformByName(FName(PoseBoneNames[Idx]), NewT, EBoneSpaces::ComponentSpace);
    };
    {
        const FTransform& R = Rest.FindChecked(FName(PoseBoneNames[SPINE]));
        SetBone(SPINE, FQuat(Right, SpineLean), R.GetLocation());
    }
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

#include "DemonGrenade.h"
#include "DemonAudio.h"
#include "DemonCar.h"
#include "DemonCharacter.h"
#include "DemonEffects.h"
#include "DemonGameState.h"
#include "DemonNPC.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

ADemonGrenade::ADemonGrenade()
{
    PrimaryActorTick.bCanEverTick = true;

    Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
    RootComponent = Mesh;
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetCastShadow(true);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (SphereMesh.Succeeded())
    {
        Mesh->SetStaticMesh(SphereMesh.Object);
    }
    Mesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 0.16f));
}

void ADemonGrenade::BeginPlay()
{
    Super::BeginPlay();
    if (Mesh)
    {
        if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Materials/M_AccentRed.M_AccentRed")))
        {
            Mesh->SetMaterial(0, Mat);
        }
    }
}

void ADemonGrenade::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bExploded)
    {
        return;
    }
    Fuse -= DeltaSeconds;
    if (Fuse <= 0.0f)
    {
        Explode();
        return;
    }
    Velocity.Z -= 980.0f * DeltaSeconds;
    FVector Loc = GetActorLocation();
    Loc += Velocity * DeltaSeconds;
    const float GroundZ = 18.0f;
    if (Loc.Z < GroundZ)
    {
        Loc.Z = GroundZ;
        if (Velocity.Z < -60.0f)
        {
            Velocity.Z = -Velocity.Z * 0.35f;
            Velocity.X *= 0.72f;
            Velocity.Y *= 0.72f;
        }
        else
        {
            Velocity.Z = 0.0f;
            Velocity.X *= 0.80f;
            Velocity.Y *= 0.80f;
        }
    }
    SetActorLocation(Loc);
    SetActorRotation(GetActorRotation() + FRotator(240.0f * DeltaSeconds, 360.0f * DeltaSeconds, 0.0f));
}

void ADemonGrenade::Explode()
{
    if (bExploded)
    {
        return;
    }
    bExploded = true;
    UWorld* World = GetWorld();
    const FVector Loc = GetActorLocation();
    if (!World)
    {
        Destroy();
        return;
    }
    DemonAudio::PlayAt(this, TEXT("SW_Explosion"), Loc, 1.0f, 1.0f, 20000.0f);
    ADemonSpriteFX::SpawnExplosion(World, Loc, 1.0f);

    int32 HitChars = 0;
    int32 HitNpcs = 0;
    int32 HitCars = 0;
    const float R = FMath::Max(100.0f, ExplosionRadius);
    for (TActorIterator<ADemonCharacter> It(World); It; ++It)
    {
        ADemonCharacter* Ch = *It;
        if (!Ch)
        {
            continue;
        }
        const float D = FVector::Dist(Ch->GetActorLocation(), Loc);
        if (D < R)
        {
            const float Falloff = 1.0f - 0.65f * (D / R);
            Ch->TakeHit(BaseDamage * Falloff);
            ++HitChars;
        }
    }
    for (TActorIterator<ADemonNPC> It(World); It; ++It)
    {
        ADemonNPC* Npc = *It;
        if (!Npc || Npc->bDead)
        {
            continue;
        }
        const float D = FVector::Dist(Npc->GetActorLocation(), Loc);
        if (D < R)
        {
            const float Falloff = 1.0f - 0.55f * (D / R);
            Npc->TakeHit(NpcDamage * Falloff);
            ++HitNpcs;
        }
    }
    for (TActorIterator<ADemonCar> It(World); It; ++It)
    {
        ADemonCar* Car = *It;
        if (!Car)
        {
            continue;
        }
        const float D = FVector::Dist(Car->GetActorLocation(), Loc);
        if (D < R)
        {
            const float Falloff = 1.0f - 0.55f * (D / R);
            Car->TakeHit(CarDamage * Falloff);
            ++HitCars;
        }
    }
    if (ADemonGameState* GS = World->GetGameState<ADemonGameState>())
    {
        GS->AddWanted(1);
    }
    UE_LOG(LogTemp, Display, TEXT("DEMON GRENADE: explode at (%.0f, %.0f, %.0f) chars=%d npcs=%d cars=%d"),
           Loc.X, Loc.Y, Loc.Z, HitChars, HitNpcs, HitCars);
    Destroy();
}

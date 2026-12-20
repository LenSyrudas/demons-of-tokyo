#include "DemonHeli.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

ADemonHeli::ADemonHeli()
{
    PrimaryActorTick.bCanEverTick = true;

    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
    RootComponent = Body;
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    Rotor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Rotor"));
    Rotor->SetupAttachment(RootComponent);
    Rotor->SetRelativeLocation(FVector(0.0f, 0.0f, 112.0f));
    Rotor->SetRelativeScale3D(FVector(9.0f, 0.30f, 0.04f));
    Rotor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Rotor->SetCastShadow(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (CubeMesh.Succeeded())
    {
        Rotor->SetStaticMesh(CubeMesh.Object);
    }

    Searchlight = CreateDefaultSubobject<USpotLightComponent>(TEXT("Searchlight"));
    Searchlight->SetupAttachment(RootComponent);
    Searchlight->SetRelativeLocation(FVector(95.0f, -32.0f, -42.0f));
    Searchlight->SetIntensity(14000.0f);
    Searchlight->SetAttenuationRadius(6500.0f);
    Searchlight->SetOuterConeAngle(26.0f);
    Searchlight->SetInnerConeAngle(12.0f);
    Searchlight->SetLightColor(FLinearColor(0.82f, 0.90f, 1.0f));
    Searchlight->SetCastShadows(false);
}

void ADemonHeli::BeginPlay()
{
    Super::BeginPlay();
    if (Rotor)
    {
        if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Materials/M_MetalTN.M_MetalTN")))
        {
            Rotor->SetMaterial(0, Mat);
        }
    }
}

void ADemonHeli::Configure(AActor* InTarget, UStaticMesh* InMesh)
{
    Target = InTarget;
    if (InMesh && Body)
    {
        Body->SetStaticMesh(InMesh);
    }
}

void ADemonHeli::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Age += DeltaSeconds;
    if (Rotor)
    {
        Rotor->SetRelativeRotation(FRotator(0.0f, Age * 1450.0f, 0.0f));
    }
    AActor* T = Target.Get();
    if (!T)
    {
        return;
    }
    const FVector TL = T->GetActorLocation();
    const float Ang = Age * OrbitSpeed;
    FVector Desired = TL + FVector(FMath::Cos(Ang) * OrbitRadius, FMath::Sin(Ang) * OrbitRadius,
                                   OrbitHeight + 110.0f * FMath::Sin(Age * 1.7f));
    FVector Loc = GetActorLocation();
    Loc = FMath::VInterpTo(Loc, Desired, DeltaSeconds, 2.2f);
    FVector ToTarget = TL - Loc;
    ToTarget.Z = 0.0f;
    const float Yaw = ToTarget.SizeSquared() > 1.0f ? ToTarget.Rotation().Yaw : 0.0f;
    SetActorLocationAndRotation(Loc, FRotator(0.0f, Yaw, 0.0f));
    if (Searchlight)
    {
        const FVector Dir = (TL + FVector(0.0f, 0.0f, 60.0f) - Searchlight->GetComponentLocation()).GetSafeNormal();
        Searchlight->SetWorldRotation(Dir.Rotation());
    }
}

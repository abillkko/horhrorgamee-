#include "InstancedProps.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"

AInstancedProps::AInstancedProps()
{
	PrimaryActorTick.bCanEverTick = false;

	Instances = CreateDefaultSubobject<UHierarchicalInstancedStaticMeshComponent>(TEXT("Instances"));
	Instances->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	RootComponent = Instances;
}

void AInstancedProps::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Rebuild();
}

void AInstancedProps::Rebuild()
{
	if (!Instances)
	{
		return;
	}
	Instances->SetStaticMesh(Mesh);
	// По кронам ёлок ходить нельзя — кто на них попадёт, соскользнёт вниз
	const bool bTree = Mesh && Mesh->GetName().Contains(TEXT("Pine"));
	Instances->SetWalkableSlopeOverride(bTree
		? FWalkableSlopeOverride(EWalkableSlopeBehavior::WalkableSlope_Unwalkable, 0.f)
		: FWalkableSlopeOverride());
	Instances->CanCharacterStepUpOn = bTree ? ECB_No : ECB_Yes;
	// Огромный лес: дальние ели и камни растворяются в метели и не рисуются
	Instances->InstanceStartCullDistance = bTree ? 26000 : 9000;
	Instances->InstanceEndCullDistance = bTree ? 30000 : 11000;
	Instances->bCastShadowAsTwoSided = false;
	Instances->SetCanEverAffectNavigation(true);
	Instances->ClearInstances();
	if (Mesh && InstanceTransforms.Num() > 0)
	{
		Instances->AddInstances(InstanceTransforms, false);
	}
}

int32 AInstancedProps::RemoveInstancesNear(const FVector& Center, float Radius)
{
	if (!Instances)
	{
		return 0;
	}
	TArray<int32> ToRemove;
	const float RadiusSq = Radius * Radius;
	for (int32 i = 0; i < Instances->GetInstanceCount(); ++i)
	{
		FTransform T;
		if (Instances->GetInstanceTransform(i, T, true) && FVector::DistSquared2D(T.GetLocation(), Center) < RadiusSq)
		{
			ToRemove.Add(i);
		}
	}
	if (ToRemove.Num() > 0)
	{
		Instances->RemoveInstances(ToRemove);
	}
	return ToRemove.Num();
}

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
	Instances->ClearInstances();
	if (Mesh && InstanceTransforms.Num() > 0)
	{
		Instances->AddInstances(InstanceTransforms, false);
	}
}

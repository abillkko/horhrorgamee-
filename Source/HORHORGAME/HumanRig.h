#pragma once

#include "CoreMinimal.h"
#include "RigLayout.h"

class AActor;
class UMaterialInstanceDynamic;
class USceneComponent;
class UStaticMeshComponent;

/**
 * Персонаж из жёстких частей, как в играх PS1: узлы-суставы (USceneComponent),
 * на каждом — своя модель (SM_Player_Thigh и т.п.). Суставы и модели — из RigLayout.h.
 */
struct FPartRig
{
	TArray<USceneComponent*> Joints;
	TArray<FVector> RestLocations;
	TArray<UStaticMeshComponent*> Meshes;
	TArray<const TCHAR*> Names;

	bool IsBuilt() const { return Joints.Num() > 0; }
	int32 Find(const TCHAR* Name) const;
	USceneComponent* Get(int32 Index) const { return Joints.IsValidIndex(Index) ? Joints[Index] : nullptr; }
};

namespace HorrorRig
{
	/** Собрать риг под Parent. false — каких-то моделей нет в /Game/Environment/Meshes (тогда ничего не создано). */
	bool Build(AActor* Owner, USceneComponent* Parent, TArrayView<const FRigJointDesc> Layout, FPartRig& Out,
		TArray<TObjectPtr<USceneComponent>>& OutParts, bool bCastShadow = true);

	/** Один динамический материал на слот SlotName во всех частях (цвет куртки). */
	UMaterialInstanceDynamic* MakeSlotMaterial(UObject* Outer, const FPartRig& Rig, FName SlotName);
}

/** Что сейчас делает гуманоид — из этого считается поза. */
struct FHumanPoseInput
{
	float Speed = 0.f;          // см/с по земле
	float AimPitch = 0.f;       // взгляд, град (+ вверх)
	bool bMonster = false;
	bool bHoldTorch = false;    // правая рука с факелом
	bool bCarry = false;        // обе руки держат полено
	bool bLying = false;        // оглушён — лежит на снегу
	bool bDragged = false;      // тащат за руки
	bool bInAir = false;
	float Rage = 0.f;           // 0..1: чудовище бросилось в атаку
	float JawOpen = 0.f;        // 0..1
	bool bDragVictim = false;   // чудовище тащит жертву правой рукой
	float Twitch = 0.f;         // 0..1: голову неестественно дёрнуло
};

/** Процедурная анимация гуманоида: шаг, бег, дыхание, взгляд, лежит, тащат. */
struct FHumanAnim
{
	FPartRig Rig;
	int32 Hips = INDEX_NONE;
	int32 Chest = INDEX_NONE;
	int32 Head = INDEX_NONE;
	int32 Jaw = INDEX_NONE;
	int32 Arm[2] = { INDEX_NONE, INDEX_NONE };   // 0 — левая, 1 — правая
	int32 Fore[2] = { INDEX_NONE, INDEX_NONE };
	int32 Thigh[2] = { INDEX_NONE, INDEX_NONE };
	int32 Shin[2] = { INDEX_NONE, INDEX_NONE };
	int32 Foot[2] = { INDEX_NONE, INDEX_NONE };

	float Phase = 0.f;
	float Walk = 0.f;
	float Run = 0.f;
	float Lie = 0.f;
	float Drag = 0.f;
	float Air = 0.f;
	float Hold = 0.f;
	float Carry = 0.f;
	float Time = 0.f;
	float Seed = 0.f;

	bool IsBuilt() const { return Rig.IsBuilt(); }

	/** Найти суставы по именам (после HorrorRig::Build). */
	void Bind();

	void Animate(const FHumanPoseInput& In, float DeltaSeconds);

	/** Компонент головы (для голоса) или nullptr. */
	USceneComponent* HeadComponent() const { return Rig.Get(Head); }
};

#pragma once

#include "CoreMinimal.h"
#include "HorrorArt.generated.h"

class AActor;
class UAudioComponent;
class UMaterialInterface;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** Звери леса (и облики, которые принимает скинволкер). */
UENUM(BlueprintType)
enum class EAnimalKind : uint8
{
	None,
	Deer,    // олень
	Rabbit,  // заяц
	Fox,     // лиса
	Elk,     // лось
	Wolf     // волк
};

UENUM()
enum class EArtShape : uint8
{
	Cube,
	Sphere,
	Cylinder,
	Cone
};

/** Материалы проекта (MI_* из build_map.py). Glow — светится сам. */
UENUM()
enum class EArtMat : uint8
{
	Plain,
	Planks,
	Bark,
	Rock,
	Roof,
	Brick,
	Door,
	Skin,
	Bone,
	Glow
};

/** Звуки, которые игра синтезирует сама (звуковых ассетов в проекте нет). */
UENUM()
enum class ESfx : uint8
{
	Knock,      // стук в стену
	Scream,     // крик скинволкера
	Transform,  // хруст костей при превращении
	Paper,      // шорох бумаги
	Stinger,    // низкий удар — начало главы
	Radio,      // помехи рации
	Ignite,     // огонь вспыхнул
	Howl,       // вой волка
	Crack,      // треск ветки / полена
	DeathScream // предсмертный вой
};

/** Подвижные части процедурного зверя — для простой анимации кодом. */
struct FAnimalRig
{
	USceneComponent* Root = nullptr;
	USceneComponent* Neck = nullptr;
	TArray<USceneComponent*> Legs; // ПЛ, ПП, ЗЛ, ЗП
	float Phase = 0.f;
	float NeckPitch = 0.f;
	float BaseNeckPitch = 0.f;
	float HopHeight = 0.f;
	float StrideLength = 120.f;
};

/**
 * Всё «искусство» без ассетов: детали из базовых фигур движка с материалами проекта,
 * звери, и синтезированные звуки. Если в /Game/Environment/Meshes лежит своя модель
 * (например SM_Deer или SM_Cabin) — игра берёт её вместо фигур.
 */
namespace HorrorArt
{
	UStaticMesh* ShapeMesh(EArtShape Shape);
	UMaterialInterface* Material(EArtMat Mat);

	/** Своя модель из /Game/Environment/Meshes/<Name> или nullptr, если её нет. */
	UStaticMesh* FindUserMesh(const TCHAR* Name);

	/** Деталь: Size — полный размер в см, Loc/Rot — относительно Parent. */
	UStaticMeshComponent* AddPart(AActor* Owner, USceneComponent* Parent, EArtShape Shape, const FVector& Loc,
		const FVector& Size, const FRotator& Rot, const FLinearColor& Color, EArtMat Mat = EArtMat::Plain,
		bool bCollide = false, TArray<TObjectPtr<USceneComponent>>* OutParts = nullptr);

	/** Пустой узел-шарнир (для ног, шеи). */
	USceneComponent* AddPivot(AActor* Owner, USceneComponent* Parent, const FVector& Loc,
		TArray<TObjectPtr<USceneComponent>>* OutParts = nullptr);

	/** Своя модель целиком одной деталью. */
	UStaticMeshComponent* AddMesh(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Loc,
		const FRotator& Rot, bool bCollide, TArray<TObjectPtr<USceneComponent>>* OutParts = nullptr);

	/** Перекрасить деталь (Tint материала). */
	void SetPartColor(UStaticMeshComponent* Part, const FLinearColor& Color);

	/** Зверь мордой в +X, лапы в начале координат Parent. bMonster — светящиеся глаза и чуть крупнее. */
	void BuildAnimal(AActor* Owner, USceneComponent* Parent, EAnimalKind Kind, bool bMonster,
		TArray<TObjectPtr<USceneComponent>>& OutParts, FAnimalRig& OutRig);

	/** Шаг, прыжки зайца, опущенная к снегу голова. */
	void AnimateAnimal(FAnimalRig& Rig, float Speed, float DeltaSeconds, bool bGrazing);

	const TCHAR* AnimalMeshName(EAnimalKind Kind);
	FString AnimalName(EAnimalKind Kind);
	float AnimalCapsuleRadius(EAnimalKind Kind);
	float AnimalCapsuleHalfHeight(EAnimalKind Kind);

	/** Проиграть звук (в мире или 2D). На выделенном сервере ничего не делает. */
	UAudioComponent* PlaySfx(const UObject* WorldContext, ESfx Sfx, const FVector& Location, bool b2D = false,
		float Volume = 1.f, float Range = 4000.f, float Pitch = 1.f);

	/** Цвет куртки словами: «Красный», «Синий»... — так игроки зовут друг друга. */
	FString ColorName(int32 ColorIndex);
}

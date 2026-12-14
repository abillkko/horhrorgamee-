#include "HorrorArt.h"

#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWaveProcedural.h"
#include "TimerManager.h"

namespace
{
	const TCHAR* ShapePaths[] = {
		TEXT("/Engine/BasicShapes/Cube.Cube"),
		TEXT("/Engine/BasicShapes/Sphere.Sphere"),
		TEXT("/Engine/BasicShapes/Cylinder.Cylinder"),
		TEXT("/Engine/BasicShapes/Cone.Cone"),
	};

	const TCHAR* MaterialPaths[] = {
		TEXT("/Game/Environment/Materials/MI_Plain.MI_Plain"),
		TEXT("/Game/Environment/Materials/MI_Planks.MI_Planks"),
		TEXT("/Game/Environment/Materials/MI_Bark.MI_Bark"),
		TEXT("/Game/Environment/Materials/MI_Rock.MI_Rock"),
		TEXT("/Game/Environment/Materials/MI_Roof.MI_Roof"),
		TEXT("/Game/Environment/Materials/MI_Brick.MI_Brick"),
		TEXT("/Game/Environment/Materials/MI_Door.MI_Door"),
		TEXT("/Game/Environment/Materials/MI_Skin.MI_Skin"),
		TEXT("/Game/Environment/Materials/MI_Bone.MI_Bone"),
		TEXT("/Game/Environment/M_PS1_Emissive.M_PS1_Emissive"),
	};

	constexpr int32 SfxRate = 22050;

	void SetupPart(UStaticMeshComponent* Comp, bool bCollide)
	{
		Comp->SetMobility(EComponentMobility::Movable);
		// Крупные твёрдые детали (стены, крыша, камни) отбрасывают тень — иначе луна светит сквозь крышу
		Comp->SetCastShadow(bCollide);
		if (bCollide)
		{
			Comp->SetCollisionProfileName(TEXT("BlockAll"));
			Comp->SetCanEverAffectNavigation(true);
		}
		else
		{
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCanEverAffectNavigation(false);
		}
	}

	// ------------------------------------------------------------ звуки

	float Noise(FRandomStream& R)
	{
		return R.FRandRange(-1.f, 1.f);
	}

	void AddThud(TArray<float>& Out, int32 Start, float Freq, float Decay, float Gain, FRandomStream& R)
	{
		for (int32 i = 0; i < SfxRate / 3 && Start + i < Out.Num(); ++i)
		{
			const float T = i / static_cast<float>(SfxRate);
			const float Env = FMath::Exp(-T / Decay);
			const float Body = FMath::Sin(2.f * PI * Freq * T * (1.f - T * 0.8f));
			const float Click = Noise(R) * FMath::Exp(-T / 0.004f);
			Out[Start + i] += Gain * Env * (Body * 0.85f + Click * 0.6f);
		}
	}

	TArray<float> MakeScream(float Seconds, float StartHz, float EndHz, int32 Seed)
	{
		FRandomStream R(Seed);
		TArray<float> Out;
		Out.SetNumZeroed(FMath::RoundToInt(Seconds * SfxRate));
		double P1 = 0.0, P2 = 0.0;
		float Lp = 0.f;
		for (int32 i = 0; i < Out.Num(); ++i)
		{
			const float T = i / static_cast<float>(SfxRate);
			const float A = T / Seconds;
			const float Hz = FMath::Lerp(StartHz, EndHz, FMath::Pow(A, 0.7f)) * (1.f + 0.04f * FMath::Sin(2.f * PI * 7.f * T));
			P1 += Hz / SfxRate;
			P2 += Hz * 1.013f / SfxRate;
			const float Saw = static_cast<float>(2.0 * (P1 - FMath::FloorToDouble(P1)) - 1.0)
				+ static_cast<float>(2.0 * (P2 - FMath::FloorToDouble(P2)) - 1.0);
			Lp = FMath::Lerp(Lp, Noise(R), 0.35f);
			const float Env = FMath::Min(1.f, T / 0.06f) * FMath::Pow(1.f - A, 0.6f);
			Out[i] = FMath::Tanh((Saw * 0.6f + Lp * 0.8f) * 1.8f) * Env;
		}
		return Out;
	}

	TArray<float> Synthesize(ESfx Sfx)
	{
		FRandomStream R(static_cast<int32>(Sfx) * 7919 + 13);
		TArray<float> Out;
		auto Alloc = [&Out](float Seconds) { Out.SetNumZeroed(FMath::RoundToInt(Seconds * SfxRate)); };

		switch (Sfx)
		{
		case ESfx::Knock:
			Alloc(1.1f);
			for (int32 k = 0; k < 3; ++k)
			{
				AddThud(Out, FMath::RoundToInt((0.05f + k * 0.3f) * SfxRate), 85.f + k * 4.f, 0.05f, 0.9f, R);
			}
			break;

		case ESfx::Scream:
			Out = MakeScream(1.7f, 950.f, 320.f, 7);
			break;

		case ESfx::DeathScream:
			Out = MakeScream(3.2f, 700.f, 110.f, 11);
			break;

		case ESfx::Transform:
		{
			Alloc(1.3f);
			double Phase = 0.0;
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				Phase += (55.f + 25.f * FMath::Sin(T * 13.f)) / SfxRate;
				const float Growl = static_cast<float>(2.0 * (Phase - FMath::FloorToDouble(Phase)) - 1.0);
				Out[i] = Growl * 0.35f * FMath::Sin(PI * T / 1.3f);
			}
			for (int32 k = 0; k < 14; ++k)
			{
				const int32 Start = R.RandRange(0, Out.Num() - 800);
				for (int32 i = 0; i < 700; ++i)
				{
					Out[Start + i] += Noise(R) * FMath::Exp(-i / 90.f) * 0.9f;
				}
			}
			break;
		}

		case ESfx::Paper:
			Alloc(0.45f);
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				const float Env = FMath::Abs(FMath::Sin(T * 2.f * PI * 6.f)) * FMath::Sin(PI * T / 0.45f);
				Out[i] = (Noise(R) - (i > 0 ? Out[i - 1] * 0.3f : 0.f)) * Env * 0.35f;
			}
			break;

		case ESfx::Stinger:
		{
			Alloc(3.2f);
			float Lp = 0.f;
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				Lp = FMath::Lerp(Lp, Noise(R), 0.02f);
				const float Drone = FMath::Sin(2.f * PI * 41.f * T) + 0.7f * FMath::Sin(2.f * PI * 43.5f * T)
					+ 0.3f * FMath::Sin(2.f * PI * 82.f * T);
				const float Env = FMath::Min(1.f, T / 0.02f) * FMath::Exp(-T / 1.1f);
				Out[i] = (Drone * 0.45f + Lp * 2.5f) * Env;
			}
			break;
		}

		case ESfx::Radio:
		{
			Alloc(1.2f);
			float Hp = 0.f, Prev = 0.f;
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				const float N = Noise(R);
				Hp = 0.7f * (Hp + N - Prev);
				Prev = N;
				const float Crackle = R.FRand() < 0.002f ? Noise(R) * 3.f : 0.f;
				Out[i] = (Hp * 0.25f + Crackle) * FMath::Sin(PI * T / 1.2f);
			}
			break;
		}

		case ESfx::Ignite:
		{
			Alloc(1.0f);
			float Lp = 0.f;
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				Lp = FMath::Lerp(Lp, Noise(R), 0.08f + 0.2f * T);
				const float Env = FMath::Min(1.f, T / 0.25f) * FMath::Exp(-FMath::Max(0.f, T - 0.25f) / 0.25f);
				Out[i] = Lp * Env * 1.6f + (R.FRand() < 0.004f ? Noise(R) : 0.f);
			}
			break;
		}

		case ESfx::Howl:
		{
			Alloc(3.0f);
			double Phase = 0.0;
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				const float Hz = 380.f + 220.f * FMath::Sin(PI * FMath::Min(T / 1.4f, 1.f) * 0.5f)
					- 120.f * FMath::Max(0.f, T - 2.0f) + 6.f * FMath::Sin(2.f * PI * 5.f * T);
				Phase += 2.0 * PI * Hz / SfxRate;
				const float Tone = FMath::Sin(static_cast<float>(Phase)) + 0.3f * FMath::Sin(static_cast<float>(2.0 * Phase))
					+ 0.1f * FMath::Sin(static_cast<float>(3.0 * Phase));
				const float Env = FMath::Min(1.f, T / 0.4f) * FMath::Min(1.f, (3.0f - T) / 0.6f);
				Out[i] = Tone * Env * 0.45f;
			}
			break;
		}

		case ESfx::Crack:
			Alloc(0.25f);
			AddThud(Out, 0, 400.f, 0.012f, 0.4f, R);
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				Out[i] += Noise(R) * FMath::Exp(-i / 160.f) * 0.8f;
			}
			break;
		}

		// Нормализуем
		float Peak = 0.001f;
		for (const float V : Out)
		{
			Peak = FMath::Max(Peak, FMath::Abs(V));
		}
		for (float& V : Out)
		{
			V /= Peak;
		}
		return Out;
	}

	const TArray<int16>& GetPcm(ESfx Sfx)
	{
		static TMap<uint8, TArray<int16>> Cache;
		if (const TArray<int16>* Found = Cache.Find(static_cast<uint8>(Sfx)))
		{
			return *Found;
		}
		const TArray<float> Samples = Synthesize(Sfx);
		TArray<int16>& Pcm = Cache.Add(static_cast<uint8>(Sfx));
		Pcm.SetNumUninitialized(Samples.Num());
		for (int32 i = 0; i < Samples.Num(); ++i)
		{
			Pcm[i] = static_cast<int16>(FMath::Clamp(Samples[i] * 26000.f, -32000.f, 32000.f));
		}
		return Pcm;
	}
}

// ------------------------------------------------------------ детали

UStaticMesh* HorrorArt::ShapeMesh(EArtShape Shape)
{
	return LoadObject<UStaticMesh>(nullptr, ShapePaths[static_cast<int32>(Shape)]);
}

UMaterialInterface* HorrorArt::Material(EArtMat Mat)
{
	if (Mat == EArtMat::Glow)
	{
		// Светящийся материал с параметром Tint; в старых сборках карты его нет — берём простой Glow
		if (UMaterialInterface* Emissive = LoadObject<UMaterialInterface>(nullptr, MaterialPaths[static_cast<int32>(Mat)],
				nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			return Emissive;
		}
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Environment/M_PS1_Glow.M_PS1_Glow"), nullptr,
			LOAD_NoWarn | LOAD_Quiet);
	}
	return LoadObject<UMaterialInterface>(nullptr, MaterialPaths[static_cast<int32>(Mat)], nullptr, LOAD_NoWarn | LOAD_Quiet);
}

UStaticMesh* HorrorArt::FindUserMesh(const TCHAR* Name)
{
	const FString Path = FString::Printf(TEXT("/Game/Environment/Meshes/%s.%s"), Name, Name);
	return LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
}

void HorrorArt::SetPartColor(UStaticMeshComponent* Part, const FLinearColor& Color)
{
	if (!Part)
	{
		return;
	}
	UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0));
	if (!Mid)
	{
		Mid = Part->CreateDynamicMaterialInstance(0);
	}
	if (Mid)
	{
		// M_PS1 умножает текстуру на 2 (вершинный цвет 0.5 — «без изменений»), а у базовых фигур он белый
		Mid->SetVectorParameterValue(TEXT("Tint"), Color * 0.5f);
	}
}

UStaticMeshComponent* HorrorArt::AddPart(AActor* Owner, USceneComponent* Parent, EArtShape Shape, const FVector& Loc,
	const FVector& Size, const FRotator& Rot, const FLinearColor& Color, EArtMat Mat, bool bCollide,
	TArray<TObjectPtr<USceneComponent>>* OutParts)
{
	if (!Owner || !Parent)
	{
		return nullptr;
	}
	UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Owner);
	Comp->SetStaticMesh(ShapeMesh(Shape));
	SetupPart(Comp, bCollide);
	Comp->SetupAttachment(Parent);
	Comp->SetRelativeLocationAndRotation(Loc, Rot);
	Comp->SetRelativeScale3D(Size / 100.f);
	if (UMaterialInterface* Base = Material(Mat))
	{
		Comp->SetMaterial(0, Base);
		if (UMaterialInstanceDynamic* Mid = Comp->CreateDynamicMaterialInstance(0, Base))
		{
			// Glow: Tint — это цвет свечения; у остальных — цвет поверх текстуры
			Mid->SetVectorParameterValue(TEXT("Tint"), Mat == EArtMat::Glow ? Color : Color * 0.5f);
		}
	}
	Comp->RegisterComponent();
	Owner->AddInstanceComponent(Comp);
	if (OutParts)
	{
		OutParts->Add(Comp);
	}
	return Comp;
}

USceneComponent* HorrorArt::AddPivot(AActor* Owner, USceneComponent* Parent, const FVector& Loc,
	TArray<TObjectPtr<USceneComponent>>* OutParts)
{
	if (!Owner || !Parent)
	{
		return nullptr;
	}
	USceneComponent* Pivot = NewObject<USceneComponent>(Owner);
	Pivot->SetMobility(EComponentMobility::Movable);
	Pivot->SetupAttachment(Parent);
	Pivot->SetRelativeLocation(Loc);
	Pivot->RegisterComponent();
	Owner->AddInstanceComponent(Pivot);
	if (OutParts)
	{
		OutParts->Add(Pivot);
	}
	return Pivot;
}

UStaticMeshComponent* HorrorArt::AddMesh(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Loc,
	const FRotator& Rot, bool bCollide, TArray<TObjectPtr<USceneComponent>>* OutParts)
{
	if (!Owner || !Parent || !Mesh)
	{
		return nullptr;
	}
	UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Owner);
	Comp->SetStaticMesh(Mesh);
	SetupPart(Comp, bCollide);
	Comp->SetupAttachment(Parent);
	Comp->SetRelativeLocationAndRotation(Loc, Rot);
	Comp->RegisterComponent();
	Owner->AddInstanceComponent(Comp);
	if (OutParts)
	{
		OutParts->Add(Comp);
	}
	return Comp;
}

// ------------------------------------------------------------ звери

const TCHAR* HorrorArt::AnimalMeshName(EAnimalKind Kind)
{
	switch (Kind)
	{
	case EAnimalKind::Deer: return TEXT("SM_Deer");
	case EAnimalKind::Rabbit: return TEXT("SM_Rabbit");
	case EAnimalKind::Fox: return TEXT("SM_Fox");
	case EAnimalKind::Elk: return TEXT("SM_Elk");
	case EAnimalKind::Wolf: return TEXT("SM_Wolf");
	default: return TEXT("");
	}
}

FString HorrorArt::AnimalName(EAnimalKind Kind)
{
	switch (Kind)
	{
	case EAnimalKind::Deer: return TEXT("олень");
	case EAnimalKind::Rabbit: return TEXT("заяц");
	case EAnimalKind::Fox: return TEXT("лиса");
	case EAnimalKind::Elk: return TEXT("лось");
	case EAnimalKind::Wolf: return TEXT("волк");
	default: return TEXT("зверь");
	}
}

float HorrorArt::AnimalCapsuleRadius(EAnimalKind Kind)
{
	switch (Kind)
	{
	case EAnimalKind::Rabbit: return 16.f;
	case EAnimalKind::Fox: return 22.f;
	case EAnimalKind::Wolf: return 30.f;
	case EAnimalKind::Elk: return 50.f;
	default: return 36.f;
	}
}

float HorrorArt::AnimalCapsuleHalfHeight(EAnimalKind Kind)
{
	switch (Kind)
	{
	case EAnimalKind::Rabbit: return 20.f;
	case EAnimalKind::Fox: return 28.f;
	case EAnimalKind::Wolf: return 45.f;
	case EAnimalKind::Elk: return 112.f;
	default: return 78.f;
	}
}

namespace
{
	struct FAnimalBuild
	{
		AActor* Owner;
		USceneComponent* Root;
		TArray<TObjectPtr<USceneComponent>>* Parts;
		FAnimalRig* Rig;
		bool bMonster;

		UStaticMeshComponent* Part(USceneComponent* Parent, EArtShape Shape, const FVector& Loc, const FVector& Size,
			const FRotator& Rot, const FLinearColor& Color, EArtMat Mat = EArtMat::Plain) const
		{
			return HorrorArt::AddPart(Owner, Parent, Shape, Loc, Size, Rot, Color, Mat, false, Parts);
		}
	};

	struct FQuadruped
	{
		float BodyLen, BodyW, BodyH, LegLen, LegDia;
		float NeckLen, NeckAngle, HeadLen, HeadW, HeadH;
		FLinearColor Fur, Legs;
	};

	/** Тело, ноги-шарниры, шея с головой. Возвращает узел головы. */
	USceneComponent* BuildQuadruped(const FAnimalBuild& B, const FQuadruped& Q)
	{
		const float BodyZ = Q.LegLen + Q.BodyH * 0.5f - 3.f;
		B.Part(B.Root, EArtShape::Cube, FVector(0.f, 0.f, BodyZ), FVector(Q.BodyLen, Q.BodyW, Q.BodyH), FRotator::ZeroRotator, Q.Fur);
		// светлое брюхо
		B.Part(B.Root, EArtShape::Cube, FVector(0.f, 0.f, BodyZ - Q.BodyH * 0.42f),
			FVector(Q.BodyLen * 0.8f, Q.BodyW * 0.85f, Q.BodyH * 0.2f), FRotator::ZeroRotator, Q.Fur * 1.5f);

		const float Hx = Q.BodyLen * 0.38f;
		const float Hy = Q.BodyW * 0.3f;
		const FVector Hips[] = { FVector(Hx, -Hy, Q.LegLen), FVector(Hx, Hy, Q.LegLen), FVector(-Hx, -Hy, Q.LegLen), FVector(-Hx, Hy, Q.LegLen) };
		for (const FVector& Hip : Hips)
		{
			USceneComponent* Pivot = HorrorArt::AddPivot(B.Owner, B.Root, Hip, B.Parts);
			B.Part(Pivot, EArtShape::Cylinder, FVector(0.f, 0.f, -Q.LegLen * 0.5f), FVector(Q.LegDia, Q.LegDia, Q.LegLen),
				FRotator::ZeroRotator, Q.Legs);
			B.Part(Pivot, EArtShape::Cube, FVector(Q.LegDia * 0.2f, 0.f, -Q.LegLen + Q.LegDia * 0.3f),
				FVector(Q.LegDia * 1.4f, Q.LegDia * 1.1f, Q.LegDia * 0.6f), FRotator::ZeroRotator, Q.Legs * 0.5f);
			B.Rig->Legs.Add(Pivot);
		}
		B.Rig->StrideLength = FMath::Max(Q.LegLen * 1.6f, 30.f);

		// Шея растёт вперёд-вверх под углом NeckAngle; голова — на её конце
		USceneComponent* Neck = HorrorArt::AddPivot(B.Owner, B.Root, FVector(Q.BodyLen * 0.42f, 0.f, BodyZ + Q.BodyH * 0.25f), B.Parts);
		const float A = FMath::DegreesToRadians(Q.NeckAngle);
		const FVector NeckDir(FMath::Cos(A), 0.f, FMath::Sin(A));
		if (Q.NeckLen > 1.f)
		{
			B.Part(Neck, EArtShape::Cube, NeckDir * Q.NeckLen * 0.5f, FVector(Q.HeadW * 0.8f, Q.HeadW * 0.75f, Q.NeckLen),
				FRotator(Q.NeckAngle - 90.f, 0.f, 0.f), Q.Fur);
		}
		USceneComponent* Head = HorrorArt::AddPivot(B.Owner, Neck, NeckDir * Q.NeckLen, B.Parts);
		B.Part(Head, EArtShape::Cube, FVector(Q.HeadLen * 0.35f, 0.f, 0.f), FVector(Q.HeadLen, Q.HeadW, Q.HeadH), FRotator::ZeroRotator, Q.Fur);

		// Глаза: у настоящих — чёрные, у скинволкера — светятся отражённым светом
		const float EyeSize = FMath::Max(Q.HeadW * 0.16f, 2.5f);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector EyeLoc(Q.HeadLen * 0.55f, Side * Q.HeadW * 0.5f, Q.HeadH * 0.2f);
			if (B.bMonster)
			{
				B.Part(Head, EArtShape::Sphere, EyeLoc, FVector(EyeSize * 1.3f), FRotator::ZeroRotator,
					FLinearColor(1.f, 0.82f, 0.35f) * 3.f, EArtMat::Glow);
			}
			else
			{
				B.Part(Head, EArtShape::Sphere, EyeLoc, FVector(EyeSize), FRotator::ZeroRotator, FLinearColor(0.02f, 0.02f, 0.02f));
			}
		}
		B.Rig->Neck = Neck;
		return Head;
	}
}

void HorrorArt::BuildAnimal(AActor* Owner, USceneComponent* Parent, EAnimalKind Kind, bool bMonster,
	TArray<TObjectPtr<USceneComponent>>& OutParts, FAnimalRig& OutRig)
{
	OutRig = FAnimalRig();
	if (!Owner || !Parent || Kind == EAnimalKind::None)
	{
		return;
	}
	USceneComponent* Root = AddPivot(Owner, Parent, FVector::ZeroVector, &OutParts);
	OutRig.Root = Root;
	if (bMonster)
	{
		Root->SetRelativeScale3D(FVector(1.12f)); // чуть крупнее настоящего — заметит не каждый
	}

	// Своя модель (SM_Deer и т.п.) — без шарниров, только покачивание
	if (UStaticMesh* UserMesh = FindUserMesh(AnimalMeshName(Kind)))
	{
		AddMesh(Owner, Root, UserMesh, FVector::ZeroVector, FRotator::ZeroRotator, false, &OutParts);
		if (bMonster)
		{
			const float H = AnimalCapsuleHalfHeight(Kind) * 2.f;
			for (const float Side : { -1.f, 1.f })
			{
				AddPart(Owner, Root, EArtShape::Sphere, FVector(AnimalCapsuleRadius(Kind) * 1.6f, Side * 6.f, H * 0.8f),
					FVector(4.f), FRotator::ZeroRotator, FLinearColor(1.f, 0.82f, 0.35f) * 3.f, EArtMat::Glow, false, &OutParts);
			}
		}
		OutRig.HopHeight = Kind == EAnimalKind::Rabbit ? 14.f : 0.f;
		return;
	}

	const FAnimalBuild B{ Owner, Root, &OutParts, &OutRig, bMonster };
	switch (Kind)
	{
	case EAnimalKind::Deer:
	{
		const FLinearColor Fur(0.42f, 0.28f, 0.17f);
		USceneComponent* Head = BuildQuadruped(B, { 105.f, 38.f, 44.f, 78.f, 8.f, 55.f, 60.f, 34.f, 17.f, 19.f, Fur, Fur * 0.8f });
		B.Part(Head, EArtShape::Cube, FVector(30.f, 0.f, -4.f), FVector(16.f, 11.f, 11.f), FRotator::ZeroRotator, Fur * 0.6f);
		for (const float Side : { -1.f, 1.f })
		{
			B.Part(Head, EArtShape::Cone, FVector(-2.f, Side * 10.f, 14.f), FVector(6.f, 4.f, 16.f), FRotator(0.f, 0.f, Side * -35.f), Fur);
			// рога: ствол и два отростка
			const FLinearColor Antler(0.75f, 0.68f, 0.55f);
			B.Part(Head, EArtShape::Cylinder, FVector(2.f, Side * 7.f, 26.f), FVector(3.f, 3.f, 34.f), FRotator(-15.f, 0.f, Side * -25.f), Antler, EArtMat::Bone);
			B.Part(Head, EArtShape::Cylinder, FVector(10.f, Side * 13.f, 36.f), FVector(2.5f, 2.5f, 18.f), FRotator(-55.f, 0.f, Side * -20.f), Antler, EArtMat::Bone);
			B.Part(Head, EArtShape::Cylinder, FVector(-2.f, Side * 17.f, 44.f), FVector(2.5f, 2.5f, 16.f), FRotator(20.f, 0.f, Side * -45.f), Antler, EArtMat::Bone);
		}
		B.Part(Root, EArtShape::Cube, FVector(-56.f, 0.f, 112.f), FVector(8.f, 10.f, 14.f), FRotator(30.f, 0.f, 0.f), FLinearColor(0.9f, 0.88f, 0.85f));
		OutRig.BaseNeckPitch = 0.f;
		break;
	}
	case EAnimalKind::Elk:
	{
		const FLinearColor Fur(0.22f, 0.15f, 0.1f);
		USceneComponent* Head = BuildQuadruped(B, { 165.f, 58.f, 78.f, 112.f, 13.f, 50.f, 35.f, 58.f, 25.f, 30.f, Fur, Fur * 0.75f });
		B.Part(Root, EArtShape::Cube, FVector(45.f, 0.f, 112.f + 78.f + 10.f), FVector(60.f, 40.f, 30.f), FRotator(-10.f, 0.f, 0.f), Fur); // горб
		B.Part(Head, EArtShape::Cube, FVector(48.f, 0.f, -10.f), FVector(30.f, 22.f, 26.f), FRotator(-15.f, 0.f, 0.f), Fur * 0.85f); // нос
		B.Part(Head, EArtShape::Cube, FVector(25.f, 0.f, -30.f), FVector(8.f, 8.f, 22.f), FRotator::ZeroRotator, Fur * 0.9f); // бородка
		for (const float Side : { -1.f, 1.f })
		{
			const FLinearColor Antler(0.7f, 0.63f, 0.5f);
			B.Part(Head, EArtShape::Cube, FVector(0.f, Side * 38.f, 26.f), FVector(28.f, 50.f, 5.f), FRotator(0.f, 0.f, Side * -25.f), Antler, EArtMat::Bone);
			B.Part(Head, EArtShape::Cube, FVector(-4.f, Side * 56.f, 40.f), FVector(20.f, 12.f, 20.f), FRotator(0.f, 0.f, Side * -40.f), Antler, EArtMat::Bone);
			B.Part(Head, EArtShape::Cone, FVector(-6.f, Side * 14.f, 18.f), FVector(8.f, 5.f, 14.f), FRotator(0.f, 0.f, Side * -60.f), Fur);
		}
		break;
	}
	case EAnimalKind::Wolf:
	{
		const FLinearColor Fur(0.36f, 0.36f, 0.38f);
		USceneComponent* Head = BuildQuadruped(B, { 92.f, 27.f, 32.f, 52.f, 7.f, 22.f, 25.f, 28.f, 18.f, 18.f, Fur, Fur * 0.8f });
		B.Part(Head, EArtShape::Cube, FVector(28.f, 0.f, -4.f), FVector(20.f, 10.f, 9.f), FRotator::ZeroRotator, Fur * 0.7f);
		for (const float Side : { -1.f, 1.f })
		{
			B.Part(Head, EArtShape::Cone, FVector(2.f, Side * 6.f, 13.f), FVector(7.f, 6.f, 12.f), FRotator::ZeroRotator, Fur);
		}
		B.Part(Root, EArtShape::Cylinder, FVector(-60.f, 0.f, 60.f), FVector(9.f, 9.f, 42.f), FRotator(-65.f, 0.f, 0.f), Fur);
		OutRig.BaseNeckPitch = -5.f;
		break;
	}
	case EAnimalKind::Fox:
	{
		const FLinearColor Fur(0.78f, 0.36f, 0.1f);
		USceneComponent* Head = BuildQuadruped(B, { 56.f, 18.f, 20.f, 28.f, 5.f, 10.f, 30.f, 20.f, 15.f, 14.f, Fur, FLinearColor(0.08f, 0.06f, 0.05f) });
		B.Part(Head, EArtShape::Cube, FVector(20.f, 0.f, -3.f), FVector(13.f, 7.f, 6.f), FRotator::ZeroRotator, FLinearColor(0.9f, 0.85f, 0.8f));
		for (const float Side : { -1.f, 1.f })
		{
			B.Part(Head, EArtShape::Cone, FVector(0.f, Side * 5.f, 11.f), FVector(7.f, 5.f, 11.f), FRotator::ZeroRotator, Fur);
		}
		B.Part(Root, EArtShape::Cylinder, FVector(-46.f, 0.f, 30.f), FVector(13.f, 13.f, 44.f), FRotator(-75.f, 0.f, 0.f), Fur);
		B.Part(Root, EArtShape::Sphere, FVector(-68.f, 0.f, 25.f), FVector(13.f), FRotator::ZeroRotator, FLinearColor(0.95f, 0.93f, 0.9f));
		break;
	}
	case EAnimalKind::Rabbit:
	{
		const FLinearColor Fur(0.86f, 0.86f, 0.88f); // беляк — зимой белый
		B.Part(Root, EArtShape::Sphere, FVector(0.f, 0.f, 17.f), FVector(36.f, 22.f, 24.f), FRotator::ZeroRotator, Fur);
		B.Part(Root, EArtShape::Sphere, FVector(-17.f, 0.f, 19.f), FVector(9.f), FRotator::ZeroRotator, FLinearColor(1.f, 1.f, 1.f));
		USceneComponent* Neck = AddPivot(Owner, Root, FVector(14.f, 0.f, 24.f), &OutParts);
		B.Part(Neck, EArtShape::Sphere, FVector(5.f, 0.f, 3.f), FVector(17.f, 14.f, 15.f), FRotator::ZeroRotator, Fur);
		for (const float Side : { -1.f, 1.f })
		{
			B.Part(Neck, EArtShape::Cube, FVector(-1.f, Side * 4.f, 17.f), FVector(4.f, 3.f, 17.f), FRotator(-15.f, 0.f, Side * -10.f), Fur);
			B.Part(Neck, EArtShape::Cube, FVector(-1.f, Side * 4.f, 25.f), FVector(4.2f, 3.2f, 3.f), FRotator(-15.f, 0.f, Side * -10.f), FLinearColor(0.05f, 0.05f, 0.05f));
			const FVector EyeLoc(11.f, Side * 6.f, 6.f);
			if (bMonster)
			{
				B.Part(Neck, EArtShape::Sphere, EyeLoc, FVector(3.5f), FRotator::ZeroRotator, FLinearColor(1.f, 0.82f, 0.35f) * 3.f, EArtMat::Glow);
			}
			else
			{
				B.Part(Neck, EArtShape::Sphere, EyeLoc, FVector(2.5f), FRotator::ZeroRotator, FLinearColor(0.02f, 0.02f, 0.02f));
			}
			B.Part(Root, EArtShape::Cube, FVector(-8.f, Side * 7.f, 4.f), FVector(16.f, 5.f, 7.f), FRotator::ZeroRotator, Fur);
			B.Part(Root, EArtShape::Cube, FVector(10.f, Side * 5.f, 4.f), FVector(6.f, 4.f, 8.f), FRotator::ZeroRotator, Fur);
		}
		OutRig.Neck = Neck;
		OutRig.HopHeight = 14.f;
		OutRig.StrideLength = 60.f;
		break;
	}
	default:
		break;
	}
}

void HorrorArt::AnimateAnimal(FAnimalRig& Rig, float Speed, float DeltaSeconds, bool bGrazing)
{
	if (!Rig.Root)
	{
		return;
	}
	const bool bMoving = Speed > 15.f;
	if (bMoving)
	{
		// Фаза шага — по пройденному пути: ноги не «скользят» на любой скорости
		Rig.Phase += DeltaSeconds * Speed / Rig.StrideLength * 2.f * PI;
	}
	else
	{
		Rig.Phase = FMath::FInterpTo(Rig.Phase, FMath::RoundToFloat(Rig.Phase / PI) * PI, DeltaSeconds, 6.f);
	}
	const float Swing = FMath::Clamp(Speed / 160.f, 0.f, 1.f) * (Speed > 400.f ? 38.f : 26.f);
	for (int32 i = 0; i < Rig.Legs.Num(); ++i)
	{
		if (Rig.Legs[i])
		{
			// диагональные пары ног шагают вместе
			const float Offset = (i == 0 || i == 3) ? 0.f : PI;
			Rig.Legs[i]->SetRelativeRotation(FRotator(FMath::Sin(Rig.Phase + Offset) * Swing, 0.f, 0.f));
		}
	}
	float Z = 0.f;
	if (Rig.HopHeight > 0.f && bMoving)
	{
		Z = FMath::Abs(FMath::Sin(Rig.Phase * 0.5f)) * Rig.HopHeight * FMath::Clamp(Speed / 200.f, 0.4f, 1.3f);
	}
	else if (bMoving)
	{
		Z = FMath::Abs(FMath::Sin(Rig.Phase)) * FMath::Min(Speed * 0.006f, 4.f);
	}
	Rig.Root->SetRelativeLocation(FVector(0.f, 0.f, Z));
	if (Rig.Neck)
	{
		const float Want = Rig.BaseNeckPitch + (bGrazing && !bMoving ? -62.f : 0.f);
		Rig.NeckPitch = FMath::FInterpTo(Rig.NeckPitch, Want, DeltaSeconds, 3.f);
		const FRotator Current = Rig.Neck->GetRelativeRotation();
		Rig.Neck->SetRelativeRotation(FRotator(Rig.NeckPitch, Current.Yaw, Current.Roll));
	}
}

// ------------------------------------------------------------ звук

UAudioComponent* HorrorArt::PlaySfx(const UObject* WorldContext, ESfx Sfx, const FVector& Location, bool b2D,
	float Volume, float Range, float Pitch)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return nullptr;
	}
	const TArray<int16>& Pcm = GetPcm(Sfx);
	if (Pcm.Num() == 0)
	{
		return nullptr;
	}
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(World);
	Wave->SetSampleRate(SfxRate);
	Wave->NumChannels = 1;
	Wave->Duration = Pcm.Num() / static_cast<float>(SfxRate);
	Wave->SoundGroup = SOUNDGROUP_Effects;
	Wave->bLooping = false;
	Wave->QueueAudio(reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * sizeof(int16));

	UAudioComponent* Audio = nullptr;
	if (b2D)
	{
		Audio = UGameplayStatics::SpawnSound2D(World, Wave, Volume, Pitch);
	}
	else
	{
		USoundAttenuation* Att = NewObject<USoundAttenuation>(World);
		Att->Attenuation.bAttenuate = true;
		Att->Attenuation.bSpatialize = true;
		Att->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
		Att->Attenuation.AttenuationShapeExtents = FVector(Range * 0.1f, 0.f, 0.f);
		Att->Attenuation.FalloffDistance = Range * 0.9f;
		Audio = UGameplayStatics::SpawnSoundAtLocation(World, Wave, Location, FRotator::ZeroRotator, Volume, Pitch, 0.f, Att);
	}
	if (Audio)
	{
		// Процедурный звук сам не заканчивается — останавливаем по длительности
		TWeakObjectPtr<UAudioComponent> Weak = Audio;
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, [Weak]()
		{
			if (Weak.IsValid())
			{
				Weak->Stop();
			}
		}, Wave->Duration / FMath::Max(Pitch, 0.1f) + 0.2f, false);
	}
	return Audio;
}

FString HorrorArt::ColorName(int32 ColorIndex)
{
	static const TCHAR* Names[] = { TEXT("Красный"), TEXT("Синий"), TEXT("Жёлтый"), TEXT("Зелёный") };
	return Names[((ColorIndex % 4) + 4) % 4];
}

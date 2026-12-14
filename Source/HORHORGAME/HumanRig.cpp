#include "HumanRig.h"

#include "HorrorArt.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

int32 FPartRig::Find(const TCHAR* Name) const
{
	for (int32 i = 0; i < Names.Num(); ++i)
	{
		if (FCString::Stricmp(Names[i], Name) == 0)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

bool HorrorRig::Build(AActor* Owner, USceneComponent* Parent, TArrayView<const FRigJointDesc> Layout, FPartRig& Out,
	TArray<TObjectPtr<USceneComponent>>& OutParts, bool bCastShadow)
{
	Out = FPartRig();
	if (!Owner || !Parent)
	{
		return false;
	}
	TArray<UStaticMesh*> Meshes;
	Meshes.SetNumZeroed(Layout.Num());
	for (int32 i = 0; i < Layout.Num(); ++i)
	{
		if (Layout[i].Mesh)
		{
			Meshes[i] = HorrorArt::FindUserMesh(Layout[i].Mesh);
			if (!Meshes[i])
			{
				return false; // моделей нет — пусть вызывающий возьмёт запасной вариант
			}
		}
	}
	for (int32 i = 0; i < Layout.Num(); ++i)
	{
		const FRigJointDesc& J = Layout[i];
		USceneComponent* JointParent = J.Parent >= 0 && Out.Joints.IsValidIndex(J.Parent) ? Out.Joints[J.Parent] : Parent;
		const FVector Loc(J.X, J.Y, J.Z);
		USceneComponent* Joint = HorrorArt::AddPivot(Owner, JointParent, Loc, &OutParts);
		Out.Joints.Add(Joint);
		Out.RestLocations.Add(Loc);
		Out.Names.Add(J.Name);
		if (Meshes[i])
		{
			UStaticMeshComponent* Mesh = HorrorArt::AddMesh(Owner, Joint, Meshes[i], FVector::ZeroVector, FRotator::ZeroRotator,
				false, &OutParts);
			if (J.bMirror)
			{
				Mesh->SetRelativeScale3D(FVector(1.f, -1.f, 1.f)); // правая сторона — зеркало левой
			}
			Mesh->SetCastShadow(bCastShadow);
			Out.Meshes.Add(Mesh);
		}
	}
	return true;
}

UMaterialInstanceDynamic* HorrorRig::MakeSlotMaterial(UObject* Outer, const FPartRig& Rig, FName SlotName)
{
	UMaterialInstanceDynamic* MID = nullptr;
	const FString SlotString = SlotName.ToString();
	for (UStaticMeshComponent* Mesh : Rig.Meshes)
	{
		if (!Mesh)
		{
			continue;
		}
		int32 Index = Mesh->GetMaterialIndex(SlotName);
		if (Index == INDEX_NONE)
		{
			// Имя слота могло не сохраниться — ищем по имени назначенного материала
			for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
			{
				const UMaterialInterface* Mat = Mesh->GetMaterial(i);
				if (Mat && Mat->GetName() == SlotString)
				{
					Index = i;
					break;
				}
			}
		}
		if (Index == INDEX_NONE)
		{
			continue;
		}
		if (!MID)
		{
			MID = UMaterialInstanceDynamic::Create(Mesh->GetMaterial(Index), Outer);
		}
		Mesh->SetMaterial(Index, MID);
	}
	return MID;
}

// ---------------------------------------------------------------- анимация

void FHumanAnim::Bind()
{
	Hips = Rig.Find(TEXT("Hips"));
	Chest = Rig.Find(TEXT("Chest"));
	Head = Rig.Find(TEXT("Head"));
	Jaw = Rig.Find(TEXT("Jaw"));
	const TCHAR* Sides[2] = { TEXT("L"), TEXT("R") };
	for (int32 i = 0; i < 2; ++i)
	{
		Arm[i] = Rig.Find(*FString::Printf(TEXT("UpperArm_%s"), Sides[i]));
		Fore[i] = Rig.Find(*FString::Printf(TEXT("LowerArm_%s"), Sides[i]));
		Thigh[i] = Rig.Find(*FString::Printf(TEXT("Thigh_%s"), Sides[i]));
		Shin[i] = Rig.Find(*FString::Printf(TEXT("Shin_%s"), Sides[i]));
		Foot[i] = Rig.Find(*FString::Printf(TEXT("Foot_%s"), Sides[i]));
	}
	Seed = FMath::FRandRange(0.f, 100.f);
}

namespace
{
	void SetRot(const FPartRig& Rig, int32 Index, float Pitch, float Yaw = 0.f, float Roll = 0.f)
	{
		if (USceneComponent* C = Rig.Get(Index))
		{
			C->SetRelativeRotation(FRotator(Pitch, Yaw, Roll));
		}
	}

	void SetOffset(const FPartRig& Rig, int32 Index, const FVector& Offset)
	{
		if (USceneComponent* C = Rig.Get(Index))
		{
			C->SetRelativeLocation(Rig.RestLocations[Index] + Offset);
		}
	}
}

void FHumanAnim::Animate(const FHumanPoseInput& In, float Dt)
{
	if (!Rig.IsBuilt() || Dt <= 0.f)
	{
		return;
	}
	Time += Dt;
	const bool bM = In.bMonster;

	// Плавные веса состояний — позы перетекают друг в друга
	const float RunFrom = bM ? 480.f : 330.f;
	Walk = FMath::FInterpTo(Walk, FMath::Clamp(In.Speed / 110.f, 0.f, 1.f), Dt, 8.f);
	Run = FMath::FInterpTo(Run, FMath::Clamp((In.Speed - RunFrom) / 200.f, 0.f, 1.f), Dt, 5.f);
	Lie = FMath::FInterpTo(Lie, In.bLying || In.bDragged ? 1.f : 0.f, Dt, 5.f);
	Drag = FMath::FInterpTo(Drag, In.bDragged ? 1.f : 0.f, Dt, 5.f);
	Air = FMath::FInterpTo(Air, In.bInAir ? 1.f : 0.f, Dt, 10.f);
	Hold = FMath::FInterpTo(Hold, In.bHoldTorch ? 1.f : 0.f, Dt, 6.f);
	Carry = FMath::FInterpTo(Carry, In.bCarry ? 1.f : 0.f, Dt, 6.f);

	// Фаза шага — по пройденному пути: ноги не скользят на любой скорости
	const float Stride = FMath::Lerp(bM ? 230.f : 150.f, bM ? 340.f : 210.f, Run);
	if (In.Speed > 5.f && !In.bInAir)
	{
		Phase += Dt * In.Speed / Stride * 2.f * PI;
		if (Phase > 200.f * PI)
		{
			Phase -= 200.f * PI;
		}
	}
	else if (!In.bInAir)
	{
		Phase = FMath::FInterpTo(Phase, FMath::RoundToFloat(Phase / PI) * PI, Dt, 4.f);
	}

	const float Up = 1.f - Lie;
	const float W = Walk * Up * (1.f - Air);
	const float S = FMath::Sin(Phase);
	const float C = FMath::Cos(Phase);
	const float Breath = FMath::Sin(Time * (bM ? 2.6f : 1.6f) + Seed);
	const float Noise = FMath::PerlinNoise1D(Time * 6.f + Seed);

	// ---- таз: покачивание, подпрыгивание; лёжа — на спине
	{
		const float Bob = (FMath::Abs(C) - 0.6f) * FMath::Lerp(bM ? 4.f : 2.5f, bM ? 10.f : 6.f, Run) * W;
		const float RestZ = Rig.RestLocations.IsValidIndex(Hips) ? Rig.RestLocations[Hips].Z : 0.f;
		const float LieDrop = (RestZ - (bM ? 30.f : 14.f)) * Lie;
		const float Shake = Drag * FMath::PerlinNoise1D(Time * 9.f + Seed) * 6.f;
		SetOffset(Rig, Hips, FVector(0.f, 0.f, Bob - LieDrop + Shake - Air * 4.f));
		SetRot(Rig, Hips, Lie * 84.f + Shake, S * 6.f * W, S * 2.5f * W);
	}

	// ---- корпус: наклон на бегу, дыхание, поворот против шага, взгляд
	const float Aim = FMath::Clamp(In.AimPitch, -60.f, 60.f) * Up;
	{
		float Lean = -FMath::Lerp(2.f, 12.f, Run) * W;
		if (bM)
		{
			Lean = -FMath::Lerp(0.f, 24.f, Run) * W - In.Rage * 8.f;
		}
		const float Pitch = Lean + Breath * (bM ? 2.5f : 1.2f) + Aim * 0.25f - Carry * 4.f;
		SetRot(Rig, Chest, Pitch, -S * 7.f * W, 0.f);
	}

	// ---- голова: смотрит туда же, куда игрок; у чудовища — рывки и «осматривание»
	{
		float Pitch = Aim * 0.55f + FMath::Lerp(2.f, 12.f, Run) * W * 0.6f;
		float Yaw = 0.f;
		float Roll = In.Twitch * 55.f;
		if (bM)
		{
			Pitch = FMath::Lerp(0.f, 18.f, Run) * W + Noise * 6.f * (0.3f + In.Rage);
			Yaw = FMath::Sin(Time * 0.45f + Seed) * 18.f * (1.f - W) + Noise * 10.f * In.Rage;
			Roll += FMath::PerlinNoise1D(Time * 1.3f + Seed * 2.f) * 12.f;
		}
		if (Lie > 0.01f)
		{
			Pitch = FMath::Lerp(Pitch, -20.f, Lie);
			Roll = FMath::Lerp(Roll, Drag > 0.5f ? Noise * 25.f : 18.f, Lie);
		}
		SetRot(Rig, Head, Pitch, Yaw, Roll);
	}
	if (Jaw != INDEX_NONE)
	{
		SetRot(Rig, Jaw, -(In.JawOpen * 42.f + (Breath + 1.f) * 2.f));
	}

	// ---- ноги
	for (int32 i = 0; i < 2; ++i)
	{
		const float Ph = Phase + (i ? PI : 0.f);
		const float Ls = FMath::Sin(Ph);
		const float Lc = FMath::Cos(Ph);
		const float Amp = FMath::Lerp(bM ? 26.f : 24.f, bM ? 46.f : 40.f, Run);
		float ThighP = Ls * Amp * W;
		float KneeP = -(FMath::Lerp(5.f, 12.f, Run) * W + FMath::Lerp(35.f, 85.f, Run) * FMath::Max(0.f, Lc) * W);
		// прыжок — ноги поджаты
		ThighP += Air * (i ? 30.f : 45.f);
		KneeP -= Air * 60.f;
		// лёжа: ноги чуть согнуты и разведены
		ThighP = FMath::Lerp(ThighP, i ? 18.f : 6.f, Lie);
		KneeP = FMath::Lerp(KneeP, i ? -30.f : -12.f, Lie);
		const float Out = (i ? -1.f : 1.f) * Lie * 8.f;
		SetRot(Rig, Thigh[i], ThighP, 0.f, Out);
		SetRot(Rig, Shin[i], KneeP);
		SetRot(Rig, Foot[i], -KneeP * 0.7f);
	}

	// ---- руки: против ног; факел, полено; у чудовища — висят и болтаются
	for (int32 i = 0; i < 2; ++i)
	{
		const float Side = i ? -1.f : 1.f; // наружу: у левой руки roll +, у правой −
		const float Ph = Phase + (i ? 0.f : PI);
		const float Swing = FMath::Sin(Ph) * FMath::Lerp(bM ? 16.f : 20.f, bM ? 62.f : 50.f, Run) * W;
		float ArmP = Swing;
		float ArmR = Side * (bM ? 4.f : 6.f);
		float ForeP = 8.f + FMath::Lerp(6.f, 70.f, Run) * W + FMath::Max(0.f, FMath::Sin(Ph)) * 10.f * W;
		if (bM)
		{
			// Длинные руки отстают и болтаются; в атаке тянутся когтями вперёд
			ForeP = 6.f + FMath::Lerp(4.f, 30.f, Run) * W + FMath::PerlinNoise1D(Time * 3.f + i * 7.f + Seed) * 10.f;
			ArmP += In.Rage * (40.f + FMath::Sin(Time * 9.f + i * PI) * 15.f);
			ForeP += In.Rage * 25.f;
			if (i == 1 && In.bDragVictim)
			{
				ArmP = -40.f + FMath::Sin(Time * 5.f) * 5.f;
				ForeP = 5.f;
			}
			ArmP += Breath * 1.5f;
		}
		else
		{
			if (i == 1)
			{
				ArmP = FMath::Lerp(ArmP, 48.f + Swing * 0.15f, Hold);
				ForeP = FMath::Lerp(ForeP, 38.f, Hold);
			}
			ArmP = FMath::Lerp(ArmP, 38.f, Carry);
			ForeP = FMath::Lerp(ForeP, 55.f, Carry);
			ArmR = FMath::Lerp(ArmR, -Side * 6.f, Carry);
		}
		// прыжок — руки в стороны
		ArmR += Side * Air * 25.f;
		// лёжа: руки раскинуты; когда тащат — вытянуты за голову
		const float LieArmP = Drag > 0.5f ? 165.f + FMath::Sin(Time * 4.f + i) * 6.f : 25.f + i * 20.f;
		const float LieArmR = Drag > 0.5f ? Side * 12.f : Side * 65.f;
		ArmP = FMath::Lerp(ArmP, LieArmP, Lie);
		ArmR = FMath::Lerp(ArmR, LieArmR, Lie);
		ForeP = FMath::Lerp(ForeP, Drag > 0.5f ? 5.f : 20.f, Lie);
		SetRot(Rig, Arm[i], ArmP, 0.f, ArmR);
		SetRot(Rig, Fore[i], ForeP);
	}
}

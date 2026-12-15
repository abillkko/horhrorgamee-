#pragma once

// Сгенерировано ArtSource/Blender/build_characters.py — не править руками.
// Суставы персонажей: смещение от родителя в см (оси Unreal), модель части и зеркальность.

#include "CoreMinimal.h"

struct FRigJointDesc
{
	const TCHAR* Name;
	int32 Parent;
	float X, Y, Z;
	const TCHAR* Mesh;
	bool bMirror;
};

namespace RigLayout
{
	inline const FRigJointDesc Player[] = {
		{ TEXT("Hips"), -1, 0.00f, -0.00f, 98.00f, TEXT("SM_Player_Hips"), false },
		{ TEXT("Chest"), 0, 0.00f, -0.00f, 8.00f, TEXT("SM_Player_Chest"), false },
		{ TEXT("Head"), 1, 1.00f, -0.00f, 47.00f, TEXT("SM_Player_Head"), false },
		{ TEXT("UpperArm_L"), 1, 0.00f, -20.50f, 39.00f, TEXT("SM_Player_UpperArm"), false },
		{ TEXT("LowerArm_L"), 3, 0.00f, -3.20f, -28.00f, TEXT("SM_Player_LowerArm"), false },
		{ TEXT("Thigh_L"), 0, 0.00f, -10.00f, -5.00f, TEXT("SM_Player_Thigh"), false },
		{ TEXT("Shin_L"), 5, 1.00f, -0.00f, -44.00f, TEXT("SM_Player_Shin"), false },
		{ TEXT("UpperArm_R"), 1, 0.00f, 20.50f, 39.00f, TEXT("SM_Player_UpperArm"), true },
		{ TEXT("LowerArm_R"), 7, 0.00f, 3.20f, -28.00f, TEXT("SM_Player_LowerArm"), true },
		{ TEXT("Thigh_R"), 0, 0.00f, 10.00f, -5.00f, TEXT("SM_Player_Thigh"), true },
		{ TEXT("Shin_R"), 9, 1.00f, -0.00f, -44.00f, TEXT("SM_Player_Shin"), true },
	};
	inline const FRigJointDesc Skinwalker[] = {
		{ TEXT("Hips"), -1, 0.00f, -0.00f, 118.00f, TEXT("SM_Skinwalker_Hips"), false },
		{ TEXT("Chest"), 0, 0.00f, -0.00f, 8.00f, TEXT("SM_Skinwalker_Chest"), false },
		{ TEXT("Head"), 1, 47.00f, -0.00f, 66.00f, TEXT("SM_Skinwalker_Head"), false },
		{ TEXT("Jaw"), 2, 19.00f, -0.00f, 8.00f, TEXT("SM_Skinwalker_Jaw"), false },
		{ TEXT("UpperArm_L"), 1, 38.00f, -25.00f, 57.00f, TEXT("SM_Skinwalker_UpperArm"), false },
		{ TEXT("LowerArm_L"), 4, 9.00f, -5.00f, -50.00f, TEXT("SM_Skinwalker_LowerArm"), false },
		{ TEXT("Thigh_L"), 0, 0.00f, -15.00f, -6.00f, TEXT("SM_Skinwalker_Thigh"), false },
		{ TEXT("Shin_L"), 6, 20.00f, -1.00f, -42.00f, TEXT("SM_Skinwalker_Shin"), false },
		{ TEXT("Foot_L"), 7, -26.00f, -0.00f, -37.00f, TEXT("SM_Skinwalker_Foot"), false },
		{ TEXT("UpperArm_R"), 1, 38.00f, 25.00f, 57.00f, TEXT("SM_Skinwalker_UpperArm"), true },
		{ TEXT("LowerArm_R"), 9, 9.00f, 5.00f, -50.00f, TEXT("SM_Skinwalker_LowerArm"), true },
		{ TEXT("Thigh_R"), 0, 0.00f, 15.00f, -6.00f, TEXT("SM_Skinwalker_Thigh"), true },
		{ TEXT("Shin_R"), 11, 20.00f, 1.00f, -42.00f, TEXT("SM_Skinwalker_Shin"), true },
		{ TEXT("Foot_R"), 12, -26.00f, -0.00f, -37.00f, TEXT("SM_Skinwalker_Foot"), true },
	};
	inline const FRigJointDesc Deer[] = {
		{ TEXT("Body"), -1, 0.00f, -0.00f, 0.00f, TEXT("SM_Deer_Body"), false },
		{ TEXT("Neck"), 0, 44.10f, -0.00f, 108.00f, TEXT("SM_Deer_Head"), false },
		{ TEXT("LegFL"), 0, 39.90f, -11.40f, 78.00f, TEXT("SM_Deer_LegF"), false },
		{ TEXT("LegFR"), 0, 39.90f, 11.40f, 78.00f, TEXT("SM_Deer_LegF"), false },
		{ TEXT("LegBL"), 0, -39.90f, -11.40f, 78.00f, TEXT("SM_Deer_LegB"), false },
		{ TEXT("LegBR"), 0, -39.90f, 11.40f, 78.00f, TEXT("SM_Deer_LegB"), false },
		{ TEXT("Eye_L"), 1, 35.52f, -6.80f, 48.45f, nullptr, false },
		{ TEXT("Eye_R"), 1, 35.52f, 6.80f, 48.45f, nullptr, false },
	};
	inline const FRigJointDesc Doe[] = {
		{ TEXT("Body"), -1, 0.00f, -0.00f, 0.00f, TEXT("SM_Doe_Body"), false },
		{ TEXT("Neck"), 0, 41.16f, -0.00f, 101.00f, TEXT("SM_Doe_Head"), false },
		{ TEXT("LegFL"), 0, 37.24f, -9.90f, 74.60f, TEXT("SM_Doe_LegF"), false },
		{ TEXT("LegFR"), 0, 37.24f, 9.90f, 74.60f, TEXT("SM_Doe_LegF"), false },
		{ TEXT("LegBL"), 0, -37.24f, -9.90f, 74.60f, TEXT("SM_Doe_LegB"), false },
		{ TEXT("LegBR"), 0, -37.24f, 9.90f, 74.60f, TEXT("SM_Doe_LegB"), false },
		{ TEXT("Eye_L"), 1, 36.56f, -6.28f, 43.42f, nullptr, false },
		{ TEXT("Eye_R"), 1, 36.56f, 6.28f, 43.42f, nullptr, false },
	};
	inline const FRigJointDesc Fawn[] = {
		{ TEXT("Body"), -1, 0.00f, -0.00f, 0.00f, TEXT("SM_Fawn_Body"), false },
		{ TEXT("Neck"), 0, 30.41f, -0.00f, 77.78f, TEXT("SM_Fawn_Head"), false },
		{ TEXT("LegFL"), 0, 27.51f, -7.80f, 57.30f, TEXT("SM_Fawn_LegF"), false },
		{ TEXT("LegFR"), 0, 27.51f, 7.80f, 57.30f, TEXT("SM_Fawn_LegF"), false },
		{ TEXT("LegBL"), 0, -27.51f, -7.80f, 57.30f, TEXT("SM_Fawn_LegB"), false },
		{ TEXT("LegBR"), 0, -27.51f, 7.80f, 57.30f, TEXT("SM_Fawn_LegB"), false },
		{ TEXT("Eye_L"), 1, 23.98f, -5.32f, 28.71f, nullptr, false },
		{ TEXT("Eye_R"), 1, 23.98f, 5.32f, 28.71f, nullptr, false },
	};
	inline const FRigJointDesc Elk[] = {
		{ TEXT("Body"), -1, 0.00f, -0.00f, 0.00f, TEXT("SM_Elk_Body"), false },
		{ TEXT("Neck"), 0, 69.30f, -0.00f, 167.50f, TEXT("SM_Elk_Head"), false },
		{ TEXT("LegFL"), 0, 62.70f, -17.40f, 112.00f, TEXT("SM_Elk_LegF"), false },
		{ TEXT("LegFR"), 0, 62.70f, 17.40f, 112.00f, TEXT("SM_Elk_LegF"), false },
		{ TEXT("LegBL"), 0, -62.70f, -17.40f, 112.00f, TEXT("SM_Elk_LegB"), false },
		{ TEXT("LegBR"), 0, -62.70f, 17.40f, 112.00f, TEXT("SM_Elk_LegB"), false },
		{ TEXT("Eye_L"), 1, 57.20f, -10.00f, 34.08f, nullptr, false },
		{ TEXT("Eye_R"), 1, 57.20f, 10.00f, 34.08f, nullptr, false },
	};
	inline const FRigJointDesc Wolf[] = {
		{ TEXT("Body"), -1, 0.00f, -0.00f, 0.00f, TEXT("SM_Wolf_Body"), false },
		{ TEXT("Neck"), 0, 38.64f, -0.00f, 73.00f, TEXT("SM_Wolf_Head"), false },
		{ TEXT("LegFL"), 0, 34.96f, -8.10f, 52.00f, TEXT("SM_Wolf_LegF"), false },
		{ TEXT("LegFR"), 0, 34.96f, 8.10f, 52.00f, TEXT("SM_Wolf_LegF"), false },
		{ TEXT("LegBL"), 0, -34.96f, -8.10f, 52.00f, TEXT("SM_Wolf_LegB"), false },
		{ TEXT("LegBR"), 0, -34.96f, 8.10f, 52.00f, TEXT("SM_Wolf_LegB"), false },
		{ TEXT("Eye_L"), 1, 30.15f, -6.80f, 13.20f, nullptr, false },
		{ TEXT("Eye_R"), 1, 30.15f, 6.80f, 13.20f, nullptr, false },
	};
	inline const FRigJointDesc Fox[] = {
		{ TEXT("Body"), -1, 0.00f, -0.00f, 0.00f, TEXT("SM_Fox_Body"), false },
		{ TEXT("Neck"), 0, 23.52f, -0.00f, 40.00f, TEXT("SM_Fox_Head"), false },
		{ TEXT("LegFL"), 0, 21.28f, -5.40f, 28.00f, TEXT("SM_Fox_LegF"), false },
		{ TEXT("LegFR"), 0, 21.28f, 5.40f, 28.00f, TEXT("SM_Fox_LegF"), false },
		{ TEXT("LegBL"), 0, -21.28f, -5.40f, 28.00f, TEXT("SM_Fox_LegB"), false },
		{ TEXT("LegBR"), 0, -21.28f, 5.40f, 28.00f, TEXT("SM_Fox_LegB"), false },
		{ TEXT("Eye_L"), 1, 15.99f, -5.60f, 8.34f, nullptr, false },
		{ TEXT("Eye_R"), 1, 15.99f, 5.60f, 8.34f, nullptr, false },
	};
	inline const FRigJointDesc Rabbit[] = {
		{ TEXT("Body"), -1, 0.00f, -0.00f, 0.00f, TEXT("SM_Rabbit_Body"), false },
		{ TEXT("Neck"), 0, 12.00f, -0.00f, 24.00f, TEXT("SM_Rabbit_Head"), false },
		{ TEXT("LegFL"), 0, 10.00f, -4.50f, 10.00f, TEXT("SM_Rabbit_LegF"), false },
		{ TEXT("LegFR"), 0, 10.00f, 4.50f, 10.00f, TEXT("SM_Rabbit_LegF"), false },
		{ TEXT("LegBL"), 0, -8.00f, -7.50f, 10.00f, TEXT("SM_Rabbit_LegB"), false },
		{ TEXT("LegBR"), 0, -8.00f, 7.50f, 10.00f, TEXT("SM_Rabbit_LegB"), false },
		{ TEXT("Eye_L"), 1, 7.50f, -4.80f, 5.00f, nullptr, false },
		{ TEXT("Eye_R"), 1, 7.50f, 4.80f, 5.00f, nullptr, false },
	};
}

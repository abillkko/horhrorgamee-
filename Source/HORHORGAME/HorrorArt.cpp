#include "HorrorArt.h"
#include "HumanRig.h"
#include "RigLayout.h"

#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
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

	// ---- фильтры и голос

	/** Биквад RBJ: полоса / низ / верх. */
	struct FBiquad
	{
		float B0 = 1.f, B1 = 0.f, B2 = 0.f, A1 = 0.f, A2 = 0.f;
		float X1 = 0.f, X2 = 0.f, Y1 = 0.f, Y2 = 0.f;

		void Set(int32 Type, float Freq, float Q)
		{
			const float W = 2.f * PI * FMath::Clamp(Freq, 20.f, SfxRate * 0.45f) / SfxRate;
			const float Cw = FMath::Cos(W);
			const float Alpha = FMath::Sin(W) / (2.f * FMath::Max(Q, 0.1f));
			const float A0 = 1.f + Alpha;
			if (Type == 0) // полоса, 0 дБ в пике
			{
				B0 = Alpha / A0; B1 = 0.f; B2 = -Alpha / A0;
			}
			else if (Type == 1) // низкие
			{
				B0 = (1.f - Cw) * 0.5f / A0; B1 = (1.f - Cw) / A0; B2 = B0;
			}
			else // высокие
			{
				B0 = (1.f + Cw) * 0.5f / A0; B1 = -(1.f + Cw) / A0; B2 = B0;
			}
			A1 = -2.f * Cw / A0;
			A2 = (1.f - Alpha) / A0;
		}
		float Process(float X)
		{
			const float Y = B0 * X + B1 * X1 + B2 * X2 - A1 * Y1 - A2 * Y2;
			X2 = X1; X1 = X; Y2 = Y1; Y1 = Y;
			return Y;
		}
	};

	void FilterAll(TArray<float>& Out, int32 Type, float Freq, float Q)
	{
		FBiquad F;
		F.Set(Type, Freq, Q);
		for (float& V : Out)
		{
			V = F.Process(V);
		}
	}

	/** Простая реверберация (гребёнки + фазовращатели), хвост дописывается в конец. */
	void AddReverb(TArray<float>& Out, float Mix, float Size, float Damp = 0.35f)
	{
		const int32 Dry = Out.Num();
		Out.AddZeroed(FMath::RoundToInt(SfxRate * (0.3f + Size * 1.8f)));
		static const int32 CombLen[] = { 557, 593, 641, 677, 709, 757 };
		static const int32 AllLen[] = { 113, 170 };
		const float Scale = 0.6f + Size * 0.9f;
		const float Feedback = 0.68f + 0.27f * Size;
		TArray<float> Wet;
		Wet.SetNumZeroed(Out.Num());
		for (const int32 Len : CombLen)
		{
			TArray<float> Buf;
			Buf.SetNumZeroed(FMath::RoundToInt(Len * Scale));
			int32 Idx = 0;
			float Store = 0.f;
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float Y = Buf[Idx];
				Store = Y * (1.f - Damp) + Store * Damp;
				Buf[Idx] = Out[i] + Store * Feedback;
				Idx = (Idx + 1) % Buf.Num();
				Wet[i] += Y;
			}
		}
		for (const int32 Len : AllLen)
		{
			TArray<float> Buf;
			Buf.SetNumZeroed(Len);
			int32 Idx = 0;
			for (float& V : Wet)
			{
				const float B = Buf[Idx];
				Buf[Idx] = V + B * 0.5f;
				V = B - V;
				Idx = (Idx + 1) % Len;
			}
		}
		for (int32 i = 0; i < Out.Num(); ++i)
		{
			Out[i] += Wet[i] * Mix * (1.f / UE_ARRAY_COUNT(CombLen));
		}
		// Мягко гасим самый конец хвоста
		const int32 Fade = FMath::Min(SfxRate / 4, Out.Num() - Dry);
		for (int32 i = 0; i < Fade; ++i)
		{
			Out[Out.Num() - 1 - i] *= i / static_cast<float>(Fade);
		}
	}

	struct FVowel
	{
		float F1, F2, F3;
	};
	const FVowel VowelA { 850.f, 1250.f, 2650.f };
	const FVowel VowelAE{ 700.f, 1750.f, 2750.f };
	const FVowel VowelI { 330.f, 2350.f, 3100.f };
	const FVowel VowelO { 520.f, 860.f, 2450.f };
	const FVowel VowelU { 360.f, 720.f, 2300.f };

	/** Голос: глоттальные импульсы через три форманты. Несколько голосов с разной высотой — «не по-человечески». */
	struct FVoiceDesc
	{
		float Seconds = 2.f;
		TArray<FVector2D> Pitch;        // (доля длины 0..1, Гц)
		FVowel From = VowelA;
		FVowel To = VowelA;
		TArray<FVector2D> Voices = { FVector2D(1.f, 1.f) }; // (множитель высоты, громкость)
		float Rough = 0.3f;    // удвоение периода — хрип, «рваный» голос
		float Breath = 0.3f;   // шум дыхания
		float Drive = 2.f;     // перегруз
		float Jitter = 0.025f;
		float VibratoHz = 6.f;
		float VibratoDepth = 0.03f;
		float Stutter = 0.f;   // частота прерываний (0 — сплошной)
		float Attack = 0.05f;
		float Release = 0.35f;
		float LowPass = 9000.f;
		float ReverbMix = 0.3f;
		float ReverbSize = 0.5f;
	};

	float PitchAt(const TArray<FVector2D>& Keys, float A)
	{
		if (Keys.Num() == 0)
		{
			return 200.f;
		}
		if (A <= Keys[0].X)
		{
			return Keys[0].Y;
		}
		for (int32 k = 1; k < Keys.Num(); ++k)
		{
			if (A <= Keys[k].X)
			{
				const float S = (A - Keys[k - 1].X) / FMath::Max(Keys[k].X - Keys[k - 1].X, 0.0001f);
				return FMath::Lerp(Keys[k - 1].Y, Keys[k].Y, FMath::SmoothStep(0.f, 1.f, S));
			}
		}
		return Keys.Last().Y;
	}

	TArray<float> MakeVoice(const FVoiceDesc& D, FRandomStream& R)
	{
		TArray<float> Out;
		Out.SetNumZeroed(FMath::RoundToInt(D.Seconds * SfxRate));
		for (const FVector2D& V : D.Voices)
		{
			double Phase = R.FRand();
			float PrevGlottal = 0.f;
			float JitterLp = 0.f;
			const float VibPhase = R.FRand() * 2.f * PI;
			FBiquad F[3];
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				const float A = T / D.Seconds;
				JitterLp = FMath::Lerp(JitterLp, Noise(R), 0.003f);
				const float F0 = PitchAt(D.Pitch, A) * V.X
					* (1.f + D.VibratoDepth * FMath::Sin(2.f * PI * D.VibratoHz * T + VibPhase) + D.Jitter * JitterLp * 8.f);
				Phase += F0 / SfxRate;
				const double Cycle = FMath::FloorToDouble(Phase);
				const float Frac = static_cast<float>(Phase - Cycle);
				// Импульс Розенберга: плавно открылась, резко закрылась
				float G = 0.f;
				if (Frac < 0.4f)
				{
					G = 0.5f * (1.f - FMath::Cos(PI * Frac / 0.4f));
				}
				else if (Frac < 0.56f)
				{
					G = FMath::Cos(PI * (Frac - 0.4f) / 0.32f);
				}
				float Src = (G - PrevGlottal) * SfxRate / (F0 * 6.f);
				PrevGlottal = G;
				if (static_cast<int64>(Cycle) & 1)
				{
					Src *= 1.f - D.Rough; // каждый второй импульс слабее — хрип
				}
				Src += D.Breath * Noise(R);

				if ((i & 31) == 0)
				{
					const float M = FMath::SmoothStep(0.f, 1.f, A);
					// В крике первая форманта тянется за высотой голоса
					const float F1 = FMath::Max(FMath::Lerp(D.From.F1, D.To.F1, M), F0 * 1.1f);
					F[0].Set(0, F1, 5.f);
					F[1].Set(0, FMath::Lerp(D.From.F2, D.To.F2, M), 7.f);
					F[2].Set(0, FMath::Lerp(D.From.F3, D.To.F3, M), 9.f);
				}
				float Y = F[0].Process(Src) + 0.75f * F[1].Process(Src) + 0.45f * F[2].Process(Src) + 0.1f * Src;

				float Env = FMath::Min(1.f, T / D.Attack) * FMath::Clamp((D.Seconds - T) / D.Release, 0.f, 1.f);
				if (D.Stutter > 0.f && A > 0.15f && A < 0.88f)
				{
					const float S = 0.5f + 0.5f * FMath::Sin(2.f * PI * D.Stutter * T);
					Env *= 0.2f + 0.8f * S * S;
				}
				Out[i] += Y * Env * V.Y;
			}
		}
		// Перегруз, срез низа/верха, эхо леса
		float Peak = 0.001f;
		for (const float S : Out)
		{
			Peak = FMath::Max(Peak, FMath::Abs(S));
		}
		const float Norm = FMath::Tanh(D.Drive);
		for (float& S : Out)
		{
			S = FMath::Tanh(S / Peak * D.Drive) / Norm;
		}
		FilterAll(Out, 2, 90.f, 0.7f);
		FilterAll(Out, 1, D.LowPass, 0.7f);
		AddReverb(Out, D.ReverbMix, D.ReverbSize);
		return Out;
	}

	// ---- шаги

	/** Хруст: россыпь коротких щелчков, гуще в начале (пятка) и чуть позже (носок). */
	void AddCrunch(TArray<float>& Out, int32 Start, float Seconds, int32 Grains, float Gain, FRandomStream& R)
	{
		for (int32 k = 0; k < Grains; ++k)
		{
			const float Cluster = R.FRand() < 0.55f ? 0.f : Seconds * R.FRandRange(0.3f, 0.5f);
			const float T = Cluster + Seconds * 0.5f * FMath::Pow(R.FRand(), 2.2f);
			const int32 At = Start + FMath::RoundToInt(T * SfxRate);
			const float Amp = Gain * R.FRandRange(0.2f, 1.f) * FMath::Exp(-T / (Seconds * 0.6f));
			const float Tau = R.FRandRange(8.f, 30.f);
			for (int32 i = 0; i < 90 && At + i < Out.Num(); ++i)
			{
				Out[At + i] += Amp * Noise(R) * FMath::Exp(-i / Tau);
			}
		}
	}

	void AddTone(TArray<float>& Out, int32 Start, float Freq, float Decay, float Gain)
	{
		for (int32 i = 0; Start + i < Out.Num() && i < SfxRate; ++i)
		{
			const float T = i / static_cast<float>(SfxRate);
			Out[Start + i] += Gain * FMath::Sin(2.f * PI * Freq * T * (1.f - T * 1.5f)) * FMath::Exp(-T / Decay)
				* FMath::Min(1.f, T / 0.002f);
		}
	}

	int32 VariantCount(ESfx Sfx)
	{
		switch (Sfx)
		{
		case ESfx::Scream: return 3;
		case ESfx::StepSnow: return 6;
		case ESfx::StepWood: return 4;
		case ESfx::StepHoof: return 4;
		case ESfx::StepPaw: return 4;
		case ESfx::Growl: return 2;
		case ESfx::Wail: return 2;
		default: return 1;
		}
	}

	TArray<float> Synthesize(ESfx Sfx, int32 Variant)
	{
		FRandomStream R(static_cast<int32>(Sfx) * 7919 + Variant * 104729 + 13);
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
		{
			// Почти человеческий крик, но под ним второй голос на тритон ниже и хрип
			FVoiceDesc D;
			if (Variant == 0)
			{
				D.Seconds = 2.0f;
				D.Pitch = { {0.f, 380.f}, {0.12f, 820.f}, {0.5f, 760.f}, {0.8f, 620.f}, {1.f, 300.f} };
				D.From = VowelA; D.To = VowelAE;
				D.Voices = { {1.f, 1.f}, {0.707f, 0.55f}, {2.03f, 0.3f}, {1.012f, 0.6f} };
				D.Rough = 0.35f; D.Breath = 0.35f; D.Drive = 2.5f; D.VibratoHz = 7.f; D.VibratoDepth = 0.035f;
			}
			else if (Variant == 1)
			{
				// Визг: выше, грязнее, короче
				D.Seconds = 1.5f;
				D.Pitch = { {0.f, 600.f}, {0.1f, 1250.f}, {0.7f, 1100.f}, {1.f, 700.f} };
				D.From = VowelAE; D.To = VowelI;
				D.Voices = { {1.f, 1.f}, {1.41f, 0.45f}, {0.5f, 0.35f}, {0.994f, 0.5f} };
				D.Rough = 0.5f; D.Breath = 0.5f; D.Drive = 3.5f; D.VibratoHz = 9.f; D.VibratoDepth = 0.04f;
			}
			else
			{
				// Рваный, «смеющийся» крик
				D.Seconds = 2.4f;
				D.Pitch = { {0.f, 450.f}, {0.15f, 700.f}, {0.6f, 640.f}, {1.f, 380.f} };
				D.From = VowelA; D.To = VowelA;
				D.Voices = { {1.f, 1.f}, {0.75f, 0.5f}, {1.5f, 0.3f}, {1.009f, 0.5f} };
				D.Rough = 0.4f; D.Breath = 0.3f; D.Drive = 2.8f; D.Stutter = 8.f;
			}
			D.ReverbMix = 0.35f; D.ReverbSize = 0.55f;
			Out = MakeVoice(D, R);
			break;
		}

		case ESfx::DeathScream:
		{
			FVoiceDesc D;
			D.Seconds = 3.8f;
			D.Pitch = { {0.f, 520.f}, {0.1f, 900.f}, {0.45f, 640.f}, {0.8f, 220.f}, {1.f, 90.f} };
			D.From = VowelAE; D.To = VowelO;
			D.Voices = { {1.f, 1.f}, {0.707f, 0.6f}, {0.5f, 0.5f}, {1.5f, 0.3f}, {1.013f, 0.5f} };
			D.Rough = 0.6f; D.Breath = 0.45f; D.Drive = 3.f; D.VibratoHz = 5.f; D.VibratoDepth = 0.06f;
			D.Release = 0.9f; D.ReverbMix = 0.5f; D.ReverbSize = 0.9f;
			Out = MakeVoice(D, R);
			break;
		}

		case ESfx::Wail:
		{
			// Далёкий плач в лесу: похоже на человека, зовущего на помощь
			FVoiceDesc D;
			D.Seconds = 4.2f;
			if (Variant == 0)
			{
				D.Pitch = { {0.f, 220.f}, {0.25f, 380.f}, {0.6f, 330.f}, {1.f, 170.f} };
				D.From = VowelO; D.To = VowelA;
			}
			else
			{
				D.Pitch = { {0.f, 260.f}, {0.4f, 300.f}, {0.75f, 290.f}, {1.f, 520.f} };
				D.From = VowelAE; D.To = VowelU;
			}
			D.Voices = { {1.f, 1.f}, {1.006f, 0.6f}, {0.5f, 0.25f} };
			D.Rough = 0.1f; D.Breath = 0.35f; D.Drive = 1.2f; D.VibratoHz = 4.5f; D.VibratoDepth = 0.05f;
			D.Attack = 0.4f; D.Release = 1.2f; D.LowPass = 2200.f; D.ReverbMix = 0.7f; D.ReverbSize = 1.f;
			Out = MakeVoice(D, R);
			break;
		}

		case ESfx::Growl:
		{
			FVoiceDesc D;
			if (Variant == 0)
			{
				D.Seconds = 1.4f;
				D.Pitch = { {0.f, 75.f}, {0.3f, 95.f}, {1.f, 60.f} };
			}
			else
			{
				// Щёлканье горлом
				D.Seconds = 1.1f;
				D.Pitch = { {0.f, 110.f}, {1.f, 85.f} };
				D.Stutter = 14.f;
			}
			D.From = VowelO; D.To = VowelU;
			D.Voices = { {1.f, 1.f}, {0.5f, 0.6f}, {1.01f, 0.5f} };
			D.Rough = 0.7f; D.Breath = 0.6f; D.Drive = 3.f; D.Jitter = 0.05f;
			D.Attack = 0.08f; D.LowPass = 3000.f; D.ReverbMix = 0.15f; D.ReverbSize = 0.3f;
			Out = MakeVoice(D, R);
			break;
		}

		case ESfx::StepSnow:
		{
			const float Len = R.FRandRange(0.16f, 0.22f);
			Alloc(Len + 0.05f);
			AddCrunch(Out, 0, Len, R.RandRange(45, 75), 1.f, R);
			FilterAll(Out, 0, R.FRandRange(1500.f, 2300.f), 0.7f);
			AddTone(Out, 0, 70.f, 0.025f, 0.18f);
			FilterAll(Out, 1, 6500.f, 0.7f);
			break;
		}

		case ESfx::StepWood:
		{
			Alloc(Variant >= 2 ? 0.65f : 0.3f);
			AddTone(Out, 0, R.FRandRange(95.f, 130.f), 0.07f, 1.f);
			AddThud(Out, 0, 400.f, 0.01f, 0.25f, R);
			// Доска пружинит: короткий отзвук в середине
			TArray<float> Body;
			Body.SetNumZeroed(Out.Num());
			for (int32 i = 0; i < SfxRate / 20 && i < Body.Num(); ++i)
			{
				Body[i] = Noise(R) * FMath::Exp(-i / 300.f);
			}
			FilterAll(Body, 0, R.FRandRange(350.f, 480.f), 4.f);
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				Out[i] += Body[i] * 3.f;
			}
			if (Variant >= 2)
			{
				// Скрип половицы
				double Ph = 0.0;
				const int32 At = FMath::RoundToInt(0.18f * SfxRate);
				const int32 Len = FMath::RoundToInt(0.32f * SfxRate);
				TArray<float> Creak;
				Creak.SetNumZeroed(Out.Num());
				for (int32 i = 0; i < Len && At + i < Out.Num(); ++i)
				{
					const float A = i / static_cast<float>(Len);
					Ph += FMath::Lerp(190.f, 150.f, A) * (1.f + 0.08f * Noise(R)) / SfxRate;
					const float Pulse = FMath::Exp(-static_cast<float>(Ph - FMath::FloorToDouble(Ph)) * 25.f);
					Creak[At + i] = Pulse * FMath::Sin(PI * A);
				}
				FilterAll(Creak, 0, 850.f, 3.f);
				for (int32 i = 0; i < Out.Num(); ++i)
				{
					Out[i] += Creak[i] * 2.5f;
				}
			}
			break;
		}

		case ESfx::StepHoof:
		{
			Alloc(0.3f);
			TArray<float> Click;
			Click.SetNumZeroed(Out.Num());
			for (int32 i = 0; i < 400; ++i)
			{
				Click[i] = Noise(R) * FMath::Exp(-i / 70.f);
			}
			FilterAll(Click, 0, R.FRandRange(2000.f, 3000.f), 3.f);
			AddCrunch(Out, 30, 0.12f, 35, 0.5f, R);
			FilterAll(Out, 0, 1800.f, 0.7f);
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				Out[i] += Click[i] * 2.f;
			}
			AddTone(Out, 0, R.FRandRange(55.f, 70.f), 0.06f, 0.9f);
			break;
		}

		case ESfx::StepPaw:
		{
			Alloc(0.14f);
			AddCrunch(Out, 0, 0.09f, R.RandRange(18, 28), 0.8f, R);
			FilterAll(Out, 1, 2500.f, 0.7f);
			AddTone(Out, 0, 120.f, 0.02f, 0.25f);
			break;
		}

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

		case ESfx::Dread:
		{
			// Double beats accelerate, then cut out just before the call.
			Alloc(2.65f);
			for (float T : {0.02f, .98f, 1.73f, 2.29f})
			{
				const int32 At = FMath::RoundToInt(T * SfxRate);
				AddThud(Out, At, 56.f, .083f, .48f + .16f*T, R);
				AddThud(Out, At + FMath::RoundToInt(.147f*SfxRate), 79.f, .047f, .36f, R);
			}
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				const float Env = FMath::Square(FMath::Sin(PI*T/2.65f));
				Out[i] += .135f * Env * (FMath::Sin(2.f*PI*92.f*T) + FMath::Sin(2.f*PI*(90.f+T)*T));
			}
			break;
		}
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

		case ESfx::Gunshot:
		{
			// Хлёсткий щелчок, глухой удар и долгое эхо по ущелью
			Alloc(3.2f);
			for (int32 i = 0; i < 2400; ++i)
			{
				Out[i] += Noise(R) * FMath::Exp(-i / 260.f) * 1.4f;
			}
			AddThud(Out, 0, 70.f, 0.18f, 1.2f, R);
			AddThud(Out, 0, 140.f, 0.06f, 0.6f, R);
			FilterAll(Out, 1, 5200.f, 0.7f);
			const int32 Body = FMath::RoundToInt(0.4f * SfxRate);
			const float Echo[3][2] = { {0.42f, 0.32f}, {0.95f, 0.18f}, {1.6f, 0.09f} };
			for (const auto& E : Echo)
			{
				const int32 At = FMath::RoundToInt(E[0] * SfxRate);
				for (int32 i = 0; i < Body && At + i < Out.Num(); ++i)
				{
					Out[At + i] += Out[i] * E[1];
				}
			}
			AddReverb(Out, 0.35f, 0.9f);
			break;
		}

		case ESfx::Bolt:
			Alloc(0.6f);
			AddThud(Out, 0, 900.f, 0.01f, 0.5f, R);
			AddThud(Out, FMath::RoundToInt(0.16f * SfxRate), 600.f, 0.015f, 0.6f, R);
			AddThud(Out, FMath::RoundToInt(0.34f * SfxRate), 1100.f, 0.01f, 0.45f, R);
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				Out[i] += Noise(R) * 0.25f * (FMath::Exp(-FMath::Abs(T - 0.17f) * 60.f) + FMath::Exp(-FMath::Abs(T - 0.35f) * 60.f));
			}
			break;

		case ESfx::Hurt:
		{
			// Визг с надломом: высокий тон, срывающийся вниз, с хрипом
			Alloc(1.4f);
			double Phase = 0.0;
			for (int32 i = 0; i < Out.Num(); ++i)
			{
				const float T = i / static_cast<float>(SfxRate);
				const float Hz = 900.f - 520.f * T + 60.f * FMath::Sin(2.f * PI * 11.f * T) + 40.f * Noise(R);
				Phase += 2.0 * PI * Hz / SfxRate;
				const float Tone = FMath::Sin(static_cast<float>(Phase)) + 0.5f * FMath::Sin(static_cast<float>(2.31 * Phase));
				const float Env = FMath::Min(1.f, T / 0.03f) * FMath::Exp(-T / 0.5f);
				Out[i] = (Tone * 0.6f + Noise(R) * 0.35f) * Env;
			}
			AddReverb(Out, 0.3f, 0.6f);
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

	const TArray<int16>& GetPcm(ESfx Sfx, int32 Variant)
	{
		static TMap<int32, TArray<int16>> Cache;
		const int32 Key = static_cast<int32>(Sfx) * 256 + Variant;
		if (const TArray<int16>* Found = Cache.Find(Key))
		{
			return *Found;
		}
		const TArray<float> Samples = Synthesize(Sfx, Variant);
		TArray<int16>& Pcm = Cache.Add(Key);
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
	TArray<TObjectPtr<USceneComponent>>& OutParts, FAnimalRig& OutRig, uint8 DeerVariant)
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

	// Модель из частей (build_characters.py): тело, голова на шее, четыре ноги на шарнирах
	{
		TArrayView<const FRigJointDesc> Layout;
		switch (Kind)
		{
		case EAnimalKind::Deer:
			if (DeerVariant == 2) Layout = MakeArrayView(RigLayout::Fawn);
			else if (DeerVariant == 1) Layout = MakeArrayView(RigLayout::Doe);
			else Layout = MakeArrayView(RigLayout::Deer);
			break;
		case EAnimalKind::Elk: Layout = MakeArrayView(RigLayout::Elk); break;
		case EAnimalKind::Wolf: Layout = MakeArrayView(RigLayout::Wolf); break;
		case EAnimalKind::Fox: Layout = MakeArrayView(RigLayout::Fox); break;
		case EAnimalKind::Rabbit: Layout = MakeArrayView(RigLayout::Rabbit); break;
		default: break;
		}
		FPartRig Parts;
		if (Layout.Num() > 0 && HorrorRig::Build(Owner, Root, Layout, Parts, OutParts, Kind != EAnimalKind::Rabbit))
		{
			// Оптимизация: дальше тумана зверя не рисуем, мелких — ещё ближе; тень только у крупных и вблизи
			const bool bSmall = Kind == EAnimalKind::Rabbit || Kind == EAnimalKind::Fox;
			for (UStaticMeshComponent* PartMesh : Parts.Meshes)
			{
				PartMesh->SetCullDistance(bSmall ? 7000.f : 16000.f);
				PartMesh->bCastDynamicShadow = !bSmall;
				PartMesh->SetCanEverAffectNavigation(false);
			}
			OutRig.Neck = Parts.Get(Parts.Find(TEXT("Neck")));
			for (const TCHAR* Leg : { TEXT("LegFL"), TEXT("LegFR"), TEXT("LegBL"), TEXT("LegBR") })
			{
				if (USceneComponent* LegJoint = Parts.Get(Parts.Find(Leg)))
				{
					OutRig.Legs.Add(LegJoint);
					OutRig.LowLegs.Add(Parts.Get(Parts.Find(*(FString(Leg) + TEXT("_Low")))));
					OutRig.StrideLength = FMath::Max(LegJoint->GetRelativeLocation().Z * 1.6f, 30.f);
				}
			}
			if (Kind == EAnimalKind::Rabbit)
			{
				OutRig.HopHeight = 14.f;
				OutRig.StrideLength = 60.f;
			}
			if (Kind == EAnimalKind::Wolf)
			{
				OutRig.BaseNeckPitch = -5.f;
			}
			if (bMonster)
			{
				for (const TCHAR* Eye : { TEXT("Eye_L"), TEXT("Eye_R") })
				{
					if (USceneComponent* EyeJoint = Parts.Get(Parts.Find(Eye)))
					{
						const float Size = Kind == EAnimalKind::Rabbit ? 3.f : (Kind == EAnimalKind::Elk ? 6.f : 4.5f);
						AddPart(Owner, EyeJoint, EArtShape::Sphere, FVector(0.6f, 0.f, 0.f), FVector(Size), FRotator::ZeroRotator,
							FLinearColor(1.f, 0.82f, 0.35f) * 3.f, EArtMat::Glow, false, &OutParts);
					}
				}
			}
			return;
		}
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
	// Шаг — диагональные пары; галоп — передние вместе, задние вместе (прыжками)
	Rig.Gallop = FMath::FInterpTo(Rig.Gallop, Speed > 420.f ? 1.f : 0.f, DeltaSeconds, 4.f);
	const float Move = FMath::Clamp(Speed / 160.f, 0.f, 1.f);
	const float Swing = Move * FMath::Lerp(26.f, 42.f, Rig.Gallop);
	const bool bKnees = Rig.LowLegs.Num() == Rig.Legs.Num();
	for (int32 i = 0; i < Rig.Legs.Num(); ++i)
	{
		if (!Rig.Legs[i])
		{
			continue;
		}
		const bool bFront = i < 2;
		const float Trot = (i == 0 || i == 3) ? 0.f : PI;
		const float Bound = (bFront ? 0.f : PI) + (i % 2) * 0.35f;
		const float Ph = Rig.Phase + FMath::Lerp(Trot, Bound, Rig.Gallop);
		Rig.Legs[i]->SetRelativeRotation(FRotator(FMath::Sin(Ph) * Swing, 0.f, 0.f));
		if (bKnees && Rig.LowLegs[i])
		{
			// Нога поднимается, пока идёт вперёд: колено передней сгибается назад, скакательный задней — вперёд
			const float Lift = FMath::Max(0.f, FMath::Cos(Ph)) * Move * FMath::Lerp(48.f, 80.f, Rig.Gallop);
			Rig.LowLegs[i]->SetRelativeRotation(FRotator(bFront ? -Lift : Lift * 0.75f, 0.f, 0.f));
		}
	}
	if (bKnees)
	{
		// На галопе корпус раскачивается вперёд-назад
		Rig.Root->SetRelativeRotation(FRotator(FMath::Sin(Rig.Phase + 0.5f * PI) * 7.f * Rig.Gallop * Move, 0.f, 0.f));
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
		float Want = Rig.BaseNeckPitch + (bGrazing && !bMoving ? -62.f : 0.f);
		if (bKnees && bMoving)
		{
			Want += FMath::Sin(Rig.Phase * 2.f) * 3.f * Move * (1.f - Rig.Gallop) - 14.f * Rig.Gallop; // кивает в такт шагу
		}
		Rig.NeckPitch = FMath::FInterpTo(Rig.NeckPitch, Want, DeltaSeconds, 3.f);
		const FRotator Current = Rig.Neck->GetRelativeRotation();
		Rig.Neck->SetRelativeRotation(FRotator(Rig.NeckPitch, Current.Yaw, Current.Roll));
	}
}

// ------------------------------------------------------------ звук

namespace
{
	/** Свой звук из /Game/Audio (если положили) — проверяем один раз. */
	USoundBase* FindUserSound(ESfx Sfx, const TCHAR* OverrideName = nullptr)
	{
		static TMap<FString, TObjectPtr<USoundBase>> Cache;
		const FString Name = OverrideName ? FString(OverrideName)
			: StaticEnum<ESfx>()->GetNameStringByValue(static_cast<int64>(Sfx));
		if (const TObjectPtr<USoundBase>* Found = Cache.Find(Name))
		{
			return Found->Get();
		}
		const FString Package = FString::Printf(TEXT("/Game/Audio/SFX_%s"), *Name);
		USoundBase* Sound = nullptr;
		if (FPackageName::DoesPackageExist(Package))
		{
			Sound = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("%s.SFX_%s"), *Package, *Name));
			if (Sound)
			{
				Sound->AddToRoot();
			}
		}
		Cache.Add(Name, Sound);
		return Sound;
	}

	USoundAttenuation* MakeAttenuation(UWorld* World, float Range)
	{
		USoundAttenuation* Att = NewObject<USoundAttenuation>(World);
		Att->Attenuation.bAttenuate = true;
		Att->Attenuation.bSpatialize = true;
		Att->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
		Att->Attenuation.AttenuationShapeExtents = FVector(Range * 0.1f, 0.f, 0.f);
		Att->Attenuation.FalloffDistance = Range * 0.9f;
		// Вдали глуше — лес «съедает» верх
		Att->Attenuation.bAttenuateWithLPF = true;
		Att->Attenuation.LPFRadiusMin = Range * 0.15f;
		Att->Attenuation.LPFRadiusMax = Range;
		Att->Attenuation.LPFFrequencyAtMin = 20000.f;
		Att->Attenuation.LPFFrequencyAtMax = 2500.f;
		return Att;
	}
}

UAudioComponent* HorrorArt::PlaySfx(const UObject* WorldContext, ESfx Sfx, const FVector& Location, bool b2D,
	float Volume, float Range, float Pitch, int32 Variant)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return nullptr;
	}
	if (!b2D)
	{
		// Слишком далеко от слушателя — не тратим голос
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			FVector Ear, Front, Right;
			PC->GetAudioListenerPosition(Ear, Front, Right);
			if (FVector::DistSquared(Ear, Location) > FMath::Square(Range * 1.05f))
			{
				return nullptr;
			}
		}
	}

	USoundBase* Sound = FindUserSound(Sfx);
	float Duration = 0.f;
	if (!Sound)
	{
		const int32 Count = VariantCount(Sfx);
		Variant = Variant < 0 ? FMath::RandRange(0, Count - 1) : Variant % Count;
		const TArray<int16>& Pcm = GetPcm(Sfx, Variant);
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
		Sound = Wave;
		Duration = Wave->Duration;
	}

	UAudioComponent* Audio = nullptr;
	if (b2D)
	{
		Audio = UGameplayStatics::SpawnSound2D(World, Sound, Volume, Pitch);
	}
	else
	{
		Audio = UGameplayStatics::SpawnSoundAtLocation(World, Sound, Location, FRotator::ZeroRotator, Volume, Pitch, 0.f,
			MakeAttenuation(World, Range));
	}
	if (Audio && Duration > 0.f)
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
		}, Duration / FMath::Max(Pitch, 0.1f) + 0.2f, false);
	}
	return Audio;
}

UAudioComponent* HorrorArt::StartWind(const UObject* WorldContext)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return nullptr;
	}
	USoundBase* Sound = FindUserSound(ESfx::Knock, TEXT("Wind"));
	if (!Sound)
	{
		Sound = NewObject<UHorrorWindWave>(World);
	}
	UAudioComponent* Audio = UGameplayStatics::SpawnSound2D(World, Sound, 1.f, 1.f, 0.f, nullptr, false, false);
	if (Audio)
	{
		Audio->SetLowPassFilterEnabled(true);
		Audio->SetLowPassFilterFrequency(20000.f);
	}
	return Audio;
}

void HorrorArt::TickFootsteps(AActor* Actor, float& Distance, float Speed, float DeltaSeconds, float Stride, ESfx Sfx,
	const FVector& Feet, float Volume, float Range, float Pitch)
{
	if (Speed < 25.f)
	{
		Distance = Stride * 0.6f; // тронулся с места — первый шаг почти сразу
		return;
	}
	Distance += Speed * DeltaSeconds;
	if (Distance >= Stride)
	{
		Distance = FMath::Fmod(Distance, Stride);
		PlaySfx(Actor, Sfx, Feet, false, Volume * FMath::FRandRange(0.85f, 1.f), Range, Pitch * FMath::FRandRange(0.93f, 1.07f));
	}
}

namespace
{
	void SaveWav(const FString& Path, const int16* Data, int32 NumSamples, int32 Channels)
	{
		TArray<uint8> Bytes;
		auto Put32 = [&Bytes](uint32 V) { Bytes.Append(reinterpret_cast<const uint8*>(&V), 4); };
		auto Put16 = [&Bytes](uint16 V) { Bytes.Append(reinterpret_cast<const uint8*>(&V), 2); };
		const uint32 DataBytes = NumSamples * sizeof(int16);
		Bytes.Append(reinterpret_cast<const uint8*>("RIFF"), 4); Put32(36 + DataBytes);
		Bytes.Append(reinterpret_cast<const uint8*>("WAVEfmt "), 8); Put32(16); Put16(1); Put16(Channels);
		Put32(SfxRate); Put32(SfxRate * Channels * 2); Put16(Channels * 2); Put16(16);
		Bytes.Append(reinterpret_cast<const uint8*>("data"), 4); Put32(DataBytes);
		Bytes.Append(reinterpret_cast<const uint8*>(Data), DataBytes);
		FFileHelper::SaveArrayToFile(Bytes, *Path);
	}
}

void HorrorArt::DumpSfx(const FString& Directory)
{
	const UEnum* Enum = StaticEnum<ESfx>();
	for (int32 i = 0; i < Enum->NumEnums() - 1; ++i)
	{
		const ESfx Sfx = static_cast<ESfx>(Enum->GetValueByIndex(i));
		for (int32 V = 0; V < VariantCount(Sfx); ++V)
		{
			const TArray<int16>& Pcm = GetPcm(Sfx, V);
			SaveWav(FPaths::Combine(Directory, FString::Printf(TEXT("%s_%d.wav"), *Enum->GetNameStringByIndex(i), V)), Pcm.GetData(), Pcm.Num(), 1);
		}
	}
	UHorrorWindWave* Wind = NewObject<UHorrorWindWave>();
	TArray<int16> All;
	TArray<uint8> Chunk;
	while (All.Num() < SfxRate * 2 * 60)
	{
		const int32 N = Wind->OnGeneratePCMAudio(Chunk, 2048);
		All.Append(reinterpret_cast<const int16*>(Chunk.GetData()), N);
	}
	SaveWav(FPaths::Combine(Directory, TEXT("Wind.wav")), All.GetData(), All.Num(), 2);
	UE_LOG(LogTemp, Display, TEXT("Sfx dumped to %s"), *Directory);
}

ESfx HorrorArt::AnimalStepSfx(EAnimalKind Kind)
{
	return (Kind == EAnimalKind::Deer || Kind == EAnimalKind::Elk) ? ESfx::StepHoof : ESfx::StepPaw;
}

// ------------------------------------------------------------ ветер

UHorrorWindWave::UHorrorWindWave(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetSampleRate(SfxRate);
	NumChannels = 2;
	Duration = INDEFINITELY_LOOPING_DURATION;
	bLooping = true;
	SoundGroup = SOUNDGROUP_Default;
}

int32 UHorrorWindWave::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	const int32 Frames = NumSamples / 2;
	OutAudio.Reset();
	OutAudio.AddZeroed(Frames * 2 * sizeof(int16));
	int16* Out = reinterpret_cast<int16*>(OutAudio.GetData());
	const float Dt = 1.f / SfxRate;
	for (int32 i = 0; i < Frames; ++i)
	{
		// Порывы: медленно тянемся к новой силе ветра, раз в несколько секунд — новая цель
		GustTimer -= Dt;
		if (GustTimer <= 0.f)
		{
			GustTimer = Rand.FRandRange(2.5f, 7.f);
			GustTarget = Rand.FRand() < 0.3f ? Rand.FRandRange(0.8f, 1.f) : Rand.FRandRange(0.15f, 0.6f);
		}
		Gust += (GustTarget - Gust) * Dt * 0.7f;
		const float G = FMath::Clamp(Gust + 0.06f * FMath::Sin(Counter * Dt * 2.3f) * Gust, 0.f, 1.f);

		if ((Counter & 63) == 0)
		{
			// Свист в ветках: узкая полоса, выше при сильном ветре
			const float W = 2.f * PI * (330.f + 520.f * G) / SfxRate;
			const float Alpha = FMath::Sin(W) / (2.f * 14.f);
			const float A0 = 1.f + Alpha;
			WhistleCoef[0] = Alpha / A0;
			WhistleCoef[1] = 0.f;
			WhistleCoef[2] = -Alpha / A0;
			WhistleCoef[3] = -2.f * FMath::Cos(W) / A0;
			WhistleCoef[4] = (1.f - Alpha) / A0;
		}
		++Counter;

		const float Cut = 1.f - FMath::Exp(-2.f * PI * (140.f + 950.f * G * G) / SfxRate);
		const float Shared = Rand.FRandRange(-1.f, 1.f);
		Brown = FMath::Clamp(Brown + Shared * 0.02f, -1.f, 1.f) * 0.998f;

		const float WIn = Shared;
		const float WOut = WhistleCoef[0] * WIn + WhistleCoef[2] * WhistleState[1]
			- WhistleCoef[3] * WhistleState[2] - WhistleCoef[4] * WhistleState[3];
		WhistleState[1] = WhistleState[0];
		WhistleState[0] = WIn;
		WhistleState[3] = WhistleState[2];
		WhistleState[2] = WOut;

		for (int32 Ch = 0; Ch < 2; ++Ch)
		{
			const float N = 0.6f * Rand.FRandRange(-1.f, 1.f) + 0.4f * Shared;
			Lp1[Ch] += (N - Lp1[Ch]) * Cut;
			Lp2[Ch] += (Lp1[Ch] - Lp2[Ch]) * Cut;
			const float Rush = Lp2[Ch] * (0.2f + 1.2f * G) * (2.6f - 1.2f * G);
			const float Whistle = WOut * 0.9f * G * G * (Ch == 0 ? 1.f : 0.8f);
			const float V = Rush * 1.6f + Whistle + Brown * 0.5f;
			Out[i * 2 + Ch] = static_cast<int16>(FMath::Clamp(FMath::Tanh(V) * 20000.f, -32000.f, 32000.f));
		}
	}
	return Frames * 2;
}

FString HorrorArt::ColorName(int32 ColorIndex)
{
	static const TCHAR* Names[] = { TEXT("Красный"), TEXT("Синий"), TEXT("Жёлтый"), TEXT("Зелёный") };
	return Names[((ColorIndex % 4) + 4) % 4];
}

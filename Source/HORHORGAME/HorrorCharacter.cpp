#include "HorrorCharacter.h"

#include "HorrorArt.h"
#include "HorrorCar.h"
#include "HorrorGameMode.h"
#include "HorrorPlayerController.h"
#include "HorrorPlayerState.h"
#include "HorrorSettings.h"
#include "Skinwalker.h"
#include "WildAnimal.h"
#include "StoryActors.h"
#include "SurvivalComponent.h"
#include "HorrorGameState.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Net/UnrealNetwork.h"
#include "NavigationInvokerComponent.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

AHorrorCharacter::AHorrorCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(40.f, 90.f);

	// Навигация строится только вокруг игроков и чудовища — на огромной карте так быстрее
	UNavigationInvokerComponent* NavInvoker = CreateDefaultSubobject<UNavigationInvokerComponent>(TEXT("NavInvoker"));
	NavInvoker->SetGenerationRadii(7000.f, 9000.f);

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0.f, 0.f, 64.f));
	Camera->bUsePawnControlRotation = true;
	Camera->SetFieldOfView(80.f);

	Body = CreateDefaultSubobject<USceneComponent>(TEXT("BodyRoot"));
	Body->SetupAttachment(GetCapsuleComponent());
	Body->SetRelativeLocation(FVector(0.f, 0.f, -90.f));
	// Модель грузится в BeginPlay: жёсткая ссылка из конструктора не дала бы скрипту карты пересоздавать её
	BodyMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Environment/Meshes/SM_Player.SM_Player")));

	// Фонарик в руке — светит туда, куда смотрит игрок
	Flashlight = CreateDefaultSubobject<USpotLightComponent>(TEXT("Flashlight"));
	Flashlight->SetupAttachment(GetCapsuleComponent());
	Flashlight->SetRelativeLocation(FVector(25.f, 18.f, 45.f));
	Flashlight->IntensityUnits = ELightUnits::Candelas;
	Flashlight->Intensity = 110.f;
	Flashlight->AttenuationRadius = 2600.f;
	Flashlight->InnerConeAngle = 9.f;
	Flashlight->OuterConeAngle = 24.f;
	Flashlight->LightColor = FColor(255, 238, 205);

	Survival = CreateDefaultSubobject<USurvivalComponent>(TEXT("Survival"));

	bUseControllerRotationYaw = true;
	GetCharacterMovement()->MaxWalkSpeed = WalkSpeed;
	GetCharacterMovement()->JumpZVelocity = 380.f;
	GetCharacterMovement()->AirControl = 0.2f;
}

void AHorrorCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AHorrorCharacter, bSprinting);
	DOREPLIFETIME(AHorrorCharacter, SurvivorState);
	DOREPLIFETIME(AHorrorCharacter, bFlashlightOn);
	DOREPLIFETIME(AHorrorCharacter, Car);
	DOREPLIFETIME(AHorrorCharacter, CarSeat);
	DOREPLIFETIME(AHorrorCharacter, bCarryingLog);
	DOREPLIFETIME(AHorrorCharacter, bHasTorch);
	DOREPLIFETIME(AHorrorCharacter, bHasRifle);
	DOREPLIFETIME_CONDITION(AHorrorCharacter, Ammo, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AHorrorCharacter, ReserveAmmo, COND_OwnerOnly);
	DOREPLIFETIME(AHorrorCharacter, bReloading);
	DOREPLIFETIME(AHorrorCharacter, bAiming);
}

void AHorrorCharacter::BeginPlay()
{
	Super::BeginPlay();
	BuildBody();

	// Полено и факел: у себя — перед камерой, у других — в руках тела
	if (GetNetMode() != NM_DedicatedServer)
	{
		using namespace HorrorArt;
		const FLinearColor LogColor(0.62f, 0.46f, 0.3f);
		const FLinearColor StickColor(0.3f, 0.2f, 0.12f);
		const FLinearColor Flame = FLinearColor(1.f, 0.42f, 0.1f) * 2.f;
		auto Pivot = [this](USceneComponent* Parent, const FVector& Loc, bool bFirstPerson)
		{
			USceneComponent* P = AddPivot(this, Parent, Loc, &HeldParts);
			P->SetVisibility(false, true);
			return P;
		};
		auto Part = [this](USceneComponent* Parent, EArtShape Shape, const FVector& Loc, const FVector& Size, const FRotator& Rot,
			const FLinearColor& Color, EArtMat Mat, bool bFirstPerson)
		{
			UStaticMeshComponent* C = AddPart(this, Parent, Shape, Loc, Size, Rot, Color, Mat, false, &HeldParts);
			C->SetOnlyOwnerSee(bFirstPerson);
			C->SetOwnerNoSee(!bFirstPerson);
			C->SetVisibility(false);
			return C;
		};
		HeldLogFP = Pivot(Camera, FVector(48.f, 2.f, -34.f), true);
		Part(HeldLogFP, EArtShape::Cylinder, FVector::ZeroVector, FVector(15.f, 15.f, 70.f), FRotator(0.f, 10.f, 90.f), LogColor, EArtMat::Bark, true);
		HeldLogTP = Pivot(GetCapsuleComponent(), FVector(38.f, 0.f, 5.f), false);
		Part(HeldLogTP, EArtShape::Cylinder, FVector::ZeroVector, FVector(15.f, 15.f, 70.f), FRotator(0.f, 0.f, 90.f), LogColor, EArtMat::Bark, false);

		HeldTorchFP = Pivot(Camera, FVector(70.f, 34.f, -44.f), true);
		Part(HeldTorchFP, EArtShape::Cylinder, FVector::ZeroVector, FVector(3.5f, 3.5f, 50.f), FRotator(-20.f, 0.f, 0.f), StickColor, EArtMat::Bark, true);
		TorchFlameFP = Part(HeldTorchFP, EArtShape::Sphere, FVector(8.5f, 0.f, 26.f), FVector(7.f, 7.f, 12.f), FRotator::ZeroRotator, Flame, EArtMat::Glow, true);
		HeldTorchTP = Pivot(GetCapsuleComponent(), FVector(30.f, 26.f, 10.f), false);
		Part(HeldTorchTP, EArtShape::Cylinder, FVector::ZeroVector, FVector(5.f, 5.f, 60.f), FRotator(-15.f, 0.f, 0.f), StickColor, EArtMat::Bark, false);
		TorchFlameTP = Part(HeldTorchTP, EArtShape::Sphere, FVector(8.f, 0.f, 31.f), FVector(12.f, 12.f, 20.f), FRotator::ZeroRotator, Flame, EArtMat::Glow, false);
		if (BodyAnim.IsBuilt())
		{
			// У тела с суставами факел — в правой руке, полено — на уровне кистей
			if (USceneComponent* Hand = BodyAnim.Rig.Get(BodyAnim.Fore[1]))
			{
				HeldTorchTP->AttachToComponent(Hand, FAttachmentTransformRules::KeepRelativeTransform);
				HeldTorchTP->SetRelativeLocationAndRotation(FVector(17.f, 1.f, -29.f), FRotator(-86.f, 0.f, 0.f));
			}
			HeldLogTP->SetRelativeLocation(FVector(45.f, 0.f, 25.f));
		}

		// Карабин: у себя — у плеча перед камерой, у других — в руках тела
		if (UStaticMesh* RifleMesh = FindUserMesh(TEXT("SM_Rifle")))
		{
			HeldRifleFP = Pivot(Camera, FVector(34.f, 19.f, -25.f), true);
			UStaticMeshComponent* FP = AddMesh(this, HeldRifleFP, RifleMesh, FVector::ZeroVector, FRotator(1.5f, -2.f, 0.f), false, &HeldParts);
			FP->SetOnlyOwnerSee(true);
			FP->SetCastShadow(false);
			// Фонарик светит в упор и пересвечивает оружие — у него свой канал и мягкая подсветка
			FP->SetLightingChannels(false, true, false);
			UPointLightComponent* RifleFill = NewObject<UPointLightComponent>(this, TEXT("RifleFill"));
			RifleFill->SetupAttachment(Camera);
			RifleFill->SetRelativeLocation(FVector(-10.f, -25.f, 25.f));
			RifleFill->IntensityUnits = ELightUnits::Candelas;
			RifleFill->SetIntensity(1.2f);
			RifleFill->SetAttenuationRadius(250.f);
			RifleFill->SetLightColor(FLinearColor(0.7f, 0.78f, 1.f));
			RifleFill->SetCastShadows(false);
			RifleFill->SetLightingChannels(false, true, false);
			RifleFill->RegisterComponent();
			HeldRifleTP = Pivot(GetCapsuleComponent(), FVector(26.f, 14.f, 38.f), false);
			UStaticMeshComponent* TP = AddMesh(this, HeldRifleTP, RifleMesh, FVector::ZeroVector, FRotator::ZeroRotator, false, &HeldParts);
			TP->SetOwnerNoSee(true);
		}
		MuzzleLight = NewObject<UPointLightComponent>(this, TEXT("MuzzleLight"));
		MuzzleLight->SetupAttachment(Camera);
		MuzzleLight->SetRelativeLocation(FVector(120.f, 10.f, -10.f));
		MuzzleLight->IntensityUnits = ELightUnits::Candelas;
		MuzzleLight->SetIntensity(0.f);
		MuzzleLight->SetAttenuationRadius(2500.f);
		MuzzleLight->SetLightColor(FLinearColor(1.f, 0.7f, 0.35f));
		MuzzleLight->SetCastShadows(false);
		MuzzleLight->SetLightingChannels(true, true, false);
		MuzzleLight->RegisterComponent();

		TorchLight = NewObject<UPointLightComponent>(this, TEXT("TorchLight"));
		TorchLight->SetupAttachment(GetCapsuleComponent());
		TorchLight->SetRelativeLocation(FVector(60.f, 40.f, 80.f)); // чуть впереди — не слепит само себя
		TorchLight->IntensityUnits = ELightUnits::Candelas;
		TorchLight->SetIntensity(60.f);
		TorchLight->SetAttenuationRadius(1300.f);
		TorchLight->SetLightColor(FLinearColor(1.f, 0.55f, 0.25f));
		TorchLight->SetCastShadows(false);
		TorchLight->SetVisibility(false);
		TorchLight->RegisterComponent();
		HeldParts.Add(TorchLight);
		UpdateCarried();
	}
	if (IsLocallyControlled())
	{
		ApplySettings();
		// Автотесты: -AutoShotAim — смотреть в оптику, -AutoShotFire=N — выстрелить через N секунд
		const TCHAR* Cmd = FCommandLine::Get();
		float FireAt = 0.f;
		if (FParse::Param(Cmd, TEXT("AutoShotAim")))
		{
			FTimerHandle AimHandle;
			GetWorldTimerManager().SetTimer(AimHandle, this, &AHorrorCharacter::AimPressed, 2.f, false);
		}
		if (FParse::Value(Cmd, TEXT("AutoShotFire="), FireAt) && FireAt > 0.f)
		{
			FTimerHandle FireHandle;
			GetWorldTimerManager().SetTimer(FireHandle, [this]()
			{
				// В тесте со скинволкером — сначала навестись на него
				TActorIterator<ASkinwalker> It(GetWorld());
				if (It && Controller && FParse::Param(FCommandLine::Get(), TEXT("AutoShotFaceSkinwalker")))
				{
					Controller->SetControlRotation((It->GetActorLocation() + FVector(0.f, 0.f, 40.f) - Camera->GetComponentLocation()).Rotation());
				}
				FirePressed();
			}, FireAt, false);
		}
	}
}

void AHorrorCharacter::SetCarryingLog(bool bCarry)
{
	bCarryingLog = bCarry;
	OnRep_Carried();
}

void AHorrorCharacter::SetTorch(bool bTorch)
{
	bHasTorch = bTorch;
	if (bTorch)
	{
		bCarryingLog = false;
	}
	OnRep_Carried();
}

void AHorrorCharacter::OnRep_Carried()
{
	UpdateCarried();
}

void AHorrorCharacter::UpdateCarried()
{
	const bool bShow = !Car && SurvivorState != ESurvivorState::Dragged;
	auto Show = [](USceneComponent* C, bool bVisible)
	{
		if (C)
		{
			C->SetVisibility(bVisible, true);
		}
	};
	Show(HeldLogFP, bShow && bCarryingLog);
	Show(HeldLogTP, bShow && bCarryingLog);
	Show(HeldTorchFP, bShow && bHasTorch);
	Show(HeldTorchTP, bShow && bHasTorch);
	Show(TorchLight, bShow && bHasTorch);
	const bool bRifle = bShow && bHasRifle && !bCarryingLog && !bHasTorch && SurvivorState == ESurvivorState::Alive;
	Show(HeldRifleFP, bRifle);
	Show(HeldRifleTP, bRifle);
}

void AHorrorCharacter::ApplySettings()
{
	const FHorrorSettings& S = FHorrorSettings::Get();
	if (Camera)
	{
		Camera->SetFieldOfView(S.FieldOfView);
		Camera->PostProcessSettings.bOverride_AutoExposureBias = true;
		Camera->PostProcessSettings.AutoExposureBias = S.Brightness;
	}
	S.ApplyAudio(this);
}

int32 AHorrorCharacter::GetColorIndex() const
{
	const AHorrorPlayerState* PS = GetPlayerState<AHorrorPlayerState>();
	return PS ? PS->ColorIndex : 0;
}

// ---------------------------------------------------------------- Input

void AHorrorCharacter::BuildInput()
{
	if (MappingContext)
	{
		return;
	}

	auto MakeAction = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* Action = NewObject<UInputAction>(this, Name);
		Action->ValueType = Type;
		return Action;
	};
	MoveAction = MakeAction(TEXT("IA_Move"), EInputActionValueType::Axis2D);
	LookAction = MakeAction(TEXT("IA_Look"), EInputActionValueType::Axis2D);
	JumpAction = MakeAction(TEXT("IA_Jump"), EInputActionValueType::Boolean);
	SprintAction = MakeAction(TEXT("IA_Sprint"), EInputActionValueType::Boolean);
	InteractAction = MakeAction(TEXT("IA_Interact"), EInputActionValueType::Boolean);
	FlashlightAction = MakeAction(TEXT("IA_Flashlight"), EInputActionValueType::Boolean);
	FireAction = MakeAction(TEXT("IA_Fire"), EInputActionValueType::Boolean);
	AimAction = MakeAction(TEXT("IA_Aim"), EInputActionValueType::Boolean);
	ReloadAction = MakeAction(TEXT("IA_Reload"), EInputActionValueType::Boolean);

	MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Horror"));

	// W/S двигают по оси Y (вперёд/назад), A/D — по X (вбок)
	auto AddMoveKey = [this](const FKey& Key, bool bForwardAxis, bool bNegate)
	{
		FEnhancedActionKeyMapping& Mapping = MappingContext->MapKey(MoveAction, Key);
		if (bForwardAxis)
		{
			UInputModifierSwizzleAxis* Swizzle = NewObject<UInputModifierSwizzleAxis>(MappingContext);
			Swizzle->Order = EInputAxisSwizzle::YXZ;
			Mapping.Modifiers.Add(Swizzle);
		}
		if (bNegate)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(MappingContext));
		}
	};

	AddMoveKey(EKeys::W, true, false);
	AddMoveKey(EKeys::S, true, true);
	AddMoveKey(EKeys::D, false, false);
	AddMoveKey(EKeys::A, false, true);

	MappingContext->MapKey(LookAction, EKeys::Mouse2D);
	MappingContext->MapKey(JumpAction, EKeys::SpaceBar);
	MappingContext->MapKey(SprintAction, EKeys::LeftShift);
	MappingContext->MapKey(InteractAction, EKeys::E);
	MappingContext->MapKey(FlashlightAction, EKeys::F);
	MappingContext->MapKey(FireAction, EKeys::LeftMouseButton);
	MappingContext->MapKey(AimAction, EKeys::RightMouseButton);
	MappingContext->MapKey(ReloadAction, EKeys::R);
}

void AHorrorCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	BuildInput();

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
				ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			Subsystem->RemoveMappingContext(MappingContext);
			Subsystem->AddMappingContext(MappingContext, 0);
		}
	}
}

void AHorrorCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	BuildInput();

	UEnhancedInputComponent* Input = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);
	Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AHorrorCharacter::Move);
	Input->BindAction(MoveAction, ETriggerEvent::Completed, this, &AHorrorCharacter::StopMove);
	Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AHorrorCharacter::Look);
	Input->BindAction(JumpAction, ETriggerEvent::Started, this, &AHorrorCharacter::DoJump);
	Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	Input->BindAction(SprintAction, ETriggerEvent::Started, this, &AHorrorCharacter::StartSprint);
	Input->BindAction(SprintAction, ETriggerEvent::Completed, this, &AHorrorCharacter::StopSprint);
	Input->BindAction(InteractAction, ETriggerEvent::Started, this, &AHorrorCharacter::Interact);
	Input->BindAction(InteractAction, ETriggerEvent::Completed, this, &AHorrorCharacter::InteractReleased);
	Input->BindAction(FlashlightAction, ETriggerEvent::Started, this, &AHorrorCharacter::ToggleFlashlight);
	Input->BindAction(FireAction, ETriggerEvent::Started, this, &AHorrorCharacter::FirePressed);
	Input->BindAction(AimAction, ETriggerEvent::Started, this, &AHorrorCharacter::AimPressed);
	Input->BindAction(AimAction, ETriggerEvent::Completed, this, &AHorrorCharacter::AimReleased);
	Input->BindAction(ReloadAction, ETriggerEvent::Started, this, &AHorrorCharacter::ReloadPressed);
}

void AHorrorCharacter::Move(const FInputActionValue& Value)
{
	if (!IsAlive())
	{
		return;
	}
	const FVector2D Axis = Value.Get<FVector2D>();
	if (Car)
	{
		// В машине WASD — это газ и руль (только у водителя)
		if (IsDriving())
		{
			Car->SetDriverInput(Axis);
		}
		return;
	}
	AddMovementInput(GetActorForwardVector(), Axis.Y);
	AddMovementInput(GetActorRightVector(), Axis.X);
}

void AHorrorCharacter::StopMove(const FInputActionValue& Value)
{
	if (IsDriving())
	{
		Car->SetDriverInput(FVector2D::ZeroVector);
	}
}

void AHorrorCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	const FHorrorSettings& S = FHorrorSettings::Get();
	const float Zoom = FMath::Lerp(1.f, 0.3f, AimAlpha); // в оптике мышь медленнее
	AddControllerYawInput(Axis.X * S.Sensitivity * Zoom);
	AddControllerPitchInput((S.bInvertY ? Axis.Y : -Axis.Y) * S.Sensitivity * Zoom);
}

void AHorrorCharacter::DoJump()
{
	if (IsAlive() && !Car)
	{
		Jump();
	}
}

void AHorrorCharacter::StartSprint()
{
	bSprinting = true;
	ServerSetSprinting(true);
}

void AHorrorCharacter::StopSprint()
{
	bSprinting = false;
	ServerSetSprinting(false);
}

void AHorrorCharacter::ServerSetSprinting_Implementation(bool bNewSprinting)
{
	bSprinting = bNewSprinting;
}

void AHorrorCharacter::ToggleFlashlight()
{
	bFlashlightOn = !bFlashlightOn;
	OnRep_Flashlight();
	ServerSetFlashlight(bFlashlightOn);
}

void AHorrorCharacter::ServerSetFlashlight_Implementation(bool bOn)
{
	bFlashlightOn = bOn;
	OnRep_Flashlight();
}

void AHorrorCharacter::OnRep_Flashlight()
{
	// В машине фонарик только слепил бы отражением от капота — светят фары
	Flashlight->SetVisibility(bFlashlightOn && SurvivorState != ESurvivorState::Dragged && !Car);
}

void AHorrorCharacter::Interact()
{
	// Открыта записка — E её закрывает
	if (AHorrorPlayerController* PC = Cast<AHorrorPlayerController>(GetController()))
	{
		if (PC->IsReadableOpen())
		{
			PC->CloseReadable();
			return;
		}
	}
	bInteractHeld = true;
	ServerInteract();
}

void AHorrorCharacter::InteractReleased()
{
	if (bInteractHeld)
	{
		bInteractHeld = false;
		ServerInteractReleased();
	}
}

void AHorrorCharacter::ServerInteract_Implementation()
{
	bInteractHeld = true;
	if (!IsAlive())
	{
		return;
	}
	if (Car)
	{
		Car->Exit(this);
		return;
	}
	// Сначала — скинволкер рядом (отбить товарища, отбиться, проверить «товарища»)
	for (TActorIterator<ASkinwalker> It(GetWorld()); It; ++It)
	{
		if (It->ReactToConfront(this))
		{
			return;
		}
	}
	// Поднять оглушённого товарища
	for (TActorIterator<AHorrorCharacter> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->GetSurvivorState() == ESurvivorState::Stunned && GetDistanceTo(*It) < 250.f)
		{
			It->Recover();
			return;
		}
	}
	// Сюжетный предмет: записка, печь, дневник, поленница, шкура
	if (AStoryInteractable* Item = FindInteractable())
	{
		AHorrorGameMode* GameMode = GetWorld()->GetAuthGameMode<AHorrorGameMode>();
		if (GameMode && Item->CanUse(this) && GameMode->HandleInteract(this, Item))
		{
			return;
		}
	}
	// Сесть в машину
	if (AHorrorCar* NearCar = FindCarNearby())
	{
		NearCar->Enter(this);
	}
}

void AHorrorCharacter::ServerInteractReleased_Implementation()
{
	bInteractHeld = false;
	if (AHorrorGameMode* GameMode = GetWorld()->GetAuthGameMode<AHorrorGameMode>())
	{
		GameMode->StopInteract(this);
	}
}

AStoryInteractable* AHorrorCharacter::FindInteractable() const
{
	AStoryInteractable* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	const FVector Eye = GetPawnViewLocation();
	for (TActorIterator<AStoryInteractable> It(GetWorld()); It; ++It)
	{
		if (It->IsUsed() || It->IsHidden())
		{
			continue;
		}
		const float Dist = FVector::Dist2D(It->GetActorLocation(), GetActorLocation());
		if (Dist > It->GetUseRadius() || FMath::Abs(It->GetActorLocation().Z - GetActorLocation().Z) > 250.f)
		{
			continue;
		}
		// Чуть выгоднее то, на что смотришь
		const FVector To = (It->GetActorLocation() - Eye).GetSafeNormal2D();
		const float Facing = FVector::DotProduct(GetBaseAimRotation().Vector().GetSafeNormal2D(), To);
		const float Score = Dist - Facing * 80.f;
		if (Score < BestDist && !It->GetHint(this).IsEmpty())
		{
			BestDist = Score;
			Best = *It;
		}
	}
	return Best;
}

AHorrorCar* AHorrorCharacter::FindCarNearby() const
{
	for (TActorIterator<AHorrorCar> It(GetWorld()); It; ++It)
	{
		if (It->HasFreeSeat() && FVector::Dist2D(It->GetActorLocation(), GetActorLocation()) < 380.f
			&& FMath::Abs(It->GetActorLocation().Z - GetActorLocation().Z) < 250.f)
		{
			return *It;
		}
	}
	return nullptr;
}

AHorrorCharacter::FInteractPrompt AHorrorCharacter::GetInteractPrompt() const
{
	FInteractPrompt Prompt;
	if (!IsAlive())
	{
		return Prompt;
	}
	if (Car)
	{
		Prompt.Text = TEXT("Выйти из машины");
		return Prompt;
	}
	bool bCheck = false;
	for (TActorIterator<ASkinwalker> It(GetWorld()); It; ++It)
	{
		const float Dist = GetDistanceTo(*It);
		switch (It->GetState())
		{
		case ESkinwalkerState::Dragging:
			if (Dist < 450.f) { Prompt.Text = TEXT("Отбить товарища!"); return Prompt; }
			break;
		case ESkinwalkerState::Hunting:
			if (Dist < 350.f) { Prompt.Text = TEXT("Отбиваться"); return Prompt; }
			break;
		case ESkinwalkerState::Disguised:
			bCheck |= Dist < 350.f;
			break;
		case ESkinwalkerState::AnimalForm:
			if (Dist < 420.f) { Prompt.Text = TEXT("Спугнуть зверя"); return Prompt; }
			break;
		default:
			break;
		}
	}
	for (TActorIterator<AHorrorCharacter> It(GetWorld()); It; ++It)
	{
		if (*It == this)
		{
			continue;
		}
		const float Dist = GetDistanceTo(*It);
		if (It->GetSurvivorState() == ESurvivorState::Stunned && Dist < 250.f)
		{
			Prompt.Text = TEXT("Поднять товарища");
			return Prompt;
		}
		// Как и у переодетого скинволкера — по подсказке их не отличить
		bCheck |= It->IsAlive() && !It->IsInCar() && Dist < 350.f;
	}
	if (const AStoryInteractable* Item = FindInteractable())
	{
		Prompt.Text = Item->GetHint(this);
		Prompt.bHold = Item->IsHold() && Item->CanUse(this);
		Prompt.bEnabled = Item->CanUse(this);
		if (Prompt.bEnabled || !bCheck)
		{
			return Prompt;
		}
	}
	const bool bCar = FindCarNearby() != nullptr;
	Prompt = FInteractPrompt();
	if (bCheck)
	{
		Prompt.Text = bCar ? TEXT("Проверить товарища / сесть в машину") : TEXT("Проверить товарища");
	}
	else if (bCar)
	{
		Prompt.Text = TEXT("Сесть в машину");
	}
	return Prompt;
}

// ---------------------------------------------------------------- Карабин

void AHorrorCharacter::GiveAmmo(int32 Rounds)
{
	if (HasAuthority())
	{
		ReserveAmmo = static_cast<uint8>(FMath::Clamp<int32>(ReserveAmmo + Rounds, 0, 40));
	}
}

void AHorrorCharacter::Knockdown(float Seconds)
{
	if (!HasAuthority() || SurvivorState != ESurvivorState::Alive || Car)
	{
		return;
	}
	SurvivorState = ESurvivorState::Stunned;
	ApplySurvivorState();
	GetWorldTimerManager().SetTimer(RecoverHandle, this, &AHorrorCharacter::Recover, FMath::Max(Seconds, 0.1f));
}

void AHorrorCharacter::FirePressed()
{
	if (!IsRifleReady() || bReloading)
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now < NextShotTime)
	{
		return;
	}
	if (Ammo == 0)
	{
		ReloadPressed();
		return;
	}
	NextShotTime = Now + 1.15f; // передёрнуть затвор
	Recoil = 1.f;
	MuzzleFlash = 1.f;
	const FVector Start = Camera->GetComponentLocation();
	// От бедра и на бегу — разброс, в оптике — точно
	const float Moving = FMath::Clamp(GetVelocity().Size2D() / SprintSpeed, 0.f, 1.f);
	const float Spread = FMath::Lerp(2.2f + 2.5f * Moving, 0.12f + 0.8f * Moving, AimAlpha);
	const FVector Forward = Controller ? Controller->GetControlRotation().Vector() : Camera->GetForwardVector();
	const FVector Dir = FMath::VRandCone(Forward, FMath::DegreesToRadians(Spread));
	ServerFire(Start, Dir);
	if (Controller)
	{
		// Отдача подбрасывает ствол
		FRotator Rot = Controller->GetControlRotation();
		Rot.Pitch += FMath::Lerp(3.2f, 1.6f, AimAlpha);
		Rot.Yaw += FMath::FRandRange(-0.6f, 0.6f);
		Controller->SetControlRotation(Rot);
	}
}

void AHorrorCharacter::AimPressed()
{
	if (IsRifleReady())
	{
		bAiming = true;
		ServerSetAiming(true);
	}
}

void AHorrorCharacter::AimReleased()
{
	bAiming = false;
	ServerSetAiming(false);
}

void AHorrorCharacter::ServerSetAiming_Implementation(bool bNewAiming)
{
	bAiming = bNewAiming;
}

void AHorrorCharacter::ReloadPressed()
{
	if (IsRifleReady() && !bReloading && Ammo < MagazineSize && ReserveAmmo > 0)
	{
		ServerReload();
	}
}

void AHorrorCharacter::ServerReload_Implementation()
{
	if (!IsRifleReady() || bReloading || Ammo >= MagazineSize || ReserveAmmo == 0)
	{
		return;
	}
	bReloading = true;
	if (AHorrorGameState* Story = GetWorld()->GetGameState<AHorrorGameState>())
	{
		Story->MulticastSfx(ESfx::Bolt, GetActorLocation(), false, 0.7f, 1500.f);
	}
	GetWorldTimerManager().SetTimer(ReloadHandle, this, &AHorrorCharacter::FinishReload, 2.3f);
}

void AHorrorCharacter::FinishReload()
{
	const int32 Take = FMath::Min<int32>(MagazineSize - Ammo, ReserveAmmo);
	Ammo += Take;
	ReserveAmmo -= Take;
	bReloading = false;
	if (AHorrorGameState* Story = GetWorld()->GetGameState<AHorrorGameState>())
	{
		Story->MulticastSfx(ESfx::Bolt, GetActorLocation(), false, 0.7f, 1500.f);
	}
}

bool AHorrorCharacter::TraceShot(const FVector& Start, const FVector& Dir, FVector& OutHit, AActor*& OutActor, bool& bOutHead) const
{
	const float Range = 25000.f;
	FVector End = Start + Dir * Range;
	FHitResult World;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RifleShot), true, this);
	float Best = Range;
	OutActor = nullptr;
	bOutHead = false;
	OutHit = End;
	if (GetWorld()->LineTraceSingleByChannel(World, Start, End, ECC_Visibility, Params))
	{
		Best = World.Distance;
		OutHit = World.ImpactPoint;
		End = OutHit;
	}
	// Капсулы существ проверяем сами: каналы видимости их пропускают
	auto Check = [&](ACharacter* Who, float Leeway)
	{
		if (!Who || Who == this)
		{
			return;
		}
		const UCapsuleComponent* Capsule = Who->GetCapsuleComponent();
		const float R = Capsule->GetScaledCapsuleRadius() * Leeway;
		const float H = Capsule->GetScaledCapsuleHalfHeight();
		const FVector C = Who->GetActorLocation();
		const FVector A = C - FVector(0.f, 0.f, FMath::Max(H - R, 0.f));
		const FVector B = C + FVector(0.f, 0.f, FMath::Max(H - R, 0.f));
		FVector OnRay, OnBody;
		FMath::SegmentDistToSegmentSafe(Start, End, A, B, OnRay, OnBody);
		if (FVector::Dist(OnRay, OnBody) > R)
		{
			return;
		}
		const float Along = FVector::DotProduct(OnRay - Start, Dir);
		if (Along < Best)
		{
			Best = Along;
			OutActor = Who;
			OutHit = OnRay;
			bOutHead = OnRay.Z > C.Z + H * 0.55f;
		}
	};
	for (TActorIterator<ASkinwalker> It(GetWorld()); It; ++It)
	{
		if (It->GetState() != ESkinwalkerState::Dying) Check(*It, 1.3f);
	}
	for (TActorIterator<AWildAnimal> It(GetWorld()); It; ++It)
	{
		if (!It->IsDead() && FVector::DistSquared(It->GetActorLocation(), Start) < FMath::Square(Best + 300.f)) Check(*It, 1.25f);
	}
	for (TActorIterator<AHorrorCharacter> It(GetWorld()); It; ++It)
	{
		if (It->IsAlive() && !It->IsInCar()) Check(*It, 1.f);
	}
	return OutActor != nullptr;
}

void AHorrorCharacter::ServerFire_Implementation(FVector_NetQuantize Start, FVector_NetQuantizeNormal Dir)
{
	const float Now = GetWorld()->GetTimeSeconds();
	float& Next = ServerNextShotTime; // своё время у сервера: у хоста NextShotTime общий с вводом
	if (!IsRifleReady() || bReloading || Ammo == 0 || Now < Next)
	{
		return;
	}
	Next = Now + 1.f;
	--Ammo;
	FVector Origin = Camera->GetComponentLocation();
	if (FVector::Dist(Start, Origin) < 250.f)
	{
		Origin = Start;
	}
	const FVector Aim = Dir.GetSafeNormal();
	FVector Hit;
	AActor* Victim = nullptr;
	bool bHead = false;
	TraceShot(Origin, Aim, Hit, Victim, bHead);
	bool bFlesh = Victim != nullptr;
	if (ASkinwalker* Monster = Cast<ASkinwalker>(Victim))
	{
		Monster->TakeShot(this, Hit, bHead);
	}
	else if (AWildAnimal* Animal = Cast<AWildAnimal>(Victim))
	{
		Animal->Kill(Origin);
	}
	else if (AHorrorCharacter* Mate = Cast<AHorrorCharacter>(Victim))
	{
		Mate->Knockdown(4.f); // своего — не насмерть, но с ног сбивает
		if (USurvivalComponent* MateSurvival = Mate->GetSurvival())
		{
			MateSurvival->AddSanity(-15.f);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("Rifle: %s shot, hit %s%s at %.0f m"), *GetNameSafe(this), *GetNameSafe(Victim), bHead ? TEXT(" (head)") : TEXT(""),
		FVector::Dist(Origin, Hit) / 100.f);

	if (AHorrorGameState* Story = GetWorld()->GetGameState<AHorrorGameState>())
	{
		Story->MulticastSfx(ESfx::Gunshot, Origin, false, 1.8f, 45000.f);
		TWeakObjectPtr<AHorrorGameState> WeakStory = Story;
		TWeakObjectPtr<AHorrorCharacter> WeakSelf = this;
		FTimerHandle BoltHandle;
		GetWorldTimerManager().SetTimer(BoltHandle, [WeakStory, WeakSelf]()
		{
			if (WeakStory.IsValid() && WeakSelf.IsValid())
			{
				WeakStory->MulticastSfx(ESfx::Bolt, WeakSelf->GetActorLocation(), false, 0.6f, 1200.f);
			}
		}, 0.5f, false);
	}
	// Выстрел слышно далеко: звери разбегаются, чудовище запоминает, откуда стреляли
	for (TActorIterator<AWildAnimal> It(GetWorld()); It; ++It)
	{
		if (!It->IsDead() && FVector::DistSquared(It->GetActorLocation(), Origin) < FMath::Square(7000.f))
		{
			It->Scare(Origin);
		}
	}
	for (TActorIterator<ASkinwalker> It(GetWorld()); It; ++It)
	{
		It->HeardShot(this);
	}
	MulticastShotFx(Hit, bFlesh);
	if (Ammo == 0 && ReserveAmmo > 0)
	{
		FTimerHandle AutoReload;
		GetWorldTimerManager().SetTimer(AutoReload, this, &AHorrorCharacter::ServerReload_Implementation, 0.9f, false);
	}
}

void AHorrorCharacter::MulticastShotFx_Implementation(FVector_NetQuantize Hit, bool bFlesh)
{
	if (!IsLocallyControlled())
	{
		MuzzleFlash = 1.f;
		Recoil = 1.f;
	}
}

void AHorrorCharacter::UpdateRifle(float DeltaSeconds)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const bool bReady = IsRifleReady();
	if (!bReady && IsLocallyControlled() && bAiming)
	{
		AimReleased();
	}
	AimAlpha = FMath::FInterpTo(AimAlpha, (bReady && bAiming && !bReloading) ? 1.f : 0.f, DeltaSeconds, 9.f);
	Recoil = FMath::FInterpTo(Recoil, 0.f, DeltaSeconds, 7.f);
	MuzzleFlash = FMath::Max(0.f, MuzzleFlash - DeltaSeconds * 14.f);
	if (MuzzleLight)
	{
		MuzzleLight->SetIntensity(FMath::Square(MuzzleFlash) * 2500.f);
		MuzzleLight->SetVisibility(MuzzleFlash > 0.f);
	}
	const float T = GetWorld()->GetTimeSeconds();
	const float Reload = bReloading ? 1.f : 0.f;
	if (HeldRifleFP && IsLocallyControlled())
	{
		// От бедра — у правого плеча, в прицеле — по центру; при перезарядке наклонён
		const float Move = FMath::Clamp(GetVelocity().Size2D() / SprintSpeed, 0.f, 1.f) * (1.f - AimAlpha);
		const FVector Hip(34.f, 19.f, -25.f);
		const FVector Ads(18.f, 0.f, -8.5f);
		FVector Loc = FMath::Lerp(Hip, Ads, AimAlpha) + FVector(-7.f * Recoil, 0.f, 1.5f * Recoil - 6.f * Reload);
		Loc += FVector(0.f, FMath::Sin(T * 7.f) * 1.2f, FMath::Abs(FMath::Cos(T * 7.f)) * -1.4f) * Move;
		HeldRifleFP->SetRelativeLocationAndRotation(Loc, FRotator(5.f * Recoil - 12.f * Reload, 0.f, 28.f * Reload));
		// В оптике модель прячем — вместо неё рисуется прицельная сетка
		if (bReady)
		{
			HeldRifleFP->SetVisibility(AimAlpha < 0.92f, true);
		}
	}
	if (HeldRifleTP && bReady)
	{
		const float Pitch = FRotator::NormalizeAxis(GetBaseAimRotation().Pitch);
		const float Raise = bAiming ? 1.f : 0.f;
		HeldRifleTP->SetRelativeLocationAndRotation(FVector(26.f - 6.f * Recoil, 14.f - 4.f * Raise, 38.f + 14.f * Raise - 10.f * Reload),
			FRotator(Pitch * (0.4f + 0.6f * Raise) + 6.f * Recoil - 25.f * Reload, 0.f, 0.f));
	}
}

// ---------------------------------------------------------------- Машина

void AHorrorCharacter::SitInCar(AHorrorCar* InCar, int32 Seat)
{
	if (!HasAuthority() || !InCar)
	{
		return;
	}
	Car = InCar;
	CarSeat = Seat;
	ApplySurvivorState();
	AttachToActor(InCar, FAttachmentTransformRules::KeepWorldTransform);
	SetActorRelativeLocation(AHorrorCar::GetSeatOffset(Seat));
	SetActorRelativeRotation(FRotator::ZeroRotator);
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		PC->ClientSetRotation(FRotator(-5.f, InCar->GetActorRotation().Yaw, 0.f));
	}
}

void AHorrorCharacter::LeaveCar(const FVector& Spot)
{
	if (!HasAuthority())
	{
		return;
	}
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	SetActorRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f));
	SetActorLocation(Spot, false, nullptr, ETeleportType::TeleportPhysics);
	Car = nullptr;
	CarSeat = INDEX_NONE;
	ApplySurvivorState();
	if (!IsLocallyControlled())
	{
		ClientLeaveCar(Spot); // своему клиенту — точное место выхода
	}
}

void AHorrorCharacter::SendCarMove(AHorrorCar* InCar, const FVector& Location, const FRotator& Rotation, float Speed)
{
	ServerCarMove(InCar, Location, Rotation, Speed);
}

void AHorrorCharacter::ServerCarMove_Implementation(AHorrorCar* InCar, FVector_NetQuantize10 Location, FRotator Rotation, float Speed)
{
	if (InCar && InCar == Car && InCar->GetDriver() == this)
	{
		InCar->ApplyDriverMove(Location, Rotation, Speed);
	}
}

void AHorrorCharacter::OnRep_Car()
{
	// Не полагаемся на репликацию прикрепления (у своего игрока её может не быть) — садимся сами
	if (Car && CarSeat != INDEX_NONE)
	{
		AttachToActor(Car, FAttachmentTransformRules::KeepWorldTransform);
		SetActorRelativeLocation(AHorrorCar::GetSeatOffset(CarSeat));
		SetActorRelativeRotation(FRotator::ZeroRotator);
		UE_LOG(LogTemp, Display, TEXT("%s seated in car seat %d (local=%d)"), *GetName(), CarSeat, IsLocallyControlled() ? 1 : 0);
	}
	else if (GetAttachParentActor() && GetAttachParentActor()->IsA<AHorrorCar>())
	{
		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	}
	ApplySurvivorState();
}

void AHorrorCharacter::ClientLeaveCar_Implementation(FVector Spot)
{
	if (GetAttachParentActor() && GetAttachParentActor()->IsA<AHorrorCar>())
	{
		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	}
	SetActorRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f));
	SetActorLocation(Spot, false, nullptr, ETeleportType::TeleportPhysics);
}

// ---------------------------------------------------------------- Схватили / отпустили

void AHorrorCharacter::SetDragged(ASkinwalker* By)
{
	if (!HasAuthority() || !By)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(RecoverHandle);
	bCarryingLog = false; // полено падает в снег
	if (bHasTorch)
	{
		if (AHorrorGameMode* GameMode = GetWorld()->GetAuthGameMode<AHorrorGameMode>())
		{
			GameMode->TorchLost(this);
		}
	}
	SurvivorState = ESurvivorState::Dragged;
	ApplySurvivorState();
	AttachToActor(By, FAttachmentTransformRules::KeepWorldTransform);
	// Волочится по снегу за чудовищем, лицом назад
	SetActorRelativeLocation(FVector(-110.f, 0.f, -60.f));
	SetActorRelativeRotation(FRotator(0.f, 180.f, 0.f));
}

void AHorrorCharacter::ReleaseFromDrag(float StunSeconds)
{
	if (!HasAuthority())
	{
		return;
	}
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	SetActorRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f));
	SetActorLocation(GetActorLocation() + FVector(0.f, 0.f, 80.f), false, nullptr, ETeleportType::TeleportPhysics);
	SurvivorState = ESurvivorState::Stunned;
	ApplySurvivorState();
	GetWorldTimerManager().SetTimer(RecoverHandle, this, &AHorrorCharacter::Recover, FMath::Max(StunSeconds, 0.1f));
}

void AHorrorCharacter::Recover()
{
	if (!HasAuthority() || SurvivorState == ESurvivorState::Dragged)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(RecoverHandle);
	SurvivorState = ESurvivorState::Alive;
	ApplySurvivorState();
}

void AHorrorCharacter::OnRep_SurvivorState()
{
	ApplySurvivorState();
}

void AHorrorCharacter::ApplySurvivorState()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	// В машине: сам не ходит, корпус не мешает, тело не торчит сквозь крышу
	bUseControllerRotationYaw = !Car;
	if (Body)
	{
		Body->SetVisibility(!Car, true);
	}
	if (SurvivorState == ESurvivorState::Alive && !Car)
	{
		if (Movement->MovementMode == MOVE_None)
		{
			Movement->SetMovementMode(MOVE_Walking);
		}
	}
	else
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}
	SetActorEnableCollision(SurvivorState != ESurvivorState::Dragged && !Car);
	OnRep_Flashlight();
	UpdateCarried();
}

// ---------------------------------------------------------------- Tick

void AHorrorCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateSpeed();
	UpdateColor();
	UpdateFootsteps(DeltaSeconds);
	UpdateBodyAnimation(DeltaSeconds);
	UpdateRifle(DeltaSeconds);

	// Фонарик смотрит туда же, куда игрок (у чужих — по реплицированному наклону головы)
	Flashlight->SetWorldRotation(GetBaseAimRotation());

	if (TorchLight && TorchLight->IsVisible())
	{
		const float T = GetWorld()->GetTimeSeconds();
		const float Flick = 0.8f + 0.15f * FMath::PerlinNoise1D(T * 4.f) + 0.05f * FMath::Sin(T * 23.f);
		TorchLight->SetIntensity(60.f * Flick);
		const FVector FlameScale(1.f, 1.f, 0.85f + 0.3f * Flick);
		if (TorchFlameFP) TorchFlameFP->SetRelativeScale3D(FVector(0.07f, 0.07f, 0.12f) * FlameScale);
		if (TorchFlameTP) TorchFlameTP->SetRelativeScale3D(FVector(0.12f, 0.12f, 0.2f) * FlameScale);
	}

	if (IsLocallyControlled())
	{
		UpdateScreenEffects(DeltaSeconds);
		UpdateWind(DeltaSeconds);

		// Тест: -AutoDrive — водитель сам жмёт газ
		static const bool bAutoDrive = FParse::Param(FCommandLine::Get(), TEXT("AutoDrive"));
		if (bAutoDrive && IsDriving())
		{
			Car->SetDriverInput(FVector2D(0.25f * FMath::Sin(GetWorld()->GetTimeSeconds() * 0.7f), 1.f));
		}

		// Машина поворачивает — взгляд поворачивается вместе с ней
		if (Car && Controller)
		{
			const float CarYaw = Car->GetActorRotation().Yaw;
			if (bHadCarYaw)
			{
				FRotator Rot = Controller->GetControlRotation();
				Rot.Yaw += FRotator::NormalizeAxis(CarYaw - LastCarYaw);
				Controller->SetControlRotation(Rot);
			}
			LastCarYaw = CarYaw;
			bHadCarYaw = true;
		}
		else
		{
			bHadCarYaw = false;
		}
	}
}

void AHorrorCharacter::BuildBody()
{
	if (GetNetMode() == NM_DedicatedServer || BodyAnim.IsBuilt())
	{
		return;
	}
	if (HorrorRig::Build(this, Body, MakeArrayView(RigLayout::Player), BodyAnim.Rig, BodyParts))
	{
		BodyAnim.Bind();
	}
	else if (UStaticMesh* Whole = BodyMesh.LoadSynchronous())
	{
		// Частей нет — старая цельная модель, без анимации
		UStaticMeshComponent* WholeComp = HorrorArt::AddMesh(this, Body, Whole, FVector::ZeroVector, FRotator::ZeroRotator, false, &BodyParts);
		WholeComp->SetCastShadow(true);
		BodyAnim.Rig.Meshes.Add(WholeComp);
	}
	for (UStaticMeshComponent* Part : BodyAnim.Rig.Meshes)
	{
		Part->SetOwnerNoSee(true);
	}
	AppliedColor = INDEX_NONE;
	ParkaMaterial = nullptr;
	Body->SetVisibility(!Car, true);
}

void AHorrorCharacter::UpdateBodyAnimation(float DeltaSeconds)
{
	if (!BodyAnim.IsBuilt() || Car)
	{
		return;
	}
	// Своё тело игрок не видит — но тень от него есть, так что анимируем всегда
	FHumanPoseInput In;
	In.Speed = GetVelocity().Size2D();
	In.AimPitch = FRotator::NormalizeAxis(GetBaseAimRotation().Pitch);
	In.bHoldTorch = bHasTorch;
	In.bCarry = bCarryingLog || IsRifleReady(); // карабин держат двумя руками
	In.bLying = SurvivorState == ESurvivorState::Stunned;
	In.bDragged = SurvivorState == ESurvivorState::Dragged;
	In.bInAir = GetCharacterMovement()->IsFalling() && SurvivorState == ESurvivorState::Alive;
	BodyAnim.Animate(In, DeltaSeconds);
}

ACabin* AHorrorCharacter::FindCabin() const
{
	for (TActorIterator<ACabin> It(GetWorld()); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

void AHorrorCharacter::UpdateFootsteps(float DeltaSeconds)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (Car || !IsAlive() || !Movement->IsMovingOnGround())
	{
		StepDistance = 0.f;
		return;
	}
	const float Speed = GetVelocity().Size2D();
	const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const ACabin* Cabin = FindCabin();
	const bool bWood = Cabin && Cabin->IsInside(GetActorLocation());
	// Свои шаги тише: слышно, но не мешает слушать лес
	const float Volume = (IsLocallyControlled() ? 0.3f : 0.55f) * (bSprinting ? 1.25f : 1.f);
	HorrorArt::TickFootsteps(this, StepDistance, Speed, DeltaSeconds, bSprinting ? 105.f : 78.f,
		bWood ? ESfx::StepWood : ESfx::StepSnow, Feet, Volume, 1800.f);
}

void AHorrorCharacter::UpdateWind(float DeltaSeconds)
{
	if (!WindAudio)
	{
		WindAudio = HorrorArt::StartWind(this);
		if (!WindAudio)
		{
			return;
		}
	}
	// Ночью и у логова ветер злее; в хижине и в машине — глухой гул за стенами
	float Level = 0.55f;
	float Cutoff = 20000.f;
	if (const AHorrorGameState* Story = GetWorld()->GetGameState<AHorrorGameState>())
	{
		if (Story->Stage >= EStoryStage::Night && Story->Stage <= EStoryStage::Lair)
		{
			Level = 0.75f;
		}
		else if (Story->Stage == EStoryStage::Victory)
		{
			Level = 0.3f; // рассвет — стихло
		}
	}
	const ACabin* Cabin = FindCabin();
	if (Car)
	{
		Level *= 0.35f;
		Cutoff = 700.f;
	}
	else if (Cabin && Cabin->IsInside(GetActorLocation()))
	{
		Level *= 0.45f;
		Cutoff = 900.f;
	}
	WindLevel = WindLevel < 0.f ? Level : FMath::FInterpTo(WindLevel, Level, DeltaSeconds, 2.f);
	WindCutoff = FMath::Exp(FMath::FInterpTo(FMath::Loge(WindCutoff), FMath::Loge(Cutoff), DeltaSeconds, 3.f));
	WindAudio->SetVolumeMultiplier(WindLevel);
	WindAudio->SetLowPassFilterFrequency(WindCutoff);
}

void AHorrorCharacter::UpdateSpeed()
{
	const float Base = bSprinting ? SprintSpeed : WalkSpeed;
	const float ColdAlpha = Survival ? Survival->GetColdAlpha() : 0.f;
	GetCharacterMovement()->MaxWalkSpeed = Base * FMath::Lerp(1.f, FrozenSpeedMultiplier, ColdAlpha);
}

void AHorrorCharacter::UpdateColor()
{
	const AHorrorPlayerState* PS = GetPlayerState<AHorrorPlayerState>();
	if (!PS || !Body || PS->ColorIndex == AppliedColor)
	{
		return;
	}
	if (!ParkaMaterial)
	{
		ParkaMaterial = HorrorRig::MakeSlotMaterial(this, BodyAnim.Rig, TEXT("MI_Parka"));
	}
	if (ParkaMaterial)
	{
		ParkaMaterial->SetVectorParameterValue(TEXT("Tint"), AHorrorPlayerState::GetParkaColor(PS->ColorIndex));
	}
	AppliedColor = PS->ColorIndex;
}

void AHorrorCharacter::UpdateScreenEffects(float DeltaSeconds)
{
	if (!Survival || !Camera)
	{
		return;
	}

	const float ColdAlpha = Survival->GetColdAlpha();
	const float HallucinationAlpha = Survival->GetHallucinationAlpha();
	const float Time = GetWorld()->GetTimeSeconds();
	CaptureFx = FMath::FInterpTo(CaptureFx, IsAlive() ? 0.f : 1.f, DeltaSeconds, 2.f);

	FPostProcessSettings& PP = Camera->PostProcessSettings;
	Camera->PostProcessBlendWeight = 1.f;

	// Холод: картинка выцветает и синеет, края темнеют. Схватили — всё краснеет и меркнет.
	const float Saturation = FMath::Lerp(FMath::Lerp(0.85f, 0.25f, ColdAlpha), 0.15f, CaptureFx);
	PP.bOverride_ColorSaturation = true;
	PP.ColorSaturation = FVector4(Saturation, Saturation, Saturation, 1.f);
	PP.bOverride_ColorGain = true;
	PP.ColorGain = FVector4(
		FMath::Lerp(1.f, 0.8f, ColdAlpha),
		FMath::Lerp(FMath::Lerp(1.f, 0.9f, ColdAlpha), 0.45f, CaptureFx),
		FMath::Lerp(1.f, 0.4f, CaptureFx),
		1.f);
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.4f + 0.6f * ColdAlpha + 0.4f * HallucinationAlpha + 1.4f * CaptureFx;

	// Галлюцинации: цветные края, зерно, «дыхание» поля зрения
	PP.bOverride_SceneFringeIntensity = true;
	PP.SceneFringeIntensity = 5.f * FMath::Max(HallucinationAlpha, CaptureFx);
	PP.bOverride_FilmGrainIntensity = true;
	PP.bOverride_BloomIntensity = true;
	PP.BloomIntensity = 0.24f;
	PP.FilmGrainIntensity = 0.65f * FMath::Max(HallucinationAlpha, CaptureFx);

	const float Breathing = FMath::Sin(Time * 1.3f) * 6.f * HallucinationAlpha * HallucinationAlpha;
	Camera->SetFieldOfView(FMath::Lerp(FHorrorSettings::Get().FieldOfView + Breathing, 20.f, FMath::Square(AimAlpha)));
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = FHorrorSettings::Get().Brightness;
}

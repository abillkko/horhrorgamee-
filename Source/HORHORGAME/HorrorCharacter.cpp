#include "HorrorCharacter.h"

#include "SurvivalComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Net/UnrealNetwork.h"

AHorrorCharacter::AHorrorCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(40.f, 90.f);

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0.f, 0.f, 64.f));
	Camera->bUsePawnControlRotation = true;
	Camera->SetFieldOfView(80.f);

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
}

// ---------------------------------------------------------------- Input

void AHorrorCharacter::BuildInput()
{
	if (MappingContext)
	{
		return;
	}

	MoveAction = NewObject<UInputAction>(this, TEXT("IA_Move"));
	MoveAction->ValueType = EInputActionValueType::Axis2D;

	LookAction = NewObject<UInputAction>(this, TEXT("IA_Look"));
	LookAction->ValueType = EInputActionValueType::Axis2D;

	JumpAction = NewObject<UInputAction>(this, TEXT("IA_Jump"));
	JumpAction->ValueType = EInputActionValueType::Boolean;

	SprintAction = NewObject<UInputAction>(this, TEXT("IA_Sprint"));
	SprintAction->ValueType = EInputActionValueType::Boolean;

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
}

void AHorrorCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	BuildInput();

	if (const APlayerController* PC = Cast<APlayerController>(GetController()))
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
	Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AHorrorCharacter::Look);
	Input->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
	Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	Input->BindAction(SprintAction, ETriggerEvent::Started, this, &AHorrorCharacter::StartSprint);
	Input->BindAction(SprintAction, ETriggerEvent::Completed, this, &AHorrorCharacter::StopSprint);
}

void AHorrorCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	AddMovementInput(GetActorForwardVector(), Axis.Y);
	AddMovementInput(GetActorRightVector(), Axis.X);
}

void AHorrorCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(-Axis.Y);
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

// ---------------------------------------------------------------- Tick

void AHorrorCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateSpeed();

	if (IsLocallyControlled())
	{
		UpdateScreenEffects();
	}
}

void AHorrorCharacter::UpdateSpeed()
{
	const float Base = bSprinting ? SprintSpeed : WalkSpeed;
	const float ColdAlpha = Survival ? Survival->GetColdAlpha() : 0.f;
	GetCharacterMovement()->MaxWalkSpeed = Base * FMath::Lerp(1.f, FrozenSpeedMultiplier, ColdAlpha);
}

void AHorrorCharacter::UpdateScreenEffects()
{
	if (!Survival || !Camera)
	{
		return;
	}

	const float ColdAlpha = Survival->GetColdAlpha();
	const float HallucinationAlpha = Survival->GetHallucinationAlpha();
	const float Time = GetWorld()->GetTimeSeconds();

	FPostProcessSettings& PP = Camera->PostProcessSettings;
	Camera->PostProcessBlendWeight = 1.f;

	// Холод: картинка выцветает и синеет, края темнеют
	const float Saturation = FMath::Lerp(0.85f, 0.25f, ColdAlpha);
	PP.bOverride_ColorSaturation = true;
	PP.ColorSaturation = FVector4(Saturation, Saturation, Saturation, 1.f);
	PP.bOverride_ColorGain = true;
	PP.ColorGain = FVector4(FMath::Lerp(1.f, 0.8f, ColdAlpha), FMath::Lerp(1.f, 0.9f, ColdAlpha), 1.f, 1.f);
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.4f + 0.6f * ColdAlpha + 0.4f * HallucinationAlpha;

	// Галлюцинации: цветные края, зерно, «дыхание» поля зрения
	PP.bOverride_SceneFringeIntensity = true;
	PP.SceneFringeIntensity = 5.f * HallucinationAlpha;
	PP.bOverride_FilmGrainIntensity = true;
	PP.FilmGrainIntensity = 0.15f + 0.85f * HallucinationAlpha;

	const float Breathing = FMath::Sin(Time * 1.3f) * 6.f * HallucinationAlpha * HallucinationAlpha;
	Camera->SetFieldOfView(80.f + Breathing);
}

#pragma once

#include "CoreMinimal.h"
#include "FGGamePhaseManager.h"
#include "FGResourceSinkSubsystem.h"
#include "Subsystem/ModSubsystem.h"
#include "Subsystem/ApSubsystem.h"
#include "Subsystem/ApSchematicPatcherSubsystem.h"
#include "Data/ApGraphs.h"
#include "Misc/DateTime.h"

#include "ApGoalSubsystem.generated.h"

USTRUCT(BlueprintType)
struct ARCHIPELAGO_API FApReplicatedGoalSelection
{
	GENERATED_BODY()
public:
	// Value constructor
	FApReplicatedGoalSelection(bool requireAllGoals, bool spaceElevatorEnabled, bool resourceSinkEnabled, bool resourceSinkPerMinuteEnabled, bool explorationEnabled, bool ficsmasEnabled, 
		uint8 finalSpaceElevatorGoal, uint64 resourceSinkTotalAmount, uint32 resourceSinkPerMinuteThreshold)
		//current format 
		// first byte (7-0): <requireAllGoals:1>,<unused:2>,<ficsmasEnabled:1>,<explorationEnabled:1>,<resourceSinkPerMinuteEnabled:1>,<resourceSinkEnabled:1>,<spaceElevatorEnabled :1>
		// second byte (15-8): <goaled:1>,<unused:2>,<ficsmasCompleted:1>,<explorationCompleted:1>,<resourceSinkPerMinuteCompleted:1>,<resourceSinkCompleted:1>,<spaceElevatorCompleted:1>
		// third byte (23-16): <unused:8>
		// fourth byte (31-24): <finalSpaceElevatorTier:3>,<unused:5>
		: data(
			(static_cast<uint32>(requireAllGoals) << 7)
			| (static_cast<uint32>(spaceElevatorEnabled) << 0)
			| (static_cast<uint32>(resourceSinkEnabled) << 1)
			| (static_cast<uint32>(resourceSinkPerMinuteEnabled) << 2)
			| (static_cast<uint32>(explorationEnabled) << 3)
			| (static_cast<uint32>(ficsmasEnabled) << 4)
			| (static_cast<uint32>(finalSpaceElevatorGoal & 0x7) << 29)
		),
		perMinuteResourceSinkThreshold(resourceSinkPerMinuteThreshold),
		finalResourceSinkPoints(resourceSinkTotalAmount)
	{
	}
	// Default constructor
	FApReplicatedGoalSelection()
		: data(0), perMinuteResourceSinkThreshold(0), finalResourceSinkPoints(0)
	{
	}
	// Copy constructor
	FApReplicatedGoalSelection(const FApReplicatedGoalSelection& Other)
		: data(Other.data), perMinuteResourceSinkThreshold(Other.perMinuteResourceSinkThreshold), finalResourceSinkPoints(Other.finalResourceSinkPoints)
	{
	}

private:
	UPROPERTY(SaveGame)
	uint32 data;

	UPROPERTY(SaveGame)
	uint32 perMinuteResourceSinkThreshold;

	UPROPERTY(SaveGame)
	uint64 finalResourceSinkPoints;

public:
	FORCEINLINE bool IsSpaceElevatorGoalEnabled() const { return (data & 1 << 0) != 0; }
	FORCEINLINE bool IsResourceSinkGoalEnabled() const { return (data & 1 << 1) != 0; }
	FORCEINLINE bool IsResourceSinkPerMinuteGoalEnabled() const { return (data & 1 << 2) != 0; }
	FORCEINLINE bool IsExplorationGoalEnabled() const { return (data & 1 << 3) != 0; }
	FORCEINLINE bool IsFicsmasGoalEnabled() const { return (data & 1 << 4) != 0; }
	FORCEINLINE bool RequireAllGoals() const { return (data & 1 << 7) != 0; }

	FORCEINLINE bool GetSpaceElevatorCompleted() const { return (data & (1 << 8)) != 0; }
	FORCEINLINE bool GetResourceSinkCompleted() const { return (data & (1 << 9)) != 0; }
	FORCEINLINE bool GetResourceSinkPerMinuteCompleted() const { return (data & (1 << 10)) != 0; }
	FORCEINLINE bool GetExplorationCompleted() const { return (data & (1 << 11)) != 0; }
	FORCEINLINE bool GetFicsmasCompleted() const { return (data & (1 << 12)) != 0; }
	FORCEINLINE bool GetGoaled() const { return (data & (1 << 15)) != 0; }

	FORCEINLINE void SetSpaceElevatorCompleted() { data |= (1 << 8); }
	FORCEINLINE void SetResourceSinkCompleted() { data |= (1 << 9); }
	FORCEINLINE void SetResourceSinkPerMinuteCompleted() { data |= (1 << 10); }
	FORCEINLINE void SetExplorationCompleted() { data |= (1 << 11); }
	FORCEINLINE void SetFicsmasCompleted() { data |= (1 << 12); }
	FORCEINLINE void SetGoaled() { data |= (1 << 15); }

	FORCEINLINE uint8 GetFinalSpaceElevatorTier() const { return (data & 0xE0000000) >> 29; }
	FORCEINLINE int64 GetFinalResourceSinkPoints() const { return finalResourceSinkPoints; }
	FORCEINLINE uint32 GePerMinuteResourceSinkThreshold() const { return perMinuteResourceSinkThreshold; }

	FORCEINLINE bool IsInitialized() const { return data != 0; }
};

UCLASS()
class ARCHIPELAGO_API AApGoalSubsystem : public AModSubsystem, public IFGSaveInterface
{
	GENERATED_BODY()

public:
	AApGoalSubsystem();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type endPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Begin IFGSaveInterface
	virtual void PreSaveGame_Implementation(int32 saveVersion, int32 gameVersion) override;
	virtual void PostSaveGame_Implementation(int32 saveVersion, int32 gameVersion) override {};
	virtual void PreLoadGame_Implementation(int32 saveVersion, int32 gameVersion) override {};
	virtual void PostLoadGame_Implementation(int32 saveVersion, int32 gameVersion) override;
	virtual void GatherDependencies_Implementation(TArray<UObject*>& out_dependentObjects) override {};
	virtual bool NeedTransform_Implementation() override { return false; };
	virtual bool ShouldSave_Implementation() const override { return true; };
	// End IFSaveInterface

	static AApGoalSubsystem* Get(UWorld* world);
	UFUNCTION(BlueprintPure, Category = "Schematic", DisplayName = "Get Ap Goal Subsystem", Meta = (DefaultToSelf = "worldContext"))
	static AApGoalSubsystem* Get(UObject* worldContext);

private:
	AFGGamePhaseManager* phaseManager;
	AFGResourceSinkSubsystem* resourceSinkSubsystem;
	AFGSchematicManager* schematicManager;

	TSubclassOf<class UFGSchematic> explorationGoalSchematic;
	TSubclassOf<class UFGSchematic> finalFicsmasSchematic;

	UPROPERTY(SaveGame, Replicated)
	FApReplicatedGoalSelection ReplicatedGoals = FApReplicatedGoalSelection();

public:
	bool AreGoalsCompleted();

	UFUNCTION(BlueprintCallable, BlueprintPure)
	TArray<FApGraphInfo> GetResourceSinkGoalGraphs() const;

	UFUNCTION(BlueprintCallable, BlueprintPure)
	int GetRemainingSecondsForResourceSinkPerMinuteGoal() const;

	UFUNCTION(BlueprintCallable, BlueprintPure)
	int GetTotalSecondsForResourceSinkPerMinuteGoal() const;

	UFUNCTION(BlueprintCallable, BlueprintPure)
	bool IsResourceSinkPerMinuteCountdownStarted() const { return countdownStartedTime.GetYear() > 2000; };

	UFUNCTION(BlueprintCallable, BlueprintPure)
	FApReplicatedGoalSelection GetReplicatedGoals() const { return ReplicatedGoals; }

	UFUNCTION(BlueprintCallable, BlueprintPure)
	FTimespan GetPerMinuteSinkGoalRemainingTime() const;

	UFUNCTION(BlueprintCallable, BlueprintPure)
	int64 GetTotalRemainingPoints() const;

public:
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool IsSpaceElevatorGoalEnabled() const { return ReplicatedGoals.IsSpaceElevatorGoalEnabled(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool IsResourceSinkGoalEnabled() const { return ReplicatedGoals.IsResourceSinkGoalEnabled(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool IsResourceSinkPerMinuteGoalEnabled() const { return ReplicatedGoals.IsResourceSinkPerMinuteGoalEnabled(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool IsExplorationGoalEnabled() const { return ReplicatedGoals.IsExplorationGoalEnabled(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool IsFicsmasGoalEnabled() const { return ReplicatedGoals.IsFicsmasGoalEnabled(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool RequireAllGoals() const { return ReplicatedGoals.RequireAllGoals(); }

	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool GetSpaceElevatorCompleted() const { return ReplicatedGoals.GetSpaceElevatorCompleted(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool GetResourceSinkCompleted() const { return ReplicatedGoals.GetResourceSinkCompleted(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool GetResourceSinkPerMinuteCompleted() const { return ReplicatedGoals.GetResourceSinkPerMinuteCompleted(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool GetExplorationCompleted() const { return ReplicatedGoals.GetExplorationCompleted(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool GetFicsmasCompleted() const { return ReplicatedGoals.GetFicsmasCompleted(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE bool GetGoaled() const { return ReplicatedGoals.GetGoaled(); }

	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE uint8 GetFinalSpaceElevatorTier() const { return ReplicatedGoals.GetFinalSpaceElevatorTier(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE int64 GetFinalResourceSinkPoints() const { return ReplicatedGoals.GetFinalResourceSinkPoints(); }
	UFUNCTION(BlueprintCallable, BlueprintPure)
	FORCEINLINE int64 GePerMinuteResourceSinkThreshold() const { return ReplicatedGoals.GePerMinuteResourceSinkThreshold(); }

private:
	const FTimespan totalResourceSinkPerMinuteDuration = FTimespan(0, 0, 10, 0, 0);

	bool isInitilized = false;

	bool hasSentGoal = false;

	bool hooksInitialized = false;
	FDelegateHandle hookHandler;

	UPROPERTY(SaveGame, Replicated)
	TArray<float> totalRemainingPointHistory;

	UPROPERTY(SaveGame)
	int remainingSecondsForPerMinuteGoal;

	UPROPERTY(Replicated)
	FDateTime countdownStartedTime;

	void InitializeTotalRemainingPointHistory();

	bool CheckSpaceElevatorGoal();
	bool CheckResourceSinkPointsGoal();
	bool CheckResourceSinkPointPerMinuteGoal() const;
	bool CheckExplorationGoal();
	bool CheckFicsmasGoal();

	void UpdateResourceSinkPerMinuteGoal();
	void UpdateTotalRemainingPointHistory();

	void TryInitializeClientSubsystems();

	UFUNCTION() //required for event hookup
	void OnBaseGameSubsystemsAvailable();
};

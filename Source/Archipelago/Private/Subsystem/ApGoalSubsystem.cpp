#include "Subsystem/ApGoalSubsystem.h"
#include "FGGamePhase.h"
#include "FGGameState.h"
#include "Net/UnrealNetwork.h"
#include "Patching/NativeHookManager.h"
#include "Subsystem/SubsystemActorManager.h"

AApGoalSubsystem::AApGoalSubsystem() : Super() {
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickInterval = 1.0f;

	ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer_Replicate;
}

AApGoalSubsystem* AApGoalSubsystem::Get(UWorld* world) {
	USubsystemActorManager* SubsystemActorManager = world->GetSubsystem<USubsystemActorManager>();
	fgcheck(SubsystemActorManager);

	return SubsystemActorManager->GetSubsystemActor<AApGoalSubsystem>();
}

AApGoalSubsystem* AApGoalSubsystem::Get(UObject* worldContext) {
	UWorld* world = GEngine->GetWorldFromContextObject(worldContext, EGetWorldErrorMode::Assert);

	return Get(world);
}

void AApGoalSubsystem::BeginPlay() {
	Super::BeginPlay();

	countdownStartedTime = FDateTime::MinValue();

	UWorld* world = GetWorld();
	fgcheck(world != nullptr)

	if (HasAuthority()) {
		phaseManager = AFGGamePhaseManager::Get(world);
		schematicManager = AFGSchematicManager::Get(world);
		resourceSinkSubsystem = AFGResourceSinkSubsystem::Get(world);

		AApSchematicPatcherSubsystem* schematicPatcher = AApSchematicPatcherSubsystem::Get(world);
		explorationGoalSchematic = schematicPatcher->GetExplorationSchematic();
		finalFicsmasSchematic = schematicPatcher->GetFinalFicsmasSchematic();

		if (!hooksInitialized && !WITH_EDITOR) {
			hookHandler = SUBSCRIBE_METHOD_AFTER(AFGResourceSinkSubsystem::CalculateAccumulatedPointsPastInterval, [this](AFGResourceSinkSubsystem* self) {
				UpdateTotalRemainingPointHistory();
			});

			hooksInitialized = true;
		}

		TryInitializeClientSubsystems();
	} else {
		if (AFGGameState* factoryGameState = Cast<AFGGameState>(world->GetGameState())) {
			factoryGameState->mOnClientSubsystemsValid.AddDynamic(this, &AApGoalSubsystem::OnBaseGameSubsystemsAvailable);

			if (factoryGameState->AreClientSubsystemsValid()) {
				OnBaseGameSubsystemsAvailable();
			}
		}
		else {
			UE_LOG(LogApSchematicPatcherSubsystem, Fatal, TEXT("AApGoalSubsystem::BeginPlay() client failed to get AFGGameState*"));
		}
	}
}

void AApGoalSubsystem::EndPlay(const EEndPlayReason::Type endPlayReason) {
	if (hookHandler.IsValid())
		UNSUBSCRIBE_METHOD(AFGResourceSinkSubsystem::CalculateAccumulatedPointsPastInterval, hookHandler);
}

void AApGoalSubsystem::TryInitializeClientSubsystems() {
	if (IsValid(resourceSinkSubsystem))
		return;

	resourceSinkSubsystem = AFGResourceSinkSubsystem::Get(GetWorld());
}

void AApGoalSubsystem::OnBaseGameSubsystemsAvailable() {
	TryInitializeClientSubsystems();
}

void AApGoalSubsystem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AApGoalSubsystem, ReplicatedGoals);
	DOREPLIFETIME(AApGoalSubsystem, countdownStartedTime);
}

void AApGoalSubsystem::Tick(float DeltaTime) {
	Super::Tick(DeltaTime);

	if (!HasAuthority())
	{
		SetActorTickEnabled(false);
		return;
	}
	
	if (isInitilized)
	{
		UpdateResourceSinkPerMinuteGoal();

		if (hasSentGoal)
			return;

		if (AreGoalsCompleted()) {
			AApConnectionInfoSubsystem* connectionInfoSubsystem = AApConnectionInfoSubsystem::Get(GetWorld());

			if (connectionInfoSubsystem->GetConnectionState() != EApConnectionState::Connected)
			{
				UE_LOG(LogApSubsystem, Display, TEXT("goal re completed but we are not connected to the to server"));
			}
			else
			{
				AApSubsystem* ap = AApSubsystem::Get(GetWorld());
				ap->MarkGameAsDone();
			}

			hasSentGoal = true;
		}
	}
	else
	{
		if (!ReplicatedGoals.IsInitialized())
		{
			AApServerSlotDataSubsystem* serverSlotData = AApServerSlotDataSubsystem::Get(GetWorld());
			AApConnectionInfoSubsystem* connectionInfoSubsystem = AApConnectionInfoSubsystem::Get(GetWorld());

			if (connectionInfoSubsystem->GetConnectionState() != EApConnectionState::Connected || !serverSlotData->HasLoadedSlotData())
				return;

			FApReplicatedGoalSelection goalSettings(
				serverSlotData->RequireAllGoals(),
				serverSlotData->IsSpaceElevatorGoalEnabled(),
				serverSlotData->IsResourceSinkGoalEnabled(),
				serverSlotData->IsResourceSinkPerMinuteGoalEnabled(),
				serverSlotData->IsExplorationGoalEnabled(),
				serverSlotData->IsFicsmasGoalEnabled(),
				serverSlotData->GetFinalSpaceElevatorTier(),
				serverSlotData->GetFinalResourceSinkPoints(),
				serverSlotData->GetPerMinuteResourceSinkPoints()
			);

			ReplicatedGoals = goalSettings;
		}

		InitializeTotalRemainingPointHistory();

		isInitilized = true;
	}
}

TArray<FApGraphInfo> AApGoalSubsystem::GetResourceSinkGoalGraphs() const {
	const FLinearColor perMinuteOnTrackColor(0, 0.5f, 0);
	const FLinearColor completedColor(0, 0.9f, 0);
	const FLinearColor perMinuteColor(0.9f, 0, 0.2f);
	const FLinearColor totalColor(0.1f, 0, 0.9f);

	if (!IsValid(resourceSinkSubsystem))
		return TArray<FApGraphInfo>();

	TArray<FApGraphInfo> graphs;

	if (ReplicatedGoals.IsResourceSinkPerMinuteGoalEnabled()) {
		FApGraphInfo resourceSinkPerMinuteThresholdGraph;
		FString remaining;

		if (ReplicatedGoals.GetResourceSinkPerMinuteCompleted())
			remaining = TEXT("done");
		else
			remaining = GetPerMinuteSinkGoalRemainingTime().ToString(TEXT("%m:%s")).RightChop(1);

		resourceSinkPerMinuteThresholdGraph.Id = FString(TEXT("RSPMG"));
		resourceSinkPerMinuteThresholdGraph.DisplayName = FText::FromString(FString::Format(TEXT("P/Min Goal ({0})"), { *remaining }));
		resourceSinkPerMinuteThresholdGraph.Suffix = FText::FromString(TEXT("p/min"));
		resourceSinkPerMinuteThresholdGraph.FullName = FText::FromString(TEXT("ResourceSink points per minute Threshold"));
		resourceSinkPerMinuteThresholdGraph.Description =
			FText::FromString(TEXT("Maintain your standard points above this line for 10 minutes to complete your ResourceSink points per minute goal"));

		if (ReplicatedGoals.GetResourceSinkPerMinuteCompleted())
			resourceSinkPerMinuteThresholdGraph.Color = completedColor;
		else if (countdownStartedTime.GetYear() > 2000)
			resourceSinkPerMinuteThresholdGraph.Color = perMinuteOnTrackColor;
		else
			resourceSinkPerMinuteThresholdGraph.Color = perMinuteColor;

		resourceSinkPerMinuteThresholdGraph.DataPoints.SetNum(resourceSinkSubsystem->mGlobalHistorySize);
		for (int i = 0; i < resourceSinkPerMinuteThresholdGraph.DataPoints.Num(); i++) {
			resourceSinkPerMinuteThresholdGraph.DataPoints[i] = ReplicatedGoals.GePerMinuteResourceSinkThreshold();
		}

		graphs.Add(resourceSinkPerMinuteThresholdGraph);
	}

	if (ReplicatedGoals.IsResourceSinkGoalEnabled()) {
		FApGraphInfo totalResourceSinkGoal;

		totalResourceSinkGoal.Id = FString(TEXT("TPG"));
		totalResourceSinkGoal.DisplayName = FText::FromString(TEXT("Remaining for Goal"));
		totalResourceSinkGoal.Suffix = FText::FromString(TEXT("p"));
		totalResourceSinkGoal.FullName = FText::FromString(TEXT("ResourceSink points total Threshold"));
		totalResourceSinkGoal.Description =
			FText::FromString(TEXT("Get a total points value above this line to complete your ResourceSink points total"));

		int64 remaining = GetTotalRemainingPoints();

		if (remaining == 0)
			totalResourceSinkGoal.Color = completedColor;
		else
			totalResourceSinkGoal.Color = totalColor;

		totalResourceSinkGoal.DataPoints = totalRemainingPointHistory;

		graphs.Add(totalResourceSinkGoal);
	}

	return graphs;
}

int AApGoalSubsystem::GetRemainingSecondsForResourceSinkPerMinuteGoal() const {
	return GetPerMinuteSinkGoalRemainingTime().GetTotalSeconds();
}

int AApGoalSubsystem::GetTotalSecondsForResourceSinkPerMinuteGoal() const {
	return totalResourceSinkPerMinuteDuration.GetTotalSeconds();
}

void AApGoalSubsystem::UpdateResourceSinkPerMinuteGoal() {
	if (!ReplicatedGoals.IsResourceSinkPerMinuteGoalEnabled() || ReplicatedGoals.GetResourceSinkPerMinuteCompleted())
		return;

	int currentPointsPerMinute = 0;
	TArray<int32> standartPointHistory = resourceSinkSubsystem->GetGlobalPointHistory(EResourceSinkTrack::RST_Default);
	if (!standartPointHistory.IsEmpty())
		currentPointsPerMinute = standartPointHistory[standartPointHistory.Num() - 1];

	if (currentPointsPerMinute < 0)
		currentPointsPerMinute = 0;

	uint32 unsignedCurrentPoints = static_cast<uint32>(currentPointsPerMinute);

	if (unsignedCurrentPoints > ReplicatedGoals.GePerMinuteResourceSinkThreshold()) {
		if (!IsResourceSinkPerMinuteCountdownStarted()) {
			countdownStartedTime = FDateTime::UtcNow();
		}
		else if (GetPerMinuteSinkGoalRemainingTime().GetTicks() <= 0) {
			ReplicatedGoals.SetResourceSinkPerMinuteCompleted();
		}
	}
	else {
		countdownStartedTime = FDateTime::MinValue();
	}
}

void AApGoalSubsystem::InitializeTotalRemainingPointHistory() {
	//if it didnt get set based on save game we will it current remaining points
	if (totalRemainingPointHistory.IsEmpty()) {
		int64 remaining = GetTotalRemainingPoints();

		totalRemainingPointHistory.SetNum(resourceSinkSubsystem->mGlobalHistorySize); //should be 10
		for (int i = 0; i < totalRemainingPointHistory.Num(); i++) {
			totalRemainingPointHistory[i] = remaining;
		}
	}
}

void AApGoalSubsystem::UpdateTotalRemainingPointHistory() {
	if (!totalRemainingPointHistory.IsEmpty())
		totalRemainingPointHistory.RemoveAt(0);
	totalRemainingPointHistory.Add(GetTotalRemainingPoints());
}

int64 AApGoalSubsystem::GetTotalRemainingPoints() const {
	int64 totalSinkPoints = resourceSinkSubsystem->GetNumTotalPoints(EResourceSinkTrack::RST_Default);
	int64 finalSinkPoints = ReplicatedGoals.GetFinalResourceSinkPoints();

	int64 remainingTotalResourcePointsToSink = finalSinkPoints - totalSinkPoints;
	if (remainingTotalResourcePointsToSink < 0)
		remainingTotalResourcePointsToSink = 0;

	return remainingTotalResourcePointsToSink;
}

bool AApGoalSubsystem::AreGoalsCompleted() {
	const bool isSpaceElevatorGoalCompleted = CheckSpaceElevatorGoal();
	const bool isResourceSinkGoalCompleted = CheckResourceSinkPointsGoal();
	const bool isResourceSinkPerMinuteGoalCompleted = CheckResourceSinkPointPerMinuteGoal();
	const bool isExplorationGoalCompleted = CheckExplorationGoal();
	const bool isFicsmasGoalCompleted = CheckFicsmasGoal();

	if (ReplicatedGoals.RequireAllGoals())
		return   (!ReplicatedGoals.IsSpaceElevatorGoalEnabled() || isSpaceElevatorGoalCompleted)
		&& (!ReplicatedGoals.IsResourceSinkGoalEnabled() || isResourceSinkGoalCompleted)
		&& (!ReplicatedGoals.IsResourceSinkPerMinuteGoalEnabled() || isResourceSinkPerMinuteGoalCompleted)
		&& (!ReplicatedGoals.IsExplorationGoalEnabled() || isExplorationGoalCompleted)
		&& (!ReplicatedGoals.IsFicsmasGoalEnabled() || isFicsmasGoalCompleted);
	else
		return   (ReplicatedGoals.IsSpaceElevatorGoalEnabled() && isSpaceElevatorGoalCompleted)
		|| (ReplicatedGoals.IsResourceSinkGoalEnabled() && isResourceSinkGoalCompleted)
		|| (ReplicatedGoals.IsResourceSinkPerMinuteGoalEnabled() && isResourceSinkPerMinuteGoalCompleted)
		|| (ReplicatedGoals.IsExplorationGoalEnabled() && isExplorationGoalCompleted)
		|| (ReplicatedGoals.IsFicsmasGoalEnabled() && isFicsmasGoalCompleted);
}

bool AApGoalSubsystem::CheckSpaceElevatorGoal() {
	if (ReplicatedGoals.GetSpaceElevatorCompleted())
		return true;

	if (phaseManager->GetCurrentGamePhase()->mGamePhase >= ReplicatedGoals.GetFinalSpaceElevatorTier())
		ReplicatedGoals.SetSpaceElevatorCompleted();

	return ReplicatedGoals.GetSpaceElevatorCompleted();
}

bool AApGoalSubsystem::CheckResourceSinkPointsGoal() {
	if (ReplicatedGoals.GetResourceSinkCompleted())
		return true;

	if (resourceSinkSubsystem->GetNumTotalPoints(EResourceSinkTrack::RST_Default) >= ReplicatedGoals.GetFinalResourceSinkPoints())
		ReplicatedGoals.SetResourceSinkCompleted();

	return ReplicatedGoals.GetResourceSinkCompleted();
}

bool AApGoalSubsystem::CheckResourceSinkPointPerMinuteGoal() const {
	return ReplicatedGoals.GetResourceSinkPerMinuteCompleted();
}

bool AApGoalSubsystem::CheckExplorationGoal() {
	if (ReplicatedGoals.GetExplorationCompleted())
		return true;

	if (schematicManager->IsSchematicPurchased(explorationGoalSchematic))
		ReplicatedGoals.SetExplorationCompleted();

	return ReplicatedGoals.GetExplorationCompleted();
}

bool AApGoalSubsystem::CheckFicsmasGoal() {
	if (ReplicatedGoals.GetFicsmasCompleted())
		return true;

	if (schematicManager->IsSchematicPurchased(finalFicsmasSchematic))
		ReplicatedGoals.SetFicsmasCompleted();

	return ReplicatedGoals.GetFicsmasCompleted();
}

FTimespan AApGoalSubsystem::GetPerMinuteSinkGoalRemainingTime() const {
	if (!IsResourceSinkPerMinuteCountdownStarted()) {
		return totalResourceSinkPerMinuteDuration;
	}

	return totalResourceSinkPerMinuteDuration - (FDateTime::UtcNow() - countdownStartedTime);
}

void AApGoalSubsystem::PreSaveGame_Implementation(int32 saveVersion, int32 gameVersion) {
	remainingSecondsForPerMinuteGoal = GetRemainingSecondsForResourceSinkPerMinuteGoal();
};

void AApGoalSubsystem::PostLoadGame_Implementation(int32 saveVersion, int32 gameVersion) {
	int totalSeconds = GetTotalSecondsForResourceSinkPerMinuteGoal();

	if (remainingSecondsForPerMinuteGoal >= totalSeconds)
		countdownStartedTime = FDateTime::MinValue();
	else
		countdownStartedTime = FDateTime(FDateTime::UtcNow().GetTicks() - FTimespan(0, 0, remainingSecondsForPerMinuteGoal).GetTicks());
}

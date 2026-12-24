#include "Characters/ShamanStatusComponent.h"
#include "Core/ShamanLog.h"
#include "GameFramework/Actor.h"

const FGameplayTag& ShamanStatusTags::Invisible()
{
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.Invisible"), false);
	return Tag;
}

const FGameplayTag& ShamanStatusTags::Shielded()
{
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.Shielded"), false);
	return Tag;
}

const FGameplayTag& ShamanStatusTags::Swarming()
{
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.Swarming"), false);
	return Tag;
}

const FGameplayTag& ShamanStatusTags::Hypnotized()
{
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.Hypnotized"), false);
	return Tag;
}

const FGameplayTag& ShamanStatusTags::OnFire()
{
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.OnFire"), false);
	return Tag;
}

const FGameplayTag& ShamanStatusTags::Bloodlusted()
{
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.Bloodlusted"), false);
	return Tag;
}

const FGameplayTag& ShamanStatusTags::Illusion()
{
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.Illusion"), false);
	return Tag;
}

const FGameplayTag& ShamanStatusTags::Protected()
{
	static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("State.Protected"), false);
	return Tag;
}

UShamanStatusComponent::UShamanStatusComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // on only while a status is active
	PrimaryComponentTick.TickInterval = 0.1f;
}

const FShamanStatus* UShamanStatusComponent::Find(const FGameplayTag& Tag) const
{
	return Statuses.FindByPredicate([&Tag](const FShamanStatus& S) { return S.Tag == Tag; });
}

bool UShamanStatusComponent::Apply(FGameplayTag Tag, float Duration, int32 SourceTribe, float Magnitude)
{
	if (!Tag.IsValid() || Duration <= 0.f) return false;
	if (FShamanStatus* S = Statuses.FindByPredicate([&Tag](const FShamanStatus& X) { return X.Tag == Tag; }))
	{
		if (Duration >= S->TimeLeft) { S->TimeLeft = Duration; S->Duration = Duration; }
		S->SourceTribe = SourceTribe;
		S->Magnitude = Magnitude;
		return true;
	}
	FShamanStatus& S = Statuses.AddDefaulted_GetRef();
	S.Tag = Tag;
	S.TimeLeft = Duration;
	S.Duration = Duration;
	S.SourceTribe = SourceTribe;
	S.Magnitude = Magnitude;
	UpdateTickEnabled();
	UE_LOG(LogShaman, Verbose, TEXT("[Status] %s: %s for %.1f s"), *GetNameSafe(GetOwner()), *Tag.ToString(), Duration);
	OnStatusChanged.Broadcast(Tag, true, NAME_None);
	return true;
}

bool UShamanStatusComponent::Remove(FGameplayTag Tag, FName Why)
{
	const int32 Index = Statuses.IndexOfByPredicate([&Tag](const FShamanStatus& S) { return S.Tag == Tag; });
	if (Index == INDEX_NONE) return false;
	Statuses.RemoveAt(Index);
	UpdateTickEnabled();
	UE_LOG(LogShaman, Verbose, TEXT("[Status] %s: %s ended (%s)"), *GetNameSafe(GetOwner()), *Tag.ToString(), *Why.ToString());
	OnStatusChanged.Broadcast(Tag, false, Why);
	return true;
}

void UShamanStatusComponent::RemoveAll(FName Why)
{
	while (Statuses.Num() > 0) Remove(Statuses.Last().Tag, Why);
}

float UShamanStatusComponent::GetTimeLeft(FGameplayTag Tag) const
{
	const FShamanStatus* S = Find(Tag);
	return S ? S->TimeLeft : 0.f;
}

float UShamanStatusComponent::GetTimeLeft01(FGameplayTag Tag) const
{
	const FShamanStatus* S = Find(Tag);
	return S && S->Duration > 0.f ? FMath::Clamp(S->TimeLeft / S->Duration, 0.f, 1.f) : 0.f;
}

float UShamanStatusComponent::GetMagnitude(FGameplayTag Tag, float Default) const
{
	const FShamanStatus* S = Find(Tag);
	return S ? S->Magnitude : Default;
}

void UShamanStatusComponent::AppendTags(FGameplayTagContainer& Out) const
{
	for (const FShamanStatus& S : Statuses) Out.AddTag(S.Tag);
}

void UShamanStatusComponent::Advance(float Seconds)
{
	if (Seconds <= 0.f) return;
	TArray<FGameplayTag> Expired;
	for (FShamanStatus& S : Statuses)
	{
		S.TimeLeft -= Seconds;
		if (S.TimeLeft <= KINDA_SMALL_NUMBER) Expired.Add(S.Tag);
	}
	for (const FGameplayTag& Tag : Expired) Remove(Tag, TEXT("Expired"));
}

void UShamanStatusComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	Advance(DeltaTime);
}

void UShamanStatusComponent::UpdateTickEnabled()
{
	SetComponentTickEnabled(Statuses.Num() > 0);
}

void UShamanStatusComponent::SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx)
{
	int32 Count = Statuses.Num();
	Ar << Count;
	if (Ar.IsSaving())
	{
		for (FShamanStatus& S : Statuses)
		{
			FName Name = S.Tag.GetTagName();
			Ar << Name << S.TimeLeft << S.Duration << S.SourceTribe << S.Magnitude;
		}
		return;
	}
	Statuses.Reset();
	for (int32 i = 0; i < Count; ++i)
	{
		FName Name;
		FShamanStatus S;
		Ar << Name << S.TimeLeft << S.Duration << S.SourceTribe << S.Magnitude;
		S.Tag = FGameplayTag::RequestGameplayTag(Name, false);
		if (S.Tag.IsValid() && S.TimeLeft > 0.f) Statuses.Add(S); // a tag removed from the ini is dropped
	}
}

void UShamanStatusComponent::PostLoadSaveState(const FShamanSaveContext& Ctx)
{
	UpdateTickEnabled();
	for (const FShamanStatus& S : Statuses) OnStatusChanged.Broadcast(S.Tag, true, TEXT("Loaded")); // looks follow
}

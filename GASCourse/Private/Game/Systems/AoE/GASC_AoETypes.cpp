#include "Game/Systems/AoE/GASC_AoETypes.h"
#include "Game/GameplayAbilitySystem/GASCourseNativeGameplayTags.h"
#include "Serialization/CustomVersion.h"
namespace
{
const FGuid AoEAuthoringVersion(0x55B34967, 0xEF18446B, 0x8CF94989, 0xADB15A02);
FCustomVersionRegistration RegisterAoEAuthoringVersion(AoEAuthoringVersion, 1, TEXT("AoEAuthoring"));
} // namespace
bool FAoESelectionFragment::Serialize(FArchive &Ar)
{
    Ar.UsingCustomVersion(AoEAuthoringVersion);
    // Old assets omitted their true default; initialize it before tagged properties restore explicit false values.
    if (Ar.IsLoading() && Ar.CustomVer(AoEAuthoringVersion) < 1)
        bIgnoreDead = true;
    return false; // Use reflected serialization after version/default handling.
}
FAoEEventsFragment::FAoEEventsFragment()
{
    // New fragments use the centralized native events. Serialized designer overrides, including
    // intentionally cleared tags, remain authoritative when an existing definition is loaded.
    TelegraphTag = Event_Gameplay_AreaOfEffect_Telegraph;
    ActivationTag = Event_Gameplay_AreaOfEffect_Activation;
    PulseTag = Event_Gameplay_AreaOfEffect_Pulse;
    EndedTag = Event_Gameplay_AreaOfEffect_Ended;
    OwnershipChangedTag = Event_Gameplay_AreaOfEffect_OwnershipChanged;
    EnterTag = Event_Gameplay_AreaOfEffect_Enter;
    ExitTag = Event_Gameplay_AreaOfEffect_Exit;
    SelectedTargetTag = Event_Gameplay_AreaOfEffect_SelectedTarget;
}

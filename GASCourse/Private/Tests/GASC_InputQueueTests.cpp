#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Game/Character/Components/InputBuffer/GASC_InputBufferComponent.h"
#include "InputAction.h"
#include "InputTriggers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGASCInputQueueInterruptTest,
    "GASCourse.Input.Queue.InterruptBufferedHold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGASCInputQueueInterruptTest::RunTest(const FString& Parameters)
{
    UGASC_InputBufferComponent* Buffer = NewObject<UGASC_InputBufferComponent>();
    UInputAction* Hold = NewObject<UInputAction>();
    UInputAction* Evade = NewObject<UInputAction>();
    UInputAction* Defense = NewObject<UInputAction>();
    const FGameplayTag WeaponCategory = FGameplayTag::RequestGameplayTag(TEXT("InputBuffer.Category.Weapon"));
    const FGameplayTag HoldTag = FGameplayTag::RequestGameplayTag(TEXT("Input.StateTree.PrimaryWeapon.HeavyAttack.Hold.Triggered"));
    const FGameplayTag ReleaseTag = FGameplayTag::RequestGameplayTag(TEXT("Input.StateTree.PrimaryWeapon.HeavyAttack.Hold.Completed"));
    const FGameplayTag EvadeTag = FGameplayTag::RequestGameplayTag(TEXT("Input.StateTree.Evade.Triggered"));
    const FGameplayTag DefenseTag = FGameplayTag::RequestGameplayTag(TEXT("Input.StateTree.Defensive.Pressed.Triggered"));
    Buffer->BufferedInputActionsByCategory.FindOrAdd(WeaponCategory).Actions.Add(Hold);
    Buffer->BufferedInputActionsByCategory.FindOrAdd(EvadeTag).Actions.Add(Evade);
    Buffer->BufferedInputActionsByCategory.FindOrAdd(DefenseTag).Actions.Add(Defense);
    Buffer->OpenInputBuffer_ForCategory(WeaponCategory);
    auto Queue = [Buffer](UInputAction* Action, FGameplayTag Tag, ETriggerEvent Trigger = ETriggerEvent::Triggered)
    {
        return Buffer->QueueStateTreeEventOncePerActionPerFrame(Action, Tag, Trigger, FInputActionValue(true));
    };
    TestTrue(TEXT("Accept held weapon"), Queue(Hold, HoldTag));
    TestTrue(TEXT("Accept evade in same frame"), Queue(Evade, EvadeTag));
    TestTrue(TEXT("Accept defense in same frame"), Queue(Defense, DefenseTag));
    FGameplayTag Tag;
    FGASC_STInputEventPayload Payload;
    TestTrue(TEXT("Skip buffered weapon to dispatch evade"), Buffer->ConsumeQueuedStateTreeEvent(Tag, Payload));
    TestEqual(TEXT("Evade preserved"), Tag, EvadeTag);
    TestTrue(TEXT("Dispatch defense without flushing weapon"), Buffer->ConsumeQueuedStateTreeEvent(Tag, Payload));
    TestEqual(TEXT("Defense preserved"), Tag, DefenseTag);
    TestFalse(TEXT("Buffered weapon remains gated"), Buffer->ConsumeQueuedStateTreeEvent(Tag, Payload));
    TestFalse(TEXT("Consumption preserves same-frame dedup"), Queue(Hold, HoldTag));
    TestTrue(TEXT("Accept release in same frame as held trigger"), Queue(Hold, ReleaseTag, ETriggerEvent::Completed));
    Buffer->CloseInputBuffer_ForCategory(WeaponCategory);
    TestTrue(TEXT("Dispatch weapon after category closes"), Buffer->ConsumeQueuedStateTreeEvent(Tag, Payload));
    TestEqual(TEXT("Release supersedes stale held sample"), Tag, ReleaseTag);
    TestFalse(TEXT("Queue drained"), Buffer->HasPendingInputBufferEvent());
    Buffer->ResetStateTreeEventQueue();
    TestTrue(TEXT("Explicit reset allows a new sample"), Queue(Hold, HoldTag));
    Buffer->FlushInputBuffer(true);
    TestFalse(TEXT("Explicit flush clears all pending events"), Buffer->HasPendingInputBufferEvent());
    Buffer->BlockInputCategoryFromBuffer(WeaponCategory);
    TestFalse(TEXT("Blocked weapon trigger is still rejected"), Queue(Hold, HoldTag));
    TestTrue(TEXT("Independent evade category is accepted"), Queue(Evade, EvadeTag));
    TestTrue(TEXT("Independent evade category can dispatch"), Buffer->ConsumeQueuedStateTreeEvent(Tag, Payload));
    TestEqual(TEXT("Blocked weapon does not gate evade"), Tag, EvadeTag);
    return true;
}
#endif

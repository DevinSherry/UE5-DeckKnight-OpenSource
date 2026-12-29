#pragma once
#include "GameplayEffect.h"
#include "Game/GameplayAbilitySystem/GameplayEffect/GASC_GameplayEffectContextTypes.h"

namespace GASC_ResourcePipeline
{
/** Pipeline specs are constructed using the project's FGASCourseGameplayEffectContext allocator. */
inline void CopyHitToResourceSpec(FGameplayEffectSpec& Spec, const FHitResult& Hit)
{
    // Overlaps intentionally have bBlockingHit=false, but still identify an actor/component.
    if (!Hit.bBlockingHit && !Hit.GetActor() && !Hit.GetComponent()) return;
    if (!Spec.GetEffectContext().IsValid()) return;
    FGameplayEffectContextHandle PrivateContext = Spec.GetEffectContext().Duplicate();
    // Reset the duplicate's hit pointer before copying. Never mutate the shared source context
    // or retain a previous recipient's hit when the spec/context is reused.
    PrivateContext.AddHitResult(Hit, true);
    auto* ResourceContext = static_cast<FGASCourseGameplayEffectContext*>(PrivateContext.Get());
    ResourceContext->ResourceModLogEntry.HitResult = Hit;
    Spec.SetContext(PrivateContext);
}
}

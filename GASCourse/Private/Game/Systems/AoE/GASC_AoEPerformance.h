#pragma once
#include "Game/Systems/AoE/GASC_AoERuntime.h"
#include "HAL/PlatformTime.h"

/** Game-thread CPU attribution. Pause parents while nested work runs, even across instances/worlds.
 * Debug drawing and ImGui are deliberately never enclosed by these scopes. */
class FAoECPUScope
{
#if !UE_BUILD_SHIPPING
    inline static thread_local FAoECPUScope *CurrentScope = nullptr;
    FAoECPUScope *Parent = nullptr;
    UGASC_AoESubsystem *Subsystem = nullptr;
    FString Preset;
    EAoECPUStage Stage;
    double ResumedAt = 0, ExclusiveSeconds = 0;
#endif
  public:
    FAoECPUScope(UGASC_AoESubsystem *InSubsystem, FString InPreset, EAoECPUStage InStage)
#if !UE_BUILD_SHIPPING
        : Parent(CurrentScope), Subsystem(InSubsystem), Preset(MoveTemp(InPreset)), Stage(InStage)
#endif
    {
#if !UE_BUILD_SHIPPING
        ResumedAt = FPlatformTime::Seconds();
        if (Parent)
            Parent->ExclusiveSeconds += ResumedAt - Parent->ResumedAt;
        CurrentScope = this;
#endif
    }
    FAoECPUScope(UGASC_AoEInstance *Instance, EAoECPUStage InStage)
        : FAoECPUScope(Instance->GetTypedOuter<UGASC_AoESubsystem>(), Instance->GetPerformancePreset(), InStage)
    {
    }
    ~FAoECPUScope()
    {
#if !UE_BUILD_SHIPPING
        ExclusiveSeconds += FPlatformTime::Seconds() - ResumedAt;
        if (Subsystem)
            Subsystem->AccumulateCPU(Preset, Stage, ExclusiveSeconds * 1000.0);
        CurrentScope = Parent;
        // Exclude the profiler's bookkeeping from the parent measurement as well.
        if (Parent)
            Parent->ResumedAt = FPlatformTime::Seconds();
#endif
    }
    FAoECPUScope(const FAoECPUScope &) = delete;
};

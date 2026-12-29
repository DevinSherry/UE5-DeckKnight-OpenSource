using UnrealBuildTool;

// Opt-in profiling executable. Keep diagnostic instrumentation out of the release target.
public class GASCourseInsightsTarget : GASCourseTarget
{
    public GASCourseInsightsTarget(TargetInfo Target) : base(Target)
    {
        bEnableTrace = true;
        bAllowProfileGPUInShipping = true;
        bUsePDBFiles = true;

        // Full Insights tracing is deliberately opt-in for Shipping in this engine version.
        GlobalDefinitions.Add("UE_TRACE_FULL_SHIPPING_ENABLED_UNSUPPORTED=1");
        GlobalDefinitions.Add("CPUPROFILERTRACE_ENABLED=1");
        GlobalDefinitions.Add("MISCTRACE_ENABLED=1");
        GlobalDefinitions.Add("COUNTERSTRACE_ENABLED=1");
        GlobalDefinitions.Add("UE_TRACE_GPU_PROFILER_ENABLED=1");
        GlobalDefinitions.Add("HAS_GPU_STATS=1");
        GlobalDefinitions.Add("ENABLE_STATNAMEDEVENTS=1");
        GlobalDefinitions.Add("ENABLE_STATNAMEDEVENTS_UOBJECT=1");
    }
}

#include "GASC_AuditTimeDilationCommandlet.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "K2Node_CallFunction.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Game/Systems/Subsystems/TimeDilation/GASC_TimeDilation_Subsystem.h"

UGASC_AuditTimeDilationCommandlet::UGASC_AuditTimeDilationCommandlet()
{
    IsClient = false;
    IsServer = false;
    IsEditor = true;
    LogToConsole = true;
}

int32 UGASC_AuditTimeDilationCommandlet::Main(const FString& Params)
{
    FString Input, Output;
    if (!FParse::Value(*Params, TEXT("Input="), Input) || !FParse::Value(*Params, TEXT("Output="), Output)) { return 1; }
    TArray<FString> Packages;
    if (!FFileHelper::LoadFileToStringArray(Packages, *Input)) { return 1; }
    const TSet<FName> LegacyNames = {
        TEXT("AddGlobalHitStopWithData"), TEXT("AddLocalHitStopWithData"), TEXT("AddGlobalHitStopWithCurve"),
        TEXT("AddLocalHitStopWithCurve"), TEXT("AddGlobalHitStop"), TEXT("AddLocalHitStop"),
        TEXT("StopAllTimeDilationRequests"), TEXT("StopAllLocalTimeDilationRequests"), TEXT("StopAllGlobalTimeDilationRequests")};
    FString Report = TEXT("# Legacy Blueprint graph audit\n\nRead-only inspection of saved graph nodes. No packages were saved.\n\n");
    int32 Failed = 0;
    for (const FString& PackageName : Packages)
    {
        if (PackageName.IsEmpty()) { continue; }
        const FString ObjectPath = PackageName + TEXT(".") + FPaths::GetBaseFilename(PackageName);
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *ObjectPath, nullptr, LOAD_DisableCompileOnLoad);
        Report += TEXT("## ") + PackageName + TEXT("\n\n");
        if (!Blueprint) { Report += TEXT("LOAD FAILED; graph not verified.\n\n"); ++Failed; continue; }
        TArray<UEdGraph*> Graphs;
        Blueprint->GetAllGraphs(Graphs);
        int32 Matches = 0;
        for (UEdGraph* Graph : Graphs)
        {
            for (UEdGraphNode* Node : Graph->Nodes)
            {
                auto* Call = Cast<UK2Node_CallFunction>(Node);
                if (!Call || !LegacyNames.Contains(Call->GetFunctionName())) { continue; }
                Report += FString::Printf(TEXT("- Graph `%s`, function `%s`, node `%s`.\n"),
                    *Graph->GetName(), *Call->GetFunctionName().ToString(), *Call->NodeGuid.ToString());
                for (UEdGraphPin* Pin : Call->Pins)
                {
                    if (Pin && Pin->Direction == EGPD_Input && Pin->PinType.PinCategory != TEXT("exec") && Pin->PinName != TEXT("self"))
                    {
                        Report += FString::Printf(TEXT("  - `%s`: default `%s%s`; %d connection(s).\n"), *Pin->PinName.ToString(),
                            *Pin->DefaultValue, Pin->DefaultObject ? *Pin->DefaultObject->GetPathName() : TEXT(""), Pin->LinkedTo.Num());
                    }
                }
                if (const UEdGraphPin* Exec = Call->FindPin(TEXT("execute")))
                {
                    Report += FString::Printf(TEXT("  - Execution input: %d connection(s).\n"), Exec->LinkedTo.Num());
                }
                ++Matches;
            }
        }
        Report += FString::Printf(TEXT("\nVerified legacy call nodes: %d.\n\n"), Matches);
    }
    if (!FFileHelper::SaveStringToFile(Report, *Output)) { return 1; }
    return Failed > 0 ? 1 : 0;
}

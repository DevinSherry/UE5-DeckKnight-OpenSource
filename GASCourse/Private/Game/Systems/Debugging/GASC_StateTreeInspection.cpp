#include "Game/Systems/Debugging/GASC_StateTreeDebug.h"
#include "Game/DeveloperSettings/GASC_StateTreeDebuggerSettings.h"
#include "Internationalization/Regex.h"
#if !UE_BUILD_SHIPPING && WITH_STATETREE_TRACE_DEBUGGER
TArray<TPair<FString,FString>> FGASC_StateTreeDebug::ParseInspectionValues(const FString& Values)
{
    TArray<TPair<FString,FString>> Properties;
    TFunction<void(FString,const FString&,int32)> Parse;
    Parse=[&](FString Input,const FString& Prefix,int32 Level)
    {
        Input.TrimStartAndEndInline();
        // Property bags export as /Engine/Transient.PropertyBag_GUID(Field=Value,...).
        int32 Opening=INDEX_NONE;
        if (Input.FindChar(TCHAR('('),Opening) && Input.EndsWith(TEXT(")")))
        {
            const FString Type=Input.Left(Opening);
            if (Opening==0 || (Type.StartsWith(TEXT("/")) && !Type.Contains(TEXT("\"")) && !Type.Contains(TEXT("'")))) Input=Input.Mid(Opening+1,Input.Len()-Opening-2);
        }
        int32 Start=0,Depth=0,Equals=INDEX_NONE; bool Quoted=false,Escaped=false;
        for (int32 I=0; I<=Input.Len(); ++I)
        {
            const TCHAR C=I<Input.Len()?Input[I]:TCHAR(',');
            if (Quoted) { if (Escaped) Escaped=false; else if (C==TCHAR('\\')) Escaped=true; else if (C==TCHAR('"')) Quoted=false; }
            else if (C==TCHAR('"')) Quoted=true;
            else if (C==TCHAR('(') || C==TCHAR('[') || C==TCHAR('{')) ++Depth;
            else if (C==TCHAR(')') || C==TCHAR(']') || C==TCHAR('}')) --Depth;
            else if (C==TCHAR('=') && Depth==0 && Equals==INDEX_NONE) Equals=I;
            if (I==Input.Len() || (!Quoted && Depth==0 && (C==TCHAR(',') || C==TCHAR('\n'))))
            {
                FString Part=Input.Mid(Start,I-Start).TrimStartAndEnd();
                if (!Part.IsEmpty())
                {
                    const FString Name=Equals==INDEX_NONE?TEXT("Value"):Input.Mid(Start,Equals-Start).TrimStartAndEnd();
                    const FString Path=Prefix.IsEmpty()?Name:Equals==INDEX_NONE?Prefix:Prefix+TEXT(".")+Name;
                    const FString Value=Equals==INDEX_NONE?Part:Input.Mid(Equals+1,I-Equals-1).TrimStartAndEnd();
                    int32 Nested=INDEX_NONE;
                    const bool Structured=Value.FindChar(TCHAR('('),Nested) && Value.EndsWith(TEXT(")")) && Value.Contains(TEXT("="))
                        && (Nested==0 || (Value.StartsWith(TEXT("/Engine/Transient."))));
                    if (Level<16 && Structured) Parse(Value,Path,Level+1);
                    else Properties.Emplace(Path,Value);
                }
                Start=I+1; Equals=INDEX_NONE;
            }
        }
    };
    Parse(Values,TEXT(""),0); return Properties;
}

FString FGASC_StateTreeDebug::FormatInspectionValue(const FString& Value)
{
    const int32 Places=FMath::Clamp(GetDefault<UGASC_StateTreeDebuggerSettings>()->FloatDecimalPlaces,0,8);
    static const FRegexPattern Pattern(TEXT("(?<![A-Za-z0-9_/\\.])[-+]?(?:[0-9]+\\.[0-9]*|\\.[0-9]+)(?:[eE][-+]?[0-9]+)?[fF]?(?![A-Za-z0-9_/\\.])"));
    FRegexMatcher Matcher(Pattern,Value); FString Result; int32 Start=0;
    while (Matcher.FindNext())
    {
        const FString Token=Matcher.GetCaptureGroup(0); double Number=FCString::Atod(*Token);
        Result+=Value.Mid(Start,Matcher.GetMatchBeginning()-Start);
        if (FMath::IsFinite(Number))
        {
            if (FMath::Abs(Number)<.5*FMath::Pow(10.,-Places)) Number=0.;
            Result+=FString::Printf(TEXT("%.*f"),Places,Number);
            if (Token.EndsWith(TEXT("f"),ESearchCase::IgnoreCase)) Result+=Token.Right(1);
        }
        else Result+=Token;
        Start=Matcher.GetMatchEnding();
    }
    return Result+Value.Mid(Start);
}

TArray<FGASC_STBindingInspection> FGASC_StateTreeDebug::InspectBindings(const FString& AssetPath,uint64 Instance,int32 Node,int32 Through) const
{
    TArray<FGASC_STBindingInspection> Result;
    const auto* Asset=Assets.Find(AssetPath); const auto* Definition=Asset?Asset->Nodes.Find(Node):nullptr;
    if (!Definition) return Result;
    const int32 Snapshot=FindNode(Through,AssetPath,Node,Instance);
    const bool Current=Rows.IsValidIndex(Through) && Rows.IsValidIndex(Snapshot) && Rows[Snapshot].Frame==Rows[Through].Frame;
    const auto Values=ParseInspectionValues(Current?Rows[Snapshot].Data:FString());
    const int32 Parameters=FindParameters(Through,AssetPath,Instance);
    const auto Globals=ParseInspectionValues(Rows.IsValidIndex(Parameters)?Rows[Parameters].Data:FString());
    auto Key=[](FString Text)
    {
        const int32 Type=Text.Find(TEXT(" (")); if (Type!=INDEX_NONE) Text=Text.Left(Type);
        FString Normalized; for (TCHAR C:Text) if (FChar::IsAlnum(C)) Normalized.AppendChar(FChar::ToLower(C));
        return Normalized;
    };
    TArray<FString> Lines; Definition->Bindings.ParseIntoArrayLines(Lines,true);
    for (FString Line:Lines)
    {
        const bool Global=Line.Contains(TEXT("Source=GlobalParameterData"));
        const int32 Metadata=Line.Find(TEXT(" | ")); if (Metadata!=INDEX_NONE) Line=Line.Mid(Metadata+3);
        int32 Arrow=Line.Find(TEXT(" -> ")); if (Arrow==INDEX_NONE) continue;
        FGASC_STBindingInspection Binding; Binding.Source=Line.Left(Arrow).TrimStartAndEnd(); Binding.Target=Line.Mid(Arrow+4).TrimStartAndEnd();
        const FString TargetKey=Key(Binding.Target),SourceKey=Key(Binding.Source);
        for (const auto& V:Values) if (Key(V.Key)==TargetKey) { Binding.Value=V.Value; Binding.bCaptured=true; break; }
        if (!Binding.bCaptured && Global) for (const auto& V:Globals) if (Key(V.Key)==SourceKey) { Binding.Value=V.Value; Binding.bCaptured=true; break; }
        if (!Binding.bCaptured) Binding.Value=TEXT("Not captured at inspected frame");
        Result.Add(MoveTemp(Binding));
    }
    return Result;
}
#endif

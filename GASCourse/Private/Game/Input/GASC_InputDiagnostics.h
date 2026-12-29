#pragma once

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace GASCInputDiagnostics
{
    inline bool IsEnabled()
    {
        static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("DeckInputTrace"));
        return bEnabled;
    }
}

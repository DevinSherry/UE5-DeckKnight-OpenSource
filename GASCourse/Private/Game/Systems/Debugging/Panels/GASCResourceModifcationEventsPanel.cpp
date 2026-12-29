#include "Game/Systems/Debugging/Panels/GASCResourceModifcationEventsPanel.h"
#if !UE_BUILD_SHIPPING
// Fill out your copyright notice in the Description page of Project Settings.



#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "imgui.h"
#include "Game/Systems/Damage/Debug/ResourcePipelineDebugSubsystem.h"
#include "Game/Systems/Damage/Statics/GASC_ResourcePipelineStatics.h"
#include "GameFramework/Pawn.h"
#include "UObject/UnrealType.h"

TWeakObjectPtr<APawn> FGASCResourceModifcationEventsPanel::SelectedPawn = nullptr;

TMap<uint32, bool> FGASCResourceModifcationEventsPanel::DrawHitResultStates;
TMap<uint32, ImVec4> FGASCResourceModifcationEventsPanel::DrawHitResultColors;
TMap<uint32, uint32> FGASCResourceModifcationEventsPanel::DrawHitResultRadii;
bool FGASCResourceModifcationEventsPanel::bFilterOutSimulated = false;
int FGASCResourceModifcationEventsPanel::DamageModContextFilter = 0;
int FGASCResourceModifcationEventsPanel::DamageModEventType = 0;
int FGASCResourceModifcationEventsPanel::DamageType = 0;

bool FGASCResourceModifcationEventsPanel::bImmuneDamageAll = false;
bool FGASCResourceModifcationEventsPanel::bImmuneDamageFire = false;
FString FGASCResourceModifcationEventsPanel::SelectedAttributeFilter = TEXT("All");

FGASCResourceModifcationEventsPanel::FGASCResourceModifcationEventsPanel()
{
	AbilitySystemSettings = GetDefault<UGASC_AbilitySystemSettings>();
}

FGASCResourceModifcationEventsPanel::~FGASCResourceModifcationEventsPanel()
{
	DrawHitResultStates.Empty();
	DrawHitResultColors.Empty();
}

void FGASCResourceModifcationEventsPanel::DrawDebugPanel(bool& bOpen)
{
    if (!bOpen)
        return;

    if (!ImGui::Begin("Damage Pipeline Damage Events", &bOpen))
    {
        ImGui::End();
        return;
    }

    // ==================== OPTIONS TABLE ====================
    FString OptionsTableId = TEXT("Options##Table");
    auto OptionsTableIdANSI = StringCast<ANSICHAR>(*OptionsTableId);

    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4.0f, 8.0f));
    if (ImGui::BeginTable(OptionsTableIdANSI.Get(), 5,
        ImGuiTableFlags_SizingFixedFit |
        ImGuiTableFlags_Resizable |
        ImGuiTableFlags_BordersV |
        ImGuiTableFlags_Reorderable |
        ImGuiTableFlags_Hideable |
        ImGuiTableFlags_SizingStretchSame |
        ImGuiTableColumnFlags_WidthStretch |
        ImGuiTableFlags_BordersH))
    {
        ImGui::TableSetupColumn("Pawn Selection");
        ImGui::TableSetupColumn("Resource Modification Type");
        ImGui::TableSetupColumn("Event Type");
        ImGui::TableSetupColumn("Filters");
    	ImGui::TableSetupColumn("Damage Immunities");
        ImGui::TableHeadersRow();

        // -------- Pawn Selection --------
        ImGui::TableNextColumn();
        if (ImGui::BeginCombo("Pawn Selection", SelectedPawn.IsValid() ? TCHAR_TO_ANSI(*SelectedPawn->GetName()) : "None"))
        {
            for (TWeakObjectPtr<APawn> It : CachedPawns)
            {
                APawn* Pawn = It.Get();
                if (!IsValid(Pawn)) continue;

                bool bIsSelected = (Pawn == SelectedPawn.Get());
                FString PawnName = Pawn->GetName();

                if (ImGui::Selectable(TCHAR_TO_ANSI(*PawnName), bIsSelected))
                {
                    SelectedPawn = Pawn;
                    if (bIsSelected) ImGui::SetItemDefaultFocus();
                    DrawHitResultStates.Empty();
                    DrawHitResultColors.Empty();
                }
            }
            ImGui::EndCombo();
        }

        // -------- Pipeline Type --------
        ImGui::TableNextColumn();
    	
    	if (SelectedPawn.IsValid())
    	{
    		if (UResourcePipelineDebugSubsystem* AttrDbg = SelectedPawn->GetWorld()->GetSubsystem<UResourcePipelineDebugSubsystem>())
    		{
    			TArray<FResourceLogEntry> PawnEntries = AttrDbg->GetResourceLogEntriesForActorID(SelectedPawn->GetUniqueID());
    			TArray<FString> AttributeNames;
    			TArray<FGameplayAttribute> GameplayAttributes;
    			AttributeNames.Add(TEXT("All"));
    			if (UAbilitySystemComponent* OwningASC =  UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(SelectedPawn.Get()))
    			{
    				OwningASC->GetAllAttributes(GameplayAttributes);
    			}
    			for (const FGameplayAttribute& GameplayAttribute : GameplayAttributes)
    			{
    				AttributeNames.AddUnique(GameplayAttribute.GetName());
    			}
    			
    			if (!AttributeNames.Contains(SelectedAttributeFilter))
    			{
    				SelectedAttributeFilter = TEXT("All");
    			}
    			if (ImGui::BeginCombo("Attribute Filter", TCHAR_TO_ANSI(*SelectedAttributeFilter)))
    			{
    				for (const FString& AttrName : AttributeNames)
    				{
    					const bool bAttrSelected = (AttrName == SelectedAttributeFilter);
    					if (ImGui::Selectable(TCHAR_TO_ANSI(*AttrName), bAttrSelected))
    					{
    						SelectedAttributeFilter = AttrName;
    					}
    					if (bAttrSelected) ImGui::SetItemDefaultFocus();
    				}
    				ImGui::EndCombo();
    			}
    		}
    	}

        ImGui::TableNextColumn();
        ImGui::Combo("Event Type Filter", &DamageModEventType, "All\0EventReceived\0EventApplied");

        ImGui::TableNextColumn();

    	ImGui::Combo("Damage Type Filter", &DamageType, "All\0Healing\0Physical\0Fire");
    	ImGui::Combo("Damage Context Filter", &DamageModContextFilter, "All\0CriticalOnly\0DamageOverTimeOnly\0ResistedDamageOnly\0LifeStealOnly");
        ImGui::Checkbox("Filter Simulated Resource Modification", &bFilterOutSimulated);
    	
    	ImGui::TableNextColumn();
    	if (SelectedPawn.IsValid())
    	{
    		if (ImGui::BeginCombo("Damage Immunity", "Select Damage Immunities"))
    		{
    			if (UAbilitySystemComponent* AbilitySystemComponent = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(SelectedPawn.Get()))
    			{
    				if (!AbilitySystemSettings)
    				{
    					AbilitySystemSettings = GetDefault<UGASC_AbilitySystemSettings>();
    				}
    				if (ImGui::Checkbox("All Damage Immunities", &bImmuneDamageAll))
    				{
    					if (bImmuneDamageAll)
    					{
    						FGameplayEffectContextHandle ContextHandle;
    						ContextHandle.AddInstigator(SelectedPawn.Get(), SelectedPawn.Get());
    						FGameplayEffectSpecHandle SpecHandle = AbilitySystemComponent->MakeOutgoingSpec(AbilitySystemSettings->AllDamageImmunityEffect, 1.0f, ContextHandle);
    						AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
    					}
    					else
    					{
    						AbilitySystemComponent->RemoveActiveGameplayEffectBySourceEffect(AbilitySystemSettings->AllDamageImmunityEffect, AbilitySystemComponent);
    					}
    				}
    				if (ImGui::Checkbox("Fire Damage Immunity", &bImmuneDamageFire))
    				{
    					if (bImmuneDamageFire)
    					{
    						FGameplayEffectContextHandle ContextHandle;
    						ContextHandle.AddInstigator(SelectedPawn.Get(), SelectedPawn.Get());
    						FGameplayEffectSpecHandle SpecHandle = AbilitySystemComponent->MakeOutgoingSpec(AbilitySystemSettings->FireDamageImmunityEffect, 1.0f, ContextHandle);
    						AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
    					}
    					else
    					{
    						AbilitySystemComponent->RemoveActiveGameplayEffectBySourceEffect(AbilitySystemSettings->FireDamageImmunityEffect, AbilitySystemComponent);
    					}
    				}
    			}
    			
    			ImGui::EndCombo();
    		}
    	}
    	
        ImGui::EndTable();
    }
	
    ImGui::PopStyleVar(); // <-- BALANCED POP for OPTIONS TABLE
	
    if (!SelectedPawn.IsValid())
    {
        ImGui::End();
        return;
    }

    UResourcePipelineDebugSubsystem* DebugSys = SelectedPawn->GetWorld()->GetSubsystem<UResourcePipelineDebugSubsystem>();
    if (!DebugSys)
    {
        ImGui::End();
        return;
    }

    // ================= MAIN DAMAGE TABLE ====================
    FString TableId = FString::Printf(TEXT("%s##Table"), *SelectedPawn->GetName());
    auto TableIdANSI = StringCast<ANSICHAR>(*TableId);

    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4.0f, 8.0f));

    if (ImGui::BeginTable(TableIdANSI.Get(), 6,
        ImGuiTableFlags_SizingFixedFit |
        ImGuiTableFlags_Resizable |
        ImGuiTableFlags_BordersV |
        ImGuiTableFlags_Reorderable |
        ImGuiTableFlags_Hideable |
        ImGuiTableFlags_SizingStretchSame |
        ImGuiTableColumnFlags_WidthStretch |
        ImGuiTableFlags_BordersH))
    {
        ImGui::TableSetupColumn("Instigator Info");
        ImGui::TableSetupColumn("Target Info");
        ImGui::TableSetupColumn("Context Data");
        ImGui::TableSetupColumn("Modification Values");
        ImGui::TableSetupColumn("Hit Result");
        ImGui::TableSetupColumn("Simulate Resource Modification");
        ImGui::TableHeadersRow();

        ImVec4 green(0, 1, 0, 1);
        ImVec4 red(1, 0, 0, 1);
        ImVec4 white(1, 1, 1, 1);
        ImVec4 tagColor(0, 1, 1, 1);
        ImVec4 attributeColor(1, 1, 0, 1);

        TArray<FResourceLogEntry> DamageEntries = DebugSys->GetResourceLogEntriesForActorID(SelectedPawn->GetUniqueID());

        for (FResourceLogEntry& Entry : DamageEntries)
        {
            AActor* Inst = DebugSys->GetActorFromID(Entry.ResourceInstigatorID);
            AActor* Target = DebugSys->GetActorFromID(Entry.ResourceTargetID);
            
            if (DamageModEventType == 1 && SelectedPawn != Target) continue;
            if (DamageModEventType == 2 && SelectedPawn != Inst) continue;
            // Unified attribute filter (any resource attribute).
            if (SelectedAttributeFilter != TEXT("All") && Entry.AffectedAttribute.GetName() != SelectedAttributeFilter) continue;
            if (Entry.HitContextTagsContainer.HasTagExact(Data_DebugSimulated) && bFilterOutSimulated) continue;
        	if (Entry.HitContextTagsContainer.HasTagExact(DamageType_Physical) && !(DamageType == 0 || DamageType == 2)) continue;
        	if (Entry.HitContextTagsContainer.HasTagExact(DamageType_Healing) && !(DamageType==0 || DamageType==1)) continue;
        	if (Entry.HitContextTagsContainer.HasTagExact(DamageType_Elemental_Fire) && !(DamageType==0 || DamageType==3)) continue;
        	switch (DamageModContextFilter)
        	{
        		case 0:
        			break;
        		case 1:
        			if (!Entry.bIsCriticalHit) continue;
        			break;
        		case 2:
        			if (!Entry.bIsOverTimeEffect) continue;
        			break;
        		case 3:
        			if (!Entry.bDamageResisted) continue;
        			break;
        		case 4:
        			//if (!Entry.bLifeSteal && !Entry.bIsDamageEffect) continue;
        			break;
        	default:
        		break;
        	}

            FString Cat = Entry.bIsDamageEffect ? "Damage" : "Healing";

            // ================= COLUMN 0: Instigator Info =================
            ImGui::TableNextColumn();
            float colEnd = ImGui::GetCursorPosX() + ImGui::GetColumnWidth();
            ImGui::PushTextWrapPos(colEnd);

            ImGui::Text("%s: Instigator: %s", TCHAR_TO_ANSI(*Cat), TCHAR_TO_ANSI(*Entry.HitInstigatorName));
            ImGui::Text("Instigator Gameplay Tags:");

            if (Entry.HitInstigatorTagsContainer.IsEmpty())
            {
                ImGui::TextColored(tagColor, "%s Instigator Has No Tags.", TCHAR_TO_ANSI(*Cat));
            }
            else
            {
                FString Tags;
                for (const auto& Tag : Entry.HitInstigatorTagsContainer)
                    Tags += Tag.ToString() + "\n";

                ImGui::TextColored(tagColor, "%s", TCHAR_TO_ANSI(*Tags));
            }
            ImGui::PopTextWrapPos();

            // ================= COLUMN 1: Target Info =================
            ImGui::TableNextColumn();
            colEnd = ImGui::GetCursorPosX() + ImGui::GetColumnWidth();
            ImGui::PushTextWrapPos(colEnd);

            ImGui::Text("%s: Target: %s", TCHAR_TO_ANSI(*Cat), TCHAR_TO_ANSI(*Entry.HitTargetName));
            ImGui::Text("Target Gameplay Tags:");

            if (Entry.HitTargetTagsContainer.IsEmpty())
            {
                ImGui::TextColored(tagColor, "No Tags");
            }
            else
            {
                FString Tags;
                for (const auto& Tag : Entry.HitTargetTagsContainer)
                    Tags += Tag.ToString() + "\n";

                ImGui::TextColored(tagColor, "%s", TCHAR_TO_ANSI(*Tags));
            }
            ImGui::PopTextWrapPos();

            // ================= COLUMN 2: Context Tags =================
            ImGui::TableNextColumn();
            colEnd = ImGui::GetCursorPosX() + ImGui::GetColumnWidth();
            ImGui::PushTextWrapPos(colEnd);

            ImGui::Text("Affected Attribute: %s", TCHAR_TO_ANSI(*Entry.AffectedAttribute.GetName()));
            ImGui::Text("%s: Context Tags:", TCHAR_TO_ANSI(*Cat));

            if (Entry.HitContextTagsContainer.IsEmpty())
            {
                ImGui::TextColored(tagColor, "No Tags");
            }
            else
            {
                FString Tags;
                for (const auto& Tag : Entry.HitContextTagsContainer)
                    Tags += Tag.ToString() + "\n";

                ImGui::TextColored(tagColor, "%s", TCHAR_TO_ANSI(*Tags));
            }

            // Crit & OT flags
            ImGui::BeginDisabled();
            bool dummyCrit = Entry.bIsCriticalHit;
            bool dummyOT = Entry.bIsOverTimeEffect;
        	bool dummyResisted = Entry.bDamageResisted;
        	bool dummyLifeSteal = Entry.bLifeSteal;
        	ImGui::PushID(Entry.ResourceID);
            ImGui::Checkbox("Critical", &dummyCrit);
            ImGui::Checkbox("Over Time", &dummyOT);
        	ImGui::Checkbox("Resisted", &dummyResisted);
        	ImGui::Checkbox("Life Steal", &dummyLifeSteal);
        	ImGui::PopID();
            ImGui::EndDisabled();

            ImGui::PopTextWrapPos();

            // ================= COLUMN 3: Modification =================
            ImGui::TableNextColumn();
            colEnd = ImGui::GetCursorPosX() + ImGui::GetColumnWidth();
            ImGui::PushTextWrapPos(colEnd);

            ImVec4 modColorV = Entry.bIsDamageEffect ? red : green;
            ImGui::TextColored(modColorV, "Base: %.3f", Entry.BaseResourceValue);
            ImGui::TextColored(modColorV, "Modified: %.3f", Entry.ModifiedResourceValue);
            ImGui::TextColored(modColorV, "Final: %.3f", Entry.FinalResourceValue);

            FString AttrText;
            TArray<FString> AttrNames;
            Entry.Attributes.GetKeys(AttrNames);
            for (const FString& N : AttrNames)
                AttrText += FString::Printf(TEXT("%s: %f\n"), *N, Entry.Attributes.FindChecked(N));

            ImGui::TextColored(attributeColor, "%s", TCHAR_TO_ANSI(*AttrText));

            ImGui::PopTextWrapPos();

            // ================= COLUMN 4: Hit Result =================
            ImGui::TableNextColumn();
            colEnd = ImGui::GetCursorPosX() + ImGui::GetColumnWidth();
            ImGui::PushTextWrapPos(colEnd);

            FString Tooltip;
            const bool bHasHitResult = UGASC_ResourcePipelineStatics::HasHitResultData(Entry.HitResult);
            if (bHasHitResult)
            {
                UScriptStruct* HRStruct = FHitResult::StaticStruct();
                for (TFieldIterator<FProperty> It(HRStruct); It; ++It)
                {
                    FProperty* Prop = *It;
                    FString Name = Prop->GetName();
                    const void* ValPtr = Prop->ContainerPtrToValuePtr<void>(&Entry.HitResult);

                    FString Export;
                    Prop->ExportTextItem_Direct(Export, ValPtr, nullptr, nullptr, PPF_None);
                    Tooltip += Name + TEXT(": ") + Export + TEXT("\n");
                }
            }
            else
            {
                Tooltip = "No Hit Result";
            }

            FString HRScrollID = FString::Printf(TEXT("HitResultData##%i"), Entry.ResourceID);
            auto HRScrollAnsi = StringCast<ANSICHAR>(*HRScrollID);

            ImGui::BeginChild(HRScrollAnsi.Get(),
                ImVec2(ImGui::GetColumnWidth(), 200),
                true,
                ImGuiWindowFlags_HorizontalScrollbar);

            ImGui::TextColored(white, "%s", TCHAR_TO_ANSI(*Tooltip));
            ImGui::EndChild();

            // ---- Hit Result Options Table ----
            if (bHasHitResult)
            {
                FString HitOptId = FString::Printf(TEXT("HitResultOptions##%i"), Entry.ResourceID);
                auto HitOptAnsi = StringCast<ANSICHAR>(*HitOptId);

                ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4, 8));

                if (ImGui::BeginTable(HitOptAnsi.Get(), 3,
                    ImGuiTableFlags_SizingFixedFit |
                    ImGuiTableFlags_Resizable |
                    ImGuiTableFlags_BordersV |
                    ImGuiTableFlags_BordersH))
                {
                    ImGui::TableSetupColumn("Draw");
                    ImGui::TableSetupColumn("Color");
                    ImGui::TableSetupColumn("Radius");
                    ImGui::TableHeadersRow();

                    // Draw checkbox
                    ImGui::TableNextColumn();
                    bool& bDrawHit = DrawHitResultStates.FindOrAdd(Entry.ResourceID);
                    ImGui::Checkbox("##DrawHR", &bDrawHit);

                    // Color picker
                    ImGui::TableNextColumn();
                    ImVec4& HRColor = DrawHitResultColors.FindOrAdd(Entry.ResourceID, ImVec4(1, 0, 0, 1));

                    ImGui::PushID(Entry.ResourceID);
                    ImGui::ColorEdit4("##ColorPicker", (float*)&HRColor,
                        ImGuiColorEditFlags_NoInputs |
                        ImGuiColorEditFlags_PickerHueWheel |
                        ImGuiColorEditFlags_DisplayRGB);
                    ImGui::PopID();

                    // Radius slider
                    ImGui::TableNextColumn();
                    uint32& DebugRadius = DrawHitResultRadii.FindOrAdd(Entry.ResourceID, 20);
                    ImGui::SliderInt("##DrawRadius", (int*)&DebugRadius, 5, 100);

                    // Draw debug shape
                    if (bDrawHit)
                    {
                        FColor SphereColor(
                            (uint8)(HRColor.x * 255),
                            (uint8)(HRColor.y * 255),
                            (uint8)(HRColor.z * 255),
                            (uint8)(HRColor.w * 255));

                        DrawDebugSphere(
                            SelectedPawn->GetWorld(),
                            Entry.HitResult.Location,
                            DebugRadius,
                            16,
                            SphereColor);
                    }

                    ImGui::EndTable();
                }

                ImGui::PopStyleVar();  // <-- FIXED: Missing PopStyleVar for HitResultOptions
            }

            ImGui::PopTextWrapPos();

            // ================= COLUMN 5: Simulate Damage =================
            ImGui::TableNextColumn();
            FString SimID = FString::Printf(TEXT("Simulate %s ID: %i"), *Cat, Entry.ResourceID);
            auto SimIDAnsi = StringCast<ANSICHAR>(*SimID);

            if (ImGui::Button(SimIDAnsi.Get()))
            {
                DebugSys->SimulateResourceModFromID(Entry.ResourceID);
            }
        }
        ImGui::EndTable();
    }

    ImGui::PopStyleVar(); // end main table padding
    ImGui::End();
}


void FGASCResourceModifcationEventsPanel::UpdateCachedPawns(TArray<TWeakObjectPtr<APawn>> Pawns)
{
	CachedPawns = Pawns;
}

#endif // !UE_BUILD_SHIPPING

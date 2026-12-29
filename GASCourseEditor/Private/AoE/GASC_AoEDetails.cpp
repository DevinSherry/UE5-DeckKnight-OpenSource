#include "AoE/GASC_AoEDetails.h"
#include "Game/Systems/AoE/GASC_AoENiagaraBindings.h"
#include "Widgets/Input/SComboButton.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Game/Systems/AoE/GASC_AoEDefinition.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailCustomization.h"
#include "IDetailPropertyRow.h"
#include "IPropertyTypeCustomization.h"
#include "IPropertyUtilities.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
FText FragmentLabel(const FAoEFragmentEntry &FragmentEntry)
{
    const FString Name = FragmentEntry.Data.IsValid()
                             ? FragmentEntry.Data.GetScriptStruct()->GetDisplayNameText().ToString()
                             : TEXT("Choose Fragment Type");
    return FText::FromString(
        Name + (FragmentEntry.Operation == EAoEEditOperation::Remove ? TEXT(" (Removed from child)") : TEXT("")));
}
class FFragmentEntryDetails : public IPropertyTypeCustomization
{
  public:
    static TSharedRef<IPropertyTypeCustomization> Make()
    {
        return MakeShared<FFragmentEntryDetails>();
    }
    virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow &Row,
                                 IPropertyTypeCustomizationUtils &) override
    {
        Row.NameContent()[SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text_Lambda([Handle] {
            void *Memory = nullptr;
            if (Handle->GetValueData(Memory) == FPropertyAccess::Success && Memory)
                return FragmentLabel(*static_cast<FAoEFragmentEntry *>(Memory));
            return FText::FromString(TEXT("Fragment"));
        })];
    }
    virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder &Children,
                                   IPropertyTypeCustomizationUtils &) override
    {
        void *Memory = nullptr;
        if (Handle->GetValueData(Memory) == FPropertyAccess::Success && Memory &&
            static_cast<FAoEFragmentEntry *>(Memory)->Operation == EAoEEditOperation::Remove)
        {
            Children.AddCustomRow(FText::FromString(TEXT("Removed")))
                .WholeRowContent()[SNew(STextBlock)
                                       .Text(FText::FromString(TEXT(
                                           "This inherited entry is suppressed. Use Revert to restore inheritance.")))];
            return;
        }
        auto Data = Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FAoEFragmentEntry, Data));
        const bool bInheritedReadOnly = Handle->GetBoolMetaData(TEXT("AoEInheritedReadOnly"));
        if (bInheritedReadOnly)
            Data->SetInstanceMetaData(TEXT("StructTypeConst"), TEXT("true"));
        auto &Parameters = Children.AddProperty(Data.ToSharedRef());
        Parameters.IsEnabled(!bInheritedReadOnly);
        Parameters.ShouldAutoExpand(true);
        if (Data->HasMetaData(TEXT("StructTypeConst")))
        {
            // Keep the real asset property handles for transactions and nested customizations,
            // but expose only the fields, never the instanced-struct type picker or whole-value reset.
            Parameters.ShowPropertyButtons(false).OverrideResetToDefault(FResetToDefaultOverride::Hide());
            Parameters.CustomWidget(true).NameContent()[SNew(STextBlock).Text(FText::FromString(TEXT("Parameters")))];
        }
    }
};
class FResourceDetails : public IPropertyTypeCustomization
{
  public:
    explicit FResourceDetails(bool bInHealing) : bHealing(bInHealing)
    {
    }
    static TSharedRef<IPropertyTypeCustomization> MakeDamage()
    {
        return MakeShared<FResourceDetails>(false);
    }
    static TSharedRef<IPropertyTypeCustomization> MakeHealing()
    {
        return MakeShared<FResourceDetails>(true);
    }
    virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow &Row,
                                 IPropertyTypeCustomizationUtils &) override
    {
        Row.NameContent()[Handle->CreatePropertyNameWidget()];
    }
    virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder &Children,
                                   IPropertyTypeCustomizationUtils &) override
    {
        const bool Heal = bHealing;
        uint32 Count = 0;
        Handle->GetNumChildren(Count);
        for (uint32 Index = 0; Index < Count; ++Index)
        {
            auto Child = Handle->GetChildHandle(Index);
            if (!Child.IsValid())
                continue;
            auto &Row = Children.AddProperty(Child.ToSharedRef());
            const FName Name = Child->GetProperty()->GetFName();
            if (Name == GET_MEMBER_NAME_CHECKED(FAoEResourceFragment, Amount))
                Row.DisplayName(FText::FromString(Heal ? TEXT("Healing Value") : TEXT("Damage Value")));
            else if (Name == GET_MEMBER_NAME_CHECKED(FAoEResourceFragment, ManualAmount))
                Row.DisplayName(
                    FText::FromString(Heal ? TEXT("Manual Pulse Healing Value") : TEXT("Manual Pulse Damage Value")));
        }
    }

  private:
    bool bHealing;
};
class FSelectionDetails : public IPropertyTypeCustomization
{
  public:
    static TSharedRef<IPropertyTypeCustomization> Make()
    {
        return MakeShared<FSelectionDetails>();
    }
    virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow &Row,
                                 IPropertyTypeCustomizationUtils &) override
    {
        Row.NameContent()[Handle->CreatePropertyNameWidget()];
    }
    virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder &Children,
                                   IPropertyTypeCustomizationUtils &Utils) override
    {
        void *Memory = nullptr;
        if (Handle->GetValueData(Memory) == FPropertyAccess::Success && Memory &&
            static_cast<FAoESelectionFragment *>(Memory)->HasLegacyRules())
        {
            Children.AddCustomRow(FText::FromString(TEXT("Legacy selection")))
                .WholeRowContent()
                    [SNew(STextBlock)
                         .AutoWrapText(true)
                         .Text(FText::FromString(
                             TEXT("This older entry retains legacy selection rules. Configure equivalent processors in "
                                  "Target Preset, then use the button below to remove the legacy restrictions.")))];
            auto Utilities = Utils.GetPropertyUtilities();
            Children.AddCustomRow(FText::FromString(TEXT("Use preset rules only")))
                .WholeRowContent()[SNew(SButton)
                                       .Text(FText::FromString(TEXT("Use preset rules only")))
                                       .OnClicked_Lambda([Handle, Utilities] {
                                           void *Data = nullptr;
                                           if (Handle->GetValueData(Data) == FPropertyAccess::Success && Data)
                                           {
                                               FScopedTransaction Transaction(
                                                   FText::FromString(TEXT("Replace legacy AoE selection rules")));
                                               Handle->NotifyPreChange();
                                               static_cast<FAoESelectionFragment *>(Data)->ClearLegacyRules();
                                               Handle->NotifyPostChange(EPropertyChangeType::ValueSet);
                                               Handle->NotifyFinishedChangingProperties();
                                               if (Utilities)
                                                   Utilities->RequestForceRefresh();
                                           }
                                           return FReply::Handled();
                                       })];
        }
        uint32 Count = 0;
        Handle->GetNumChildren(Count);
        for (uint32 ChildIndex = 0; ChildIndex < Count; ++ChildIndex)
        {
            auto Child = Handle->GetChildHandle(ChildIndex);
            if (Child && Child->GetProperty()->HasAnyPropertyFlags(CPF_Edit))
                Children.AddProperty(Child.ToSharedRef());
        }
    }
};
class FNiagaraBindingDetails : public IPropertyTypeCustomization
{
public:
    static TSharedRef<IPropertyTypeCustomization> Make() { return MakeShared<FNiagaraBindingDetails>(); }
    void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow &Row, IPropertyTypeCustomizationUtils &) override
    { Row.NameContent()[Handle->CreatePropertyNameWidget()]; }
    void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder &Children, IPropertyTypeCustomizationUtils &) override
    {
        uint32 ChildCount = 0;
        Handle->GetNumChildren(ChildCount);
        for (uint32 ChildIndex = 0; ChildIndex < ChildCount; ++ChildIndex)
        {
            auto Child = Handle->GetChildHandle(ChildIndex).ToSharedRef();
            if (Child->GetProperty()->GetFName() != TEXT("FragmentBinding")) { Children.AddProperty(Child); continue; }
            auto TypeHandle = Handle->GetChildHandle(TEXT("Type"));
            Children.AddProperty(Child).CustomWidget()
                .NameContent()[Child->CreatePropertyNameWidget()]
                .ValueContent()[SNew(SComboButton)
                .OnGetMenuContent_Lambda([Child, TypeHandle] {
                    FMenuBuilder Menu(true, nullptr);
                    uint8 TypeValue = 0; TypeHandle->GetValue(TypeValue);
                    auto *BindingEnum = StaticEnum<EAoEFragmentBinding>();
                    for (int32 BindingIndex = 0; BindingIndex < BindingEnum->NumEnums() - 1; ++BindingIndex)
                    {
                        const auto Binding = EAoEFragmentBinding(BindingEnum->GetValueByIndex(BindingIndex));
                        if (!GASC_AoENiagara::Compatible(EAoEParameterType(TypeValue), Binding)) continue;
                        Menu.AddMenuEntry(BindingEnum->GetDisplayNameTextByIndex(BindingIndex), FText(), FSlateIcon(),
                            FUIAction(FExecuteAction::CreateLambda([Child, Binding] { Child->SetValue(uint8(Binding)); })));
                    }
                    return Menu.MakeWidget();
                })
                .ButtonContent()[SNew(STextBlock).Text_Lambda([Child] {
                    uint8 BindingValue = 0; Child->GetValue(BindingValue);
                    return StaticEnum<EAoEFragmentBinding>()->GetDisplayNameTextByValue(BindingValue);
                })]];
        }
    }
};

class FMediaDetails : public IPropertyTypeCustomization
{
  public:
    static TSharedRef<IPropertyTypeCustomization> Make()
    {
        return MakeShared<FMediaDetails>();
    }
    virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow &Row,
                                 IPropertyTypeCustomizationUtils &) override
    {
        Row.NameContent()[Handle->CreatePropertyNameWidget()];
    }
    virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder &Children,
                                   IPropertyTypeCustomizationUtils &Utils) override
    {
        auto Kind = Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FAoEMediaEntry, Kind));
        auto Utilities = Utils.GetPropertyUtilities();
        Kind->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda([Utilities] {
            if (Utilities)
                Utilities->RequestForceRefresh();
        }));
        uint8 Value = 0;
        Kind->GetValue(Value);
        FString Class, Label;
        switch (static_cast<EAoEMediaKind>(Value))
        {
        case EAoEMediaKind::Niagara:
            Class = TEXT("/Script/Niagara.NiagaraSystem");
            Label = TEXT("Niagara System");
            break;
        case EAoEMediaKind::StaticMesh:
            Class = TEXT("/Script/Engine.StaticMesh");
            Label = TEXT("Static Mesh");
            break;
        case EAoEMediaKind::SkeletalMesh:
            Class = TEXT("/Script/Engine.SkeletalMesh");
            Label = TEXT("Skeletal Mesh");
            break;
        case EAoEMediaKind::Audio:
            Class = TEXT("/Script/Engine.SoundBase");
            Label = TEXT("Sound");
            break;
        case EAoEMediaKind::Decal:
            Class = TEXT("/Script/Engine.MaterialInterface");
            Label = TEXT("Decal Material");
            break;
        case EAoEMediaKind::ForceFeedback:
            Class = TEXT("/Script/Engine.ForceFeedbackEffect");
            Label = TEXT("Force Feedback Effect");
            break;
        default:
            break;
        }
        uint32 Count = 0;
        Handle->GetNumChildren(Count);
        for (uint32 ChildIndex = 0; ChildIndex < Count; ++ChildIndex)
        {
            auto Child = Handle->GetChildHandle(ChildIndex);
            if (!Child)
                continue;
            if (Child->GetProperty()->GetFName() == GET_MEMBER_NAME_CHECKED(FAoEMediaEntry, Asset) && !Class.IsEmpty())
            {
                Child->SetInstanceMetaData(TEXT("AllowedClasses"), Class);
                Children.AddProperty(Child.ToSharedRef()).DisplayName(FText::FromString(Label));
            }
            else
                Children.AddProperty(Child.ToSharedRef());
        }
    }
};
class FDefinitionDetails : public IDetailCustomization
{
  public:
    static TSharedRef<IDetailCustomization> Make()
    {
        return MakeShared<FDefinitionDetails>();
    }
    virtual void CustomizeDetails(IDetailLayoutBuilder &Builder) override
    {
        TArray<TWeakObjectPtr<UObject>> Objects;
        Builder.GetObjectsBeingCustomized(Objects);
        if (Objects.Num() != 1)
            return;
        auto *Definition = Cast<UGASC_AoEDefinition>(Objects[0].Get());
        if (!Definition)
            return;
        Definition->EnsureFragmentIds();
        auto Utilities = Builder.GetPropertyUtilities();
        auto Parent = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(UGASC_AoEDefinition, Parent));
        Parent->SetOnPropertyValueChanged(
            FSimpleDelegate::CreateLambda([Utilities] { Utilities->RequestForceRefresh(); }));
        auto &Local = Builder.EditCategory("AoE");
        Local.SetSortOrder(0);
        Local.AddProperty(Parent);
        Local.AddCustomRow(FText::FromString(TEXT("Fragment inheritance")))
            .WholeRowContent()
                [SNew(STextBlock)
                     .AutoWrapText(true)
                     .Text(FText::FromString(
                         TEXT("Inherited fragments are shown below. Override edits their parameters inline with the "
                              "fragment type locked; Remove suppresses an entry; Revert resumes inheritance. "
                              "Use Add Local Fragment for a new fragment type.")))];
        auto Fragments = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(UGASC_AoEDefinition, Fragments));
        Builder.HideProperty(Fragments);
        TArray<FAoEFragmentEntry> Entries;
        FString Error;
        const bool bParentResolved = !Definition->Parent || Definition->Parent->Resolve(Entries, Error);
        auto Array = Fragments->AsArray();
        Array->SetOnNumElementsChanged(
            FSimpleDelegate::CreateLambda([Utilities] { Utilities->RequestForceRefresh(); }));
        Local.AddCustomRow(FText::FromString(TEXT("Add Local Fragment")))
            .WholeRowContent()
                [SNew(SButton)
                     .Text(FText::FromString(TEXT("Add Local Fragment")))
                     .ToolTipText(FText::FromString(TEXT("Add a new fragment authored only on this definition.")))
                     .OnClicked_Lambda([WeakDefinition = TWeakObjectPtr<UGASC_AoEDefinition>(Definition), Utilities] {
                         if (auto *EditedDefinition = WeakDefinition.Get())
                         {
                             FScopedTransaction Transaction(FText::FromString(TEXT("Add local AoE fragment")));
                             EditedDefinition->Modify();
                             EditedDefinition->Fragments.AddDefaulted();
                             EditedDefinition->PostEditChange();
                             EditedDefinition->MarkPackageDirty();
                             Utilities->RequestForceRefresh();
                         }
                         return FReply::Handled();
                     })];
        // Entries with an inherited key are edited only at their original position below.
        for (int32 FragmentIndex = 0; FragmentIndex < Definition->Fragments.Num(); ++FragmentIndex)
            if (!Entries.ContainsByPredicate([&](const auto &CandidateEntry) {
                    return CandidateEntry.Id == Definition->Fragments[FragmentIndex].Id;
                }))
                Local.AddProperty(Array->GetElement(FragmentIndex)).ShouldAutoExpand(true);
        auto &Inherited = Builder.EditCategory("Inherited Fragments");
        Inherited.SetSortOrder(1);
        if (!bParentResolved)
        {
            Inherited.AddCustomRow(FText::FromString(TEXT("Error")))
                .WholeRowContent()[SNew(STextBlock).Text(FText::FromString(Error))];
            return;
        }
        for (const auto &Entry : Entries)
        {
            const auto *LocalEntry = Definition->Fragments.FindByPredicate(
                [&](const auto &CandidateEntry) { return CandidateEntry.Id == Entry.Id; });
            FString Status = !LocalEntry                                          ? TEXT("Inherited")
                             : LocalEntry->Operation == EAoEEditOperation::Remove ? TEXT("Removed")
                                                                                  : TEXT("Overridden locally");
            TWeakObjectPtr<UGASC_AoEDefinition> Weak = Definition;
            auto Change = [Weak, Entry, Utilities](int32 Action) {
                if (auto *EditedDefinition = Weak.Get())
                {
                    FScopedTransaction Transaction(FText::FromString(TEXT("Edit AoE fragment inheritance")));
                    EditedDefinition->Modify();
                    EditedDefinition->Fragments.RemoveAll(
                        [&](const auto &CandidateEntry) { return CandidateEntry.Id == Entry.Id; });
                    if (Action != 2)
                    {
                        auto Copy = Entry;
                        Copy.Operation = Action == 1 ? EAoEEditOperation::Remove : EAoEEditOperation::Replace;
                        EditedDefinition->Fragments.Add(MoveTemp(Copy));
                    }
                    EditedDefinition->PostEditChange();
                    EditedDefinition->MarkPackageDirty();
                    // A tree refresh keeps the existing read-only snapshot widgets. Rebuild the layout
                    // next tick so this entry is rebound to the child's real, editable property handles.
                    Utilities->RequestForceRefresh();
                }
                return FReply::Handled();
            };
            auto Header =
                SNew(SHorizontalBox) +
                SHorizontalBox::Slot().FillWidth(
                    1)[SNew(STextBlock)
                           .Text(FText::FromString(FragmentLabel(Entry).ToString() + TEXT(" - ") + Status))] +
                SHorizontalBox::Slot().AutoWidth()
                    [SNew(SButton)
                         .Text(FText::FromString(TEXT("Override")))
                         .IsEnabled(!LocalEntry)
                         .ToolTipText(FText::FromString(
                             TEXT("Edit this fragment's parameters in place below. Its fragment type stays locked.")))
                         .OnClicked_Lambda([Change] { return Change(0); })] +
                SHorizontalBox::Slot()
                    .AutoWidth()[SNew(SButton)
                                     .Text(FText::FromString(TEXT("Remove")))
                                     .IsEnabled(!LocalEntry || LocalEntry->Operation != EAoEEditOperation::Remove)
                                     .ToolTipText(FText::FromString(
                                         TEXT("Exclude this entry from the child without changing the parent.")))
                                     .OnClicked_Lambda([Change] { return Change(1); })] +
                SHorizontalBox::Slot().AutoWidth()
                    [SNew(SButton)
                         .Text(FText::FromString(TEXT("Revert")))
                         .IsEnabled(LocalEntry != nullptr)
                         .ToolTipText(FText::FromString(
                             TEXT("Delete the local override/removal and use the parent's current values again.")))
                         .OnClicked_Lambda([Change] { return Change(2); })];
            if (LocalEntry && LocalEntry->Operation == EAoEEditOperation::Replace)
            {
                const int32 Index = Definition->Fragments.IndexOfByPredicate(
                    [&](const auto &CandidateEntry) { return CandidateEntry.Id == Entry.Id; });
                auto InlineEntry = Array->GetElement(Index);
                InlineEntry->SetInstanceMetaData(TEXT("AoEInheritedReadOnly"), TEXT("false"));
                auto Data = InlineEntry->GetChildHandle(GET_MEMBER_NAME_CHECKED(FAoEFragmentEntry, Data));
                Data->SetInstanceMetaData(TEXT("StructTypeConst"), TEXT("true"));
                auto &Row = Inherited.AddProperty(InlineEntry);
                Row.ShouldAutoExpand(true).ShowPropertyButtons(false).OverrideResetToDefault(
                    FResetToDefaultOverride::Hide());
                Row.CustomWidget(true).WholeRowContent()[Header];
                continue;
            }
            auto Snapshot = MakeShared<FStructOnScope>(FAoEFragmentEntry::StaticStruct());
            *reinterpret_cast<FAoEFragmentEntry *>(Snapshot->GetStructMemory()) = Entry;
            Snapshots.Add(Snapshot);
            if (auto *Row = Inherited.AddExternalStructure(Snapshot))
            {
                // Only the parameter body is read-only. Header actions and the expand arrow remain usable.
                Row->GetPropertyHandle()->SetInstanceMetaData(TEXT("AoEInheritedReadOnly"), TEXT("true"));
                Row->ShowPropertyButtons(false).OverrideResetToDefault(FResetToDefaultOverride::Hide());
                Row->CustomWidget(true).WholeRowContent()[Header];
            }
        }
    }

  private:
    TArray<TSharedPtr<FStructOnScope>> Snapshots;
};
} // namespace
void GASC_AoEEditor::RegisterDetails()
{
    auto &Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
    Module.RegisterCustomClassLayout("GASC_AoEDefinition",
                                     FOnGetDetailCustomizationInstance::CreateStatic(&FDefinitionDetails::Make));
    Module.RegisterCustomPropertyTypeLayout(
        "AoEFragmentEntry", FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FFragmentEntryDetails::Make));
    Module.RegisterCustomPropertyTypeLayout(
        "AoEDamageFragment", FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FResourceDetails::MakeDamage));
    Module.RegisterCustomPropertyTypeLayout(
        "AoEHealingFragment", FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FResourceDetails::MakeHealing));
    Module.RegisterCustomPropertyTypeLayout(
        "AoESelectionFragment", FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FSelectionDetails::Make));
    Module.RegisterCustomPropertyTypeLayout(
        "AoEMediaEntry", FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FMediaDetails::Make));
    Module.RegisterCustomPropertyTypeLayout("AoENiagaraParameter", FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FNiagaraBindingDetails::Make));
    Module.NotifyCustomizationModuleChanged();
}
void GASC_AoEEditor::UnregisterDetails()
{
    if (auto *Module = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
    {
        Module->UnregisterCustomClassLayout("GASC_AoEDefinition");
        for (FName Name : {FName("AoEFragmentEntry"), FName("AoEDamageFragment"), FName("AoEHealingFragment"),
                           FName("AoESelectionFragment"), FName("AoEMediaEntry"), FName("AoENiagaraParameter")})
            Module->UnregisterCustomPropertyTypeLayout(Name);
        Module->NotifyCustomizationModuleChanged();
    }
}

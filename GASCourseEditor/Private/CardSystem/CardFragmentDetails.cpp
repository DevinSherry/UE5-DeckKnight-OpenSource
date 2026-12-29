#include "CardSystem/CardFragmentDetails.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "IDetailCustomization.h"
#include "IDetailsView.h"
#include "IStructureDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/StructOnScope.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "CardFragmentDetails"

namespace
{
/** An editor-owned snapshot: never expose writable pointers into a DataTable row. */
class SCardRowPreview : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SCardRowPreview) {}
        SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, RowHandle)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        RowHandle = Args._RowHandle;

        FDetailsViewArgs ViewArgs;
        ViewArgs.bAllowSearch = false;
        ViewArgs.bHideSelectionTip = true;
        ViewArgs.bShowOptions = false;
        ViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;

        FStructureDetailsViewArgs StructArgs;
        StructArgs.bShowObjects = true;
        StructArgs.bShowAssets = true;
        StructArgs.bShowClasses = true;
        StructArgs.bShowInterfaces = true;
        FPropertyEditorModule& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
        StructureView = Module.CreateStructureDetailView(ViewArgs, StructArgs, nullptr);
        StructureView->GetDetailsView()->SetIsPropertyEditingEnabledDelegate(
            FIsPropertyEditingEnabled::CreateLambda([] { return false; }));

        const bool bShowOpenButton = !RowHandle->HasMetaData(TEXT("HideCardRowOpenButton"));
        ChildSlot
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 2)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Text(LOCTEXT("PreviewTitle", "Source Row Preview (Read Only)"))
                    .Font(IDetailLayoutBuilder::GetDetailFontBold())
                ]
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SButton)
                    .Text(LOCTEXT("OpenTable", "Open DataTable"))
                    .ToolTipText(LOCTEXT("OpenTableTip", "Open the source table to edit its rows."))
                    .Visibility(bShowOpenButton ? EVisibility::Visible : EVisibility::Collapsed)
                    .IsEnabled_Lambda([this] { return SourceTable.IsValid(); })
                    .OnClicked(this, &SCardRowPreview::OpenTable)
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 2)
            [
                SNew(STextBlock)
                .Text_Lambda([this] { return Message; })
                .AutoWrapText(true)
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                StructureView->GetWidget().ToSharedRef()
            ]
        ];

        FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this, &SCardRowPreview::OnPropertyChanged);
        FCoreUObjectDelegates::OnObjectTransacted.AddSP(this, &SCardRowPreview::OnObjectTransacted);
        RefreshPreview();
    }

    virtual ~SCardRowPreview() override
    {
        UnbindTable();
        FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
        FCoreUObjectDelegates::OnObjectTransacted.RemoveAll(this);
    }

    virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override
    {
        SCompoundWidget::Tick(Geometry, CurrentTime, DeltaTime);
        // Coalesce editor notifications; no row lookup/copy on unchanged frames.
        if (bRefreshPending)
        {
            bRefreshPending = false;
            RefreshPreview();
        }
    }

private:
    void UnbindTable()
    {
        if (const UDataTable* Table = SourceTable.Get())
        {
            const_cast<UDataTable*>(Table)->OnDataTableChanged().RemoveAll(this);
        }
        SourceTable.Reset();
    }

    bool IsRelevantObject(const UObject* Object) const
    {
        if (Object == SourceTable.Get())
        {
            return true;
        }
        TArray<UObject*> Owners;
        RowHandle->GetOuterObjects(Owners);
        return Owners.Contains(Object);
    }

    void OnPropertyChanged(UObject* Object, FPropertyChangedEvent&)
    {
        bRefreshPending |= IsRelevantObject(Object);
    }

    void OnObjectTransacted(UObject* Object, const FTransactionObjectEvent&)
    {
        bRefreshPending |= IsRelevantObject(Object);
    }

    void OnTableChanged()
    {
        bRefreshPending = true;
    }

    void RefreshPreview()
    {
        UnbindTable();
        StructureView->SetStructureData(nullptr);

        void* Value = nullptr;
        if (!RowHandle->IsValidHandle() || RowHandle->GetValueData(Value) != FPropertyAccess::Success || !Value)
        {
            Message = LOCTEXT("MultipleValues", "Select a single fragment to preview its row.");
            return;
        }

        // The property handle owns access to the real row selector; no runtime accessor is needed.
        const FDataTableRowHandle& SelectedRow = *static_cast<const FDataTableRowHandle*>(Value);
        const UDataTable* Table = SelectedRow.DataTable.Get();
        if (!Table)
        {
            Message = LOCTEXT("NoTable", "Choose a DataTable and row to preview their values.");
            return;
        }
        SourceTable = Table;
        const_cast<UDataTable*>(Table)->OnDataTableChanged().AddSP(this, &SCardRowPreview::OnTableChanged);

        const UScriptStruct* RowStruct = Table->GetRowStruct();
        const FString ExpectedRowType = RowHandle->GetMetaData(TEXT("RowType"));
        if (!RowStruct || (!ExpectedRowType.IsEmpty() && RowStruct->GetPathName() != ExpectedRowType))
        {
            Message = LOCTEXT("WrongStruct", "The selected table has an incompatible row structure.");
            return;
        }

        const uint8* Row = SelectedRow.RowName.IsNone() ? nullptr : Table->FindRowUnchecked(SelectedRow.RowName);
        if (!Row)
        {
            Message = LOCTEXT("MissingRow", "Choose an existing row. The current row is empty or missing.");
            return;
        }

        TSharedRef<FStructOnScope> Snapshot = MakeShared<FStructOnScope>(RowStruct);
        RowStruct->CopyScriptStruct(Snapshot->GetStructMemory(), Row);
        StructureView->SetStructureData(Snapshot);
        Message = FText::Format(LOCTEXT("Source", "Source: {0} / {1}"),
            FText::FromString(Table->GetName()), FText::FromName(SelectedRow.RowName));
    }

    FReply OpenTable()
    {
        if (GEditor && SourceTable.IsValid())
        {
            if (UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
            {
                Editors->OpenEditorForAsset(const_cast<UDataTable*>(SourceTable.Get()));
            }
        }
        return FReply::Handled();
    }

    TSharedPtr<IPropertyHandle> RowHandle;
    TSharedPtr<IStructureDetailsView> StructureView;
    TWeakObjectPtr<const UDataTable> SourceTable;
    FText Message;
    bool bRefreshPending = false;
};

class FCardFragmentDetails : public IDetailCustomization
{
public:
    explicit FCardFragmentDetails(FName InRowProperty) : RowProperty(InRowProperty) {}

    virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
    {
        const TSharedRef<IPropertyHandle> Handle = Builder.GetProperty(RowProperty);
        if (!Handle->IsValidHandle())
        {
            return;
        }
        // Preserve the built-in DataTable/row-name picker, including RowType filtering.
        Builder.EditCategory("Card|Row Preview")
            .AddCustomRow(LOCTEXT("SearchPreview", "Source Row Preview"))
            .WholeRowContent()
            [
                SNew(SCardRowPreview).RowHandle(Handle)
            ];
    }

private:
    FName RowProperty;
};
}

void GASC_CardEditor::RegisterDetails()
{
    FPropertyEditorModule& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
    Module.RegisterCustomClassLayout("CardPresentationFragment", FOnGetDetailCustomizationInstance::CreateLambda([]
    {
        return MakeShared<FCardFragmentDetails>(TEXT("CardPresentationRowHandle"));
    }));
    Module.RegisterCustomClassLayout("CardDescriptionFragment", FOnGetDetailCustomizationInstance::CreateLambda([]
    {
        return MakeShared<FCardFragmentDetails>(TEXT("CardDescriptionsRowHandle"));
    }));
    Module.NotifyCustomizationModuleChanged();
}

void GASC_CardEditor::UnregisterDetails()
{
    if (FPropertyEditorModule* Module = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
    {
        Module->UnregisterCustomClassLayout("CardPresentationFragment");
        Module->UnregisterCustomClassLayout("CardDescriptionFragment");
        Module->NotifyCustomizationModuleChanged();
    }
}

#undef LOCTEXT_NAMESPACE

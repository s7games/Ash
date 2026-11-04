// Copyright Dreamrise Studios. All Rights Reserved.

#include "Toolkit/UMSEDialogueEditorToolkit.h"

#include "BlueprintEditorModule.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/MultiBox/MultiBoxExtender.h"
#include "Graph/UMSEDialogueEdGraph.h"
#include "Graph/UMSEDialogueGraphNode.h"
#include "Graph/UMSEDialogueGraphSchema.h"
#include "GraphEditor.h"
#include "IDetailsView.h"
#include "IStructureDetailsView.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/MessageDialog.h"
#include "Model/UMSEDialogueDocument.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "UMSEDialogueEditorSettings.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "UMSEDialogueEditorLog.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "UMSEDialogueEditorToolkit"

const FName FUMSEDialogueEditorToolkit::ToolkitAppId(TEXT("UMSEDialogueEditorApp"));
const FName FUMSEDialogueEditorToolkit::GraphTabId(TEXT("UMSEDialogueEditor_Graph"));
const FName FUMSEDialogueEditorToolkit::DetailsTabId(TEXT("UMSEDialogueEditor_Details"));
const FName FUMSEDialogueEditorToolkit::PropertiesTabId(TEXT("UMSEDialogueEditor_Properties"));
const FName FUMSEDialogueEditorToolkit::ValidationTabId(TEXT("UMSEDialogueEditor_Validation"));

namespace UMSEDialogueToolkitPrivate
{
	/** How often node positions are pulled out of the graph, in seconds. */
	static constexpr float PositionSyncInterval = 0.25f;

	FSlateColor GetSeverityColor(EUMSEDialogueIssueSeverity Severity)
	{
		switch (Severity)
		{
		case EUMSEDialogueIssueSeverity::Error:   return FSlateColor(FLinearColor(0.90f, 0.32f, 0.28f));
		case EUMSEDialogueIssueSeverity::Warning: return FSlateColor(FLinearColor(0.95f, 0.71f, 0.25f));
		default:                                  return FSlateColor(FLinearColor(0.62f, 0.68f, 0.78f));
		}
	}

	FText GetSeverityLabel(EUMSEDialogueIssueSeverity Severity)
	{
		switch (Severity)
		{
		case EUMSEDialogueIssueSeverity::Error:   return LOCTEXT("SeverityError", "Error");
		case EUMSEDialogueIssueSeverity::Warning: return LOCTEXT("SeverityWarning", "Warning");
		default:                                  return LOCTEXT("SeverityInfo", "Info");
		}
	}
}

FUMSEDialogueEditorToolkit::FUMSEDialogueEditorToolkit() = default;

FUMSEDialogueEditorToolkit::~FUMSEDialogueEditorToolkit()
{
	if (PositionSyncTickHandle.IsValid())
	{
		// RemoveTicker is static on FTSTicker.
		FTSTicker::RemoveTicker(PositionSyncTickHandle);
		PositionSyncTickHandle.Reset();
	}

	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}

	// Detach before the document is released, so a late broadcast during teardown
	// cannot reach a half-destroyed toolkit.
	if (Document.IsValid())
	{
		Document->OnDocumentChanged().RemoveAll(this);
	}
}

// ---------------------------------------------------------------------------
// FGCObject
// ---------------------------------------------------------------------------

void FUMSEDialogueEditorToolkit::AddReferencedObjects(FReferenceCollector& Collector)
{
	// The graph is transient and owned by nothing else, so it must be rooted here.
	Collector.AddReferencedObject(DialogueGraph);
}

FString FUMSEDialogueEditorToolkit::GetReferencerName() const
{
	return TEXT("FUMSEDialogueEditorToolkit");
}

// ---------------------------------------------------------------------------
// Init
// ---------------------------------------------------------------------------

void FUMSEDialogueEditorToolkit::InitDialogueEditor(
	EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, UBlueprint* InBlueprint)
{
	check(InBlueprint);

	Document = MakeShared<FUMSEDialogueDocument>();

	FText LoadError;
	if (!Document->Load(InBlueprint, LoadError))
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
			LOCTEXT("LoadFailed", "Could not open '{0}' as a dialogue.\n\n{1}"),
			FText::FromString(InBlueprint->GetName()), LoadError));

		UE_LOG(LogUMSEDialogueEditor, Error, TEXT("Failed to open '%s': %s"),
			*InBlueprint->GetName(), *LoadError.ToString());

		Document.Reset();
		return;
	}

	Document->OnDocumentChanged().AddRaw(this, &FUMSEDialogueEditorToolkit::OnDocumentChanged);

	DialogueGraph = NewObject<UUMSEDialogueEdGraph>(
		GetTransientPackage(), UUMSEDialogueEdGraph::StaticClass(), NAME_None, RF_Transactional);
	DialogueGraph->SetDocument(Document);
	DialogueGraph->RebuildFromDocument();

	BindGraphCommands();
	ExtendToolbar();

	// The layout name is the key UE saves the user's arrangement under. Adding a tab
	// to an existing name would be ignored in favour of the stored layout, and the
	// new tab would open as a floating window instead of docking - so the version is
	// bumped whenever the default arrangement changes.
	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("UMSEDialogueEditor_Layout_v2")
		->AddArea(
			FTabManager::NewPrimaryArea()
			->SetOrientation(Orient_Vertical)
			->Split(
				FTabManager::NewSplitter()
				->SetOrientation(Orient_Horizontal)
				->Split(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.72f)
					->AddTab(GraphTabId, ETabState::OpenedTab)
					->SetHideTabWell(true))
				->Split(
					FTabManager::NewSplitter()
					->SetOrientation(Orient_Vertical)
					->SetSizeCoefficient(0.28f)
					->Split(
						FTabManager::NewStack()
						->SetSizeCoefficient(0.62f)
						->AddTab(DetailsTabId, ETabState::OpenedTab)
						->AddTab(PropertiesTabId, ETabState::OpenedTab)
						->SetForegroundTab(DetailsTabId))
					->Split(
						FTabManager::NewStack()
						->SetSizeCoefficient(0.38f)
						->AddTab(ValidationTabId, ETabState::OpenedTab)))));

	InitAssetEditor(
		Mode, InitToolkitHost, ToolkitAppId, Layout,
		/*bCreateDefaultStandaloneMenu*/ true,
		/*bCreateDefaultToolbar*/ true,
		InBlueprint);

	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
	}

	// SGraphEditor exposes no node-moved event, so poll for position changes rather
	// than silently dropping a drag the user made just before closing.
	PositionSyncTickHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FUMSEDialogueEditorToolkit::HandlePositionSyncTick),
		UMSEDialogueToolkitPrivate::PositionSyncInterval);

	OnRunValidation();
}

// ---------------------------------------------------------------------------
// Tabs
// ---------------------------------------------------------------------------

void FUMSEDialogueEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

	// Named to avoid shadowing FBaseToolkit::WorkspaceMenuCategory.
	const auto DialogueMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(
		LOCTEXT("WorkspaceMenu", "Dialogue Editor"));

	InTabManager->RegisterTabSpawner(GraphTabId,
		FOnSpawnTab::CreateSP(this, &FUMSEDialogueEditorToolkit::SpawnGraphTab))
		.SetDisplayName(LOCTEXT("GraphTab", "Graph"))
		.SetGroup(DialogueMenuCategory)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.EventGraph_16x"));

	InTabManager->RegisterTabSpawner(DetailsTabId,
		FOnSpawnTab::CreateSP(this, &FUMSEDialogueEditorToolkit::SpawnDetailsTab))
		.SetDisplayName(LOCTEXT("DetailsTab", "Branch Details"))
		.SetGroup(DialogueMenuCategory)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

	InTabManager->RegisterTabSpawner(PropertiesTabId,
		FOnSpawnTab::CreateSP(this, &FUMSEDialogueEditorToolkit::SpawnPropertiesTab))
		.SetDisplayName(LOCTEXT("PropertiesTab", "Dialogue Properties"))
		.SetGroup(DialogueMenuCategory)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

	InTabManager->RegisterTabSpawner(ValidationTabId,
		FOnSpawnTab::CreateSP(this, &FUMSEDialogueEditorToolkit::SpawnValidationTab))
		.SetDisplayName(LOCTEXT("ValidationTab", "Compilation"))
		.SetGroup(DialogueMenuCategory)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "MessageLog.TabIcon"));
}

void FUMSEDialogueEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);

	InTabManager->UnregisterTabSpawner(GraphTabId);
	InTabManager->UnregisterTabSpawner(DetailsTabId);
	InTabManager->UnregisterTabSpawner(PropertiesTabId);
	InTabManager->UnregisterTabSpawner(ValidationTabId);
}

TSharedRef<SDockTab> FUMSEDialogueEditorToolkit::SpawnGraphTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("GraphTabLabel", "Graph"))
		[
			CreateGraphEditor()
		];
}

TSharedRef<SDockTab> FUMSEDialogueEditorToolkit::SpawnDetailsTab(const FSpawnTabArgs& Args)
{
	FPropertyEditorModule& PropertyModule =
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = true;
	DetailsViewArgs.bHideSelectionTip = true;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.NotifyHook = nullptr;

	// Showing objects/assets/classes is what gives us native pickers for the sound,
	// montage, level sequence and camera class fields on a branch.
	FStructureDetailsViewArgs StructureViewArgs;
	StructureViewArgs.bShowObjects = true;
	StructureViewArgs.bShowAssets = true;
	StructureViewArgs.bShowClasses = true;
	StructureViewArgs.bShowInterfaces = true;

	StructureDetailsView = PropertyModule.CreateStructureDetailView(
		DetailsViewArgs, StructureViewArgs, nullptr, LOCTEXT("BranchDetailsName", "Branch"));

	// Branch links are owned by the graph. Hiding the raw index fields keeps the
	// wiring in the graph the single way to author flow, so a hand-typed index can
	// never disagree with the connections on screen.
	if (IDetailsView* DetailsView = StructureDetailsView->GetDetailsView())
	{
		DetailsView->SetIsPropertyVisibleDelegate(
			FIsPropertyVisible::CreateSP(this, &FUMSEDialogueEditorToolkit::IsBranchPropertyVisible));
	}

	StructureDetailsView->GetOnFinishedChangingPropertiesDelegate().AddSP(
		this, &FUMSEDialogueEditorToolkit::OnBranchPropertyChanged);

	return SNew(SDockTab)
		.Label(LOCTEXT("DetailsTabLabel", "Branch Details"))
		[
			StructureDetailsView->GetWidget().ToSharedRef()
		];
}

TSharedRef<SDockTab> FUMSEDialogueEditorToolkit::SpawnPropertiesTab(const FSpawnTabArgs& Args)
{
	FPropertyEditorModule& PropertyModule =
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = true;
	DetailsViewArgs.bHideSelectionTip = true;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;

	DialoguePropertiesView = PropertyModule.CreateDetailView(DetailsViewArgs);

	DialoguePropertiesView->SetIsPropertyVisibleDelegate(
		FIsPropertyVisible::CreateSP(this, &FUMSEDialogueEditorToolkit::IsDialoguePropertyVisible));

	DialoguePropertiesView->OnFinishedChangingProperties().AddSP(
		this, &FUMSEDialogueEditorToolkit::OnDialoguePropertyChanged);

	RefreshDialoguePropertiesObject();

	return SNew(SDockTab)
		.Label(LOCTEXT("PropertiesTabLabel", "Dialogue Properties"))
		[
			DialoguePropertiesView.ToSharedRef()
		];
}

TSharedRef<SDockTab> FUMSEDialogueEditorToolkit::SpawnValidationTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("ValidationTabLabel", "Compilation"))
		[
			CreateValidationPanel()
		];
}

// ---------------------------------------------------------------------------
// Widgets
// ---------------------------------------------------------------------------

TSharedRef<SGraphEditor> FUMSEDialogueEditorToolkit::CreateGraphEditor()
{
	SGraphEditor::FGraphEditorEvents GraphEvents;
	GraphEvents.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateSP(
		this, &FUMSEDialogueEditorToolkit::OnSelectionChanged);
	GraphEvents.OnTextCommitted = FOnNodeTextCommitted::CreateSP(
		this, &FUMSEDialogueEditorToolkit::OnNodeTitleCommitted);

	FGraphAppearanceInfo Appearance;
	Appearance.CornerText = LOCTEXT("GraphCornerText", "DIALOGUE");

	GraphEditorWidget = SNew(SGraphEditor)
		.AdditionalCommands(GraphEditorCommands)
		.IsEditable(true)
		.Appearance(Appearance)
		.GraphToEdit(DialogueGraph)
		.GraphEvents(GraphEvents)
		.AssetEditorToolkit(SharedThis(this));

	return GraphEditorWidget.ToSharedRef();
}

TSharedRef<SWidget> FUMSEDialogueEditorToolkit::CreateValidationPanel()
{
	return SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(ValidationListView, SListView<TSharedPtr<FUMSEDialogueIssue>>)
			.ListItemsSource(&ValidationIssues)
			.SelectionMode(ESelectionMode::Single)
			.OnGenerateRow_Lambda([this](TSharedPtr<FUMSEDialogueIssue> Item, const TSharedRef<STableViewBase>& OwnerTable)
			{
				const FText BranchLabel = (Item.IsValid() && Document.IsValid())
					? FText::Format(LOCTEXT("IssueBranch", "[{0}]"), Document->GetBranchDisplayLabel(Item->Branch))
					: FText::GetEmpty();

				// Bound rather than baked, so selecting a node re-tints existing rows
				// without regenerating the list.
				const FUMSEBranchKey RowBranch = Item.IsValid() ? Item->Branch : FUMSEBranchKey();

				return SNew(STableRow<TSharedPtr<FUMSEDialogueIssue>>, OwnerTable)
					.Padding(FMargin(0.0f))
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
						.BorderBackgroundColor_Lambda([this, RowBranch]()
						{
							return (HighlightedBranch.IsSet() && RowBranch == HighlightedBranch)
								? FSlateColor(FLinearColor(0.16f, 0.34f, 0.52f, 0.55f))
								: FSlateColor(FLinearColor::Transparent);
						})
						.Padding(FMargin(4.0f, 3.0f))
						[
							SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Top)
						.Padding(0.0f, 0.0f, 6.0f, 0.0f)
						[
							SNew(SBox)
							.MinDesiredWidth(56.0f)
							[
								SNew(STextBlock)
								.Text(Item.IsValid() ? UMSEDialogueToolkitPrivate::GetSeverityLabel(Item->Severity) : FText::GetEmpty())
								.ColorAndOpacity(Item.IsValid() ? UMSEDialogueToolkitPrivate::GetSeverityColor(Item->Severity) : FSlateColor::UseForeground())
							]
						]

						// Named, not numbered - branch indices are never surfaced.
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Top)
						.Padding(0.0f, 0.0f, 8.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(BranchLabel)
							.ColorAndOpacity(FLinearColor(0.6f, 0.6f, 0.6f))
						]

						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						[
							SNew(STextBlock)
							.Text(Item.IsValid() ? Item->Message : FText::GetEmpty())
							.AutoWrapText(true)
						]
						]
					];
			})
			.OnSelectionChanged_Lambda([this](TSharedPtr<FUMSEDialogueIssue> Item, ESelectInfo::Type SelectInfo)
			{
				// Ignore programmatic changes so refreshing the list does not yank the view.
				if (Item.IsValid() && SelectInfo != ESelectInfo::Direct)
				{
					FocusOnBranch(Item->Branch);
				}
			})
		];
}

void FUMSEDialogueEditorToolkit::BindGraphCommands()
{
	GraphEditorCommands = MakeShared<FUICommandList>();

	GraphEditorCommands->MapAction(
		FGenericCommands::Get().Delete,
		FExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::DeleteSelectedNodes),
		FCanExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::CanDeleteNodes));

	GraphEditorCommands->MapAction(
		FGenericCommands::Get().Duplicate,
		FExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::DuplicateSelectedNodes),
		FCanExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::CanDuplicateNodes));

	GraphEditorCommands->MapAction(
		FGenericCommands::Get().SelectAll,
		FExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::SelectAllNodes));
}

void FUMSEDialogueEditorToolkit::ExtendToolbar()
{
	const TSharedPtr<FExtender> ToolbarExtender = MakeShared<FExtender>();

	ToolbarExtender->AddToolBarExtension(
		"Asset",
		EExtensionHook::After,
		GetToolkitCommands(),
		FToolBarExtensionDelegate::CreateSP(this, &FUMSEDialogueEditorToolkit::FillToolbar));

	AddToolbarExtender(ToolbarExtender);
}

void FUMSEDialogueEditorToolkit::FillToolbar(FToolBarBuilder& ToolbarBuilder)
{
	ToolbarBuilder.BeginSection(TEXT("Dialogue"));
	{
		ToolbarBuilder.AddToolBarButton(
			FUIAction(FExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::OnShowDialogueProperties)),
			NAME_None,
			LOCTEXT("DialogueProperties", "Dialogue Properties"),
			LOCTEXT("DialoguePropertiesTooltip", "Edit this dialogue's own variables - replication, reply timeout, transform and so on."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		ToolbarBuilder.AddToolBarButton(
			FUIAction(FExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::OnAutoLayout)),
			NAME_None,
			LOCTEXT("AutoLayout", "Auto Layout"),
			LOCTEXT("AutoLayoutTooltip", "Arrange branches in breadth-first columns starting from the entry branch."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.AlignNodesTop"));

		// Mirrors the Blueprint editor's compile button: the badge tells the designer
		// at a glance whether what is on screen has been applied yet.
		ToolbarBuilder.AddToolBarButton(
			FUIAction(FExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::OnCompile)),
			NAME_None,
			LOCTEXT("Compile", "Compile"),
			TAttribute<FText>::CreateSP(this, &FUMSEDialogueEditorToolkit::GetCompileTooltip),
			TAttribute<FSlateIcon>::CreateSP(this, &FUMSEDialogueEditorToolkit::GetCompileIcon));

		ToolbarBuilder.AddToolBarButton(
			FUIAction(FExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::OnSave)),
			NAME_None,
			LOCTEXT("SaveDialogue", "Save"),
			LOCTEXT("SaveDialogueTooltip", "Write the graph onto the dialogue, recompile, and save the asset to disk."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "AssetEditor.SaveAsset"));

		// This editor registers itself against the Blueprint asset, so once it is open
		// double-clicking the asset focuses it instead of the Blueprint Editor. This
		// gives users a way back to the event graph.
		ToolbarBuilder.AddToolBarButton(
			FUIAction(FExecuteAction::CreateSP(this, &FUMSEDialogueEditorToolkit::OnOpenBlueprintEditor)),
			NAME_None,
			LOCTEXT("OpenBlueprint", "Open Blueprint"),
			LOCTEXT("OpenBlueprintTooltip", "Open this dialogue in the Blueprint Editor to edit its event graph."),
			// ClassIcon.BlueprintCore is the name actually registered in the style set;
			// ClassIcon.Blueprint resolves only through the class-icon fallback.
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.BlueprintCore"));
	}
	ToolbarBuilder.EndSection();
}

// ---------------------------------------------------------------------------
// Toolkit identity
// ---------------------------------------------------------------------------

FName FUMSEDialogueEditorToolkit::GetToolkitFName() const
{
	return TEXT("UMSEDialogueEditor");
}

FText FUMSEDialogueEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("BaseToolkitName", "Dialogue Editor");
}

FString FUMSEDialogueEditorToolkit::GetWorldCentricTabPrefix() const
{
	return LOCTEXT("TabPrefix", "Dialogue ").ToString();
}

FLinearColor FUMSEDialogueEditorToolkit::GetWorldCentricTabColorScale() const
{
	return FLinearColor(0.24f, 0.42f, 0.62f, 0.5f);
}

// ---------------------------------------------------------------------------
// Save / close
// ---------------------------------------------------------------------------

bool FUMSEDialogueEditorToolkit::ApplyToBlueprint(bool bCompile, bool bSavePackage)
{
	if (!Document.IsValid())
	{
		return false;
	}

	// Node drags are polled rather than evented, so flush any pending movement
	// before writing, otherwise a drag made moments ago would be lost.
	SyncNodePositionsToDocument();

	FText Error;
	if (!Document->Save(Error, bCompile, bSavePackage))
	{
		FMessageDialog::Open(EAppMsgType::Ok, Error);
		UE_LOG(LogUMSEDialogueEditor, Error, TEXT("Compile failed: %s"), *Error.ToString());
		return false;
	}

	UE_LOG(LogUMSEDialogueEditor, Log, TEXT("Applied dialogue '%s' (%d branches, compile=%d, save=%d)."),
		Document->GetBlueprint() ? *Document->GetBlueprint()->GetName() : TEXT("?"),
		Document->GetBranchCount(),
		bCompile ? 1 : 0,
		bSavePackage ? 1 : 0);

	// Compiling regenerates the class, so the properties panel is now pointing at a
	// dead CDO and has to be repointed at the new one.
	if (bCompile)
	{
		RefreshDialoguePropertiesObject();
	}

	// Validation is refreshed here rather than from a toolbar button, so the panel
	// always reflects what was just applied.
	OnRunValidation();
	return true;
}

FSlateIcon FUMSEDialogueEditorToolkit::GetCompileIcon() const
{
	// Same badge vocabulary as the Blueprint editor, so the state reads instantly:
	//   Error   - validation found something the dialogue cannot be right with
	//   Unknown - edits are pending and have not been applied
	//   Warning - applied, but validation found something worth looking at
	//   Good    - applied and clean
	//
	// Errors outrank the pending-edits badge: a branch nothing leads to stays broken
	// whether or not it has been applied, so hiding that behind "not compiled yet"
	// would be a worse report.
	auto HasSeverity = [this](EUMSEDialogueIssueSeverity Severity)
	{
		return ValidationIssues.ContainsByPredicate([Severity](const TSharedPtr<FUMSEDialogueIssue>& Issue)
		{
			return Issue.IsValid() && Issue->Severity == Severity;
		});
	};

	FName Overlay = TEXT("Blueprint.CompileStatus.Overlay.Good");

	if (HasSeverity(EUMSEDialogueIssueSeverity::Error))
	{
		Overlay = TEXT("Blueprint.CompileStatus.Overlay.Error");
	}
	else if (Document.IsValid() && Document->IsDirty())
	{
		Overlay = TEXT("Blueprint.CompileStatus.Overlay.Unknown");
	}
	else if (HasSeverity(EUMSEDialogueIssueSeverity::Warning))
	{
		Overlay = TEXT("Blueprint.CompileStatus.Overlay.Warning");
	}

	return FSlateIcon(
		FAppStyle::GetAppStyleSetName(),
		TEXT("Blueprint.CompileStatus.Background"),
		NAME_None,
		Overlay);
}

FText FUMSEDialogueEditorToolkit::GetCompileTooltip() const
{
	if (Document.IsValid() && Document->IsDirty())
	{
		return LOCTEXT("CompileTooltipDirty", "This dialogue has unapplied changes. Compile to write the graph onto the dialogue and recompile the Blueprint.");
	}

	return LOCTEXT("CompileTooltipClean", "The dialogue is up to date. Compiling again writes the graph and recompiles without saving to disk.");
}

void FUMSEDialogueEditorToolkit::OnCompile()
{
	ApplyToBlueprint(/*bCompile*/ true, /*bSavePackage*/ false);
}

void FUMSEDialogueEditorToolkit::OnSave()
{
	ApplyToBlueprint(/*bCompile*/ true, /*bSavePackage*/ true);
}

void FUMSEDialogueEditorToolkit::SaveAsset_Execute()
{
	// Ctrl+S and the toolbar Save do the same thing.
	ApplyToBlueprint(/*bCompile*/ true, /*bSavePackage*/ true);
}

bool FUMSEDialogueEditorToolkit::OnRequestClose(EAssetEditorCloseReason InCloseReason)
{
	if (Document.IsValid())
	{
		SyncNodePositionsToDocument();

		if (Document->IsDirty())
		{
			const EAppReturnType::Type Choice = FMessageDialog::Open(
				EAppMsgType::YesNoCancel,
				FText::Format(
					LOCTEXT("UnsavedChanges", "Save changes to dialogue '{0}' before closing?"),
					FText::FromString(Document->GetBlueprint() ? Document->GetBlueprint()->GetName() : TEXT("Dialogue"))));

			if (Choice == EAppReturnType::Cancel)
			{
				return false;
			}

			if (Choice == EAppReturnType::Yes && !ApplyToBlueprint(/*bCompile*/ true, /*bSavePackage*/ true))
			{
				return false;
			}
		}
	}

	return FAssetEditorToolkit::OnRequestClose(InCloseReason);
}

// ---------------------------------------------------------------------------
// Undo
// ---------------------------------------------------------------------------

void FUMSEDialogueEditorToolkit::PostUndo(bool bSuccess)
{
	// Undo restores the CDO, so the working copy has to be re-read from it.
	if (Document.IsValid() && Document->GetBlueprint())
	{
		FText Error;
		if (Document->Load(Document->GetBlueprint(), Error))
		{
			RebuildGraph();
			RefreshDialoguePropertiesObject();
			OnRunValidation();
		}
	}
}

void FUMSEDialogueEditorToolkit::PostRedo(bool bSuccess)
{
	PostUndo(bSuccess);
}

// ---------------------------------------------------------------------------
// Graph callbacks
// ---------------------------------------------------------------------------

void FUMSEDialogueEditorToolkit::OnSelectionChanged(const TSet<UObject*>& NewSelection)
{
	SyncNodePositionsToDocument();

	if (UUMSEDialogueGraphNode* Node = GetSingleSelectedNode())
	{
		ShowBranchInDetails(Node->BranchKey);
		HighlightValidationForBranch(Node->BranchKey);
	}
	else
	{
		ClearDetails();
		HighlightValidationForBranch(FUMSEBranchKey());
	}
}

void FUMSEDialogueEditorToolkit::HighlightValidationForBranch(const FUMSEBranchKey& Key)
{
	// Rows colour themselves from HighlightedBranch, so the list only needs telling
	// where to scroll.
	HighlightedBranch = Key;

	if (!ValidationListView.IsValid() || !Key.IsSet())
	{
		return;
	}

	const TSharedPtr<FUMSEDialogueIssue>* FirstForBranch = ValidationIssues.FindByPredicate(
		[&Key](const TSharedPtr<FUMSEDialogueIssue>& Issue)
		{
			return Issue.IsValid() && Issue->Branch == Key;
		});

	if (FirstForBranch)
	{
		ValidationListView->RequestScrollIntoView(*FirstForBranch);
	}
}

void FUMSEDialogueEditorToolkit::OnNodeTitleCommitted(const FText& NewText, ETextCommit::Type CommitType, UEdGraphNode* Node)
{
	// Node titles mirror the speaker name, which is edited in the details panel.
	// Nothing to write back here, but the graph still needs a repaint.
	if (GraphEditorWidget.IsValid())
	{
		GraphEditorWidget->NotifyGraphChanged();
	}
}

void FUMSEDialogueEditorToolkit::OnDocumentChanged(EUMSEDialogueChange Change, FUMSEBranchKey Key)
{
	if (!DialogueGraph)
	{
		return;
	}

	// Each case touches only what actually changed. Rebuilding the whole graph would
	// destroy and recreate every node widget, which reads as a blink.
	switch (Change)
	{
	case EUMSEDialogueChange::BranchAdded:
		DialogueGraph->CreateNodeForBranch(Key, /*bSelectNewNode*/ true);
		DialogueGraph->RefreshLinks();
		break;

	case EUMSEDialogueChange::BranchRemoved:
		if (bHasSelectedBranch && SelectedBranch == Key)
		{
			ClearDetails();
		}
		DialogueGraph->RemoveNodeForBranch(Key);
		DialogueGraph->RefreshLinks();
		break;

	case EUMSEDialogueChange::BranchModified:
		if (UUMSEDialogueGraphNode* Node = DialogueGraph->FindNodeForBranch(Key))
		{
			if (Node->ArePinsOutOfDate())
			{
				FUMSEDialogueGraphRebuildScope RebuildGuard(DialogueGraph);
				Node->SynchronizePins();
			}
			DialogueGraph->RefreshLinks();
		}
		break;

	case EUMSEDialogueChange::LinksChanged:
		// The wire the designer just dragged is already on screen - the document was
		// following the graph, not leading it - so touching the graph here would be
		// undoing and redoing the user's own edit. Only the verdict can have moved.
		OnRunValidation();
		return;

	case EUMSEDialogueChange::Reloaded:
	default:
		RebuildGraph();
		break;
	}

	if (GraphEditorWidget.IsValid())
	{
		GraphEditorWidget->NotifyGraphChanged();
	}

	OnRunValidation();
}

bool FUMSEDialogueEditorToolkit::IsBranchPropertyVisible(const FPropertyAndParent& PropertyAndParent) const
{
	if (!Document.IsValid())
	{
		return true;
	}

	const FUMSEDialogueFieldMap& Fields = Document->GetFields();
	const FProperty* Property = &PropertyAndParent.Property;

	// Compared by FProperty pointer rather than by name: these were resolved from
	// this exact struct, so there is no chance of matching a same-named field
	// belonging to something else.
	return Property != Fields.ReplyNextBranch && Property != Fields.TimeoutNextBranch;
}

bool FUMSEDialogueEditorToolkit::IsDialoguePropertyVisible(const FPropertyAndParent& PropertyAndParent) const
{
	if (!Document.IsValid())
	{
		return true;
	}

	// Branches are what the graph is for.
	const FProperty* Property = &PropertyAndParent.Property;
	if (Property == Document->GetFields().BranchesProp)
	{
		return false;
	}

	for (const FProperty* Parent : PropertyAndParent.ParentProperties)
	{
		if (Parent == Document->GetFields().BranchesProp)
		{
			return false;
		}
	}

	// Hide the runtime-populated references. Only top-level variables are checked, so
	// a nested member that happens to share a name is unaffected.
	if (PropertyAndParent.ParentProperties.Num() == 0)
	{
		const UStruct* Owner = Property->GetOwnerStruct();
		const FString Authored = Owner
			? Owner->GetAuthoredNameForField(Property)
			: Property->GetName();

		const FString Normalized = FUMSEDialogueFieldMap::NormalizeName(
			FUMSEDialogueFieldMap::StripGuidSuffix(Authored));

		for (const FString& Hidden : UUMSEDialogueEditorSettings::Get().HiddenDialogueProperties)
		{
			if (FUMSEDialogueFieldMap::NormalizeName(Hidden) == Normalized)
			{
				return false;
			}
		}
	}

	return true;
}

void FUMSEDialogueEditorToolkit::OnDialoguePropertyChanged(const FPropertyChangedEvent& PropertyChangedEvent)
{
	// These edits land directly on the CDO, so the Blueprint has to be told it
	// changed or the asset would never be marked dirty.
	if (Document.IsValid())
	{
		if (UBlueprint* DialogueBlueprint = Document->GetBlueprint())
		{
			FBlueprintEditorUtils::MarkBlueprintAsModified(DialogueBlueprint);
		}

		// Entry-node styling and pin labels can depend on dialogue-level values.
		if (GraphEditorWidget.IsValid())
		{
			GraphEditorWidget->NotifyGraphChanged();
		}
	}
}

void FUMSEDialogueEditorToolkit::RefreshDialoguePropertiesObject()
{
	if (!DialoguePropertiesView.IsValid())
	{
		return;
	}

	// Recompiling regenerates the class and its CDO, so the previously shown object
	// becomes stale and must be replaced.
	UObject* CDO = Document.IsValid() ? Document->GetDialogueCDO() : nullptr;
	DialoguePropertiesView->SetObject(CDO, /*bForceRefresh*/ true);
}

void FUMSEDialogueEditorToolkit::OnBranchPropertyChanged(const FPropertyChangedEvent& PropertyChangedEvent)
{
	if (!Document.IsValid())
	{
		return;
	}

	Document->MarkDirty();

	// Editing the details panel can change the reply count or the Dialogue Timeout,
	// either of which changes what pins the node should have.
	if (bHasSelectedBranch && DialogueGraph)
	{
		if (UUMSEDialogueGraphNode* Node = DialogueGraph->FindNodeForBranch(SelectedBranch))
		{
			if (Node->ArePinsOutOfDate())
			{
				FUMSEDialogueGraphRebuildScope RebuildGuard(DialogueGraph);
				Node->SynchronizePins();
				DialogueGraph->RefreshLinks();
			}
		}
	}

	if (GraphEditorWidget.IsValid())
	{
		GraphEditorWidget->NotifyGraphChanged();
	}

	OnRunValidation();
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

UUMSEDialogueGraphNode* FUMSEDialogueEditorToolkit::GetSingleSelectedNode() const
{
	if (!GraphEditorWidget.IsValid())
	{
		return nullptr;
	}

	const FGraphPanelSelectionSet Selection = GraphEditorWidget->GetSelectedNodes();
	if (Selection.Num() != 1)
	{
		return nullptr;
	}

	for (UObject* Object : Selection)
	{
		if (UUMSEDialogueGraphNode* Node = Cast<UUMSEDialogueGraphNode>(Object))
		{
			return Node;
		}
	}

	return nullptr;
}

void FUMSEDialogueEditorToolkit::DeleteSelectedNodes()
{
	if (!GraphEditorWidget.IsValid() || !Document.IsValid())
	{
		return;
	}

	const FGraphPanelSelectionSet Selection = GraphEditorWidget->GetSelectedNodes();
	if (Selection.Num() == 0)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DeleteBranches", "Delete Dialogue Branches"));

	TArray<FUMSEBranchKey> ToRemove;
	for (UObject* Object : Selection)
	{
		const UUMSEDialogueGraphNode* Node = Cast<UUMSEDialogueGraphNode>(Object);
		if (Node && Node->CanUserDeleteNode())
		{
			ToRemove.Add(Node->BranchKey);
		}
	}

	if (ToRemove.Num() == 0)
	{
		return;
	}

	// Capture where every node currently sits before any index shifts, so nothing
	// moves as a side effect of the delete.
	SyncNodePositionsToDocument();

	// Remove from the back so each removal cannot renumber a key still pending.
	ToRemove.Sort([](const FUMSEBranchKey& A, const FUMSEBranchKey& B)
	{
		return A.Index > B.Index;
	});

	TGuardValue<bool> StructureGuard(bStructureChanging, true);

	// Release the details view first. It holds a shared reference to the branch's
	// FStructOnScope, and once the branch leaves the document those contents are no
	// longer reported to the GC.
	ClearDetails();

	GraphEditorWidget->ClearSelectionSet();

	// Each removal is handled incrementally as it is broadcast, so only the deleted
	// node's widget goes away and the rest stay live.
	for (const FUMSEBranchKey& Key : ToRemove)
	{
		Document->RemoveBranch(Key);
	}
}

bool FUMSEDialogueEditorToolkit::CanDeleteNodes() const
{
	if (!GraphEditorWidget.IsValid())
	{
		return false;
	}

	for (UObject* Object : GraphEditorWidget->GetSelectedNodes())
	{
		const UUMSEDialogueGraphNode* Node = Cast<UUMSEDialogueGraphNode>(Object);
		if (Node && Node->CanUserDeleteNode())
		{
			return true;
		}
	}

	return false;
}

void FUMSEDialogueEditorToolkit::DuplicateSelectedNodes()
{
	if (!GraphEditorWidget.IsValid() || !Document.IsValid())
	{
		return;
	}

	const FGraphPanelSelectionSet Selection = GraphEditorWidget->GetSelectedNodes();
	if (Selection.Num() == 0)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DuplicateBranches", "Duplicate Dialogue Branches"));

	SyncNodePositionsToDocument();
	TGuardValue<bool> StructureGuard(bStructureChanging, true);

	// Offset copies so they do not land exactly on top of the originals.
	static const FVector2D DuplicateOffset(48.0f, 48.0f);

	// Snapshot the source keys: duplicating appends, and the selection set would
	// otherwise grow while being iterated.
	TArray<FUMSEBranchKey> SourceKeys;
	for (UObject* Object : Selection)
	{
		if (const UUMSEDialogueGraphNode* Node = Cast<UUMSEDialogueGraphNode>(Object))
		{
			SourceKeys.Add(Node->BranchKey);
		}
	}

	for (const FUMSEBranchKey& SourceKey : SourceKeys)
	{
		Document->DuplicateBranch(SourceKey, Document->GetGraphPosition(SourceKey) + DuplicateOffset);
	}
}

bool FUMSEDialogueEditorToolkit::CanDuplicateNodes() const
{
	return GraphEditorWidget.IsValid() && GraphEditorWidget->GetSelectedNodes().Num() > 0;
}

void FUMSEDialogueEditorToolkit::SelectAllNodes()
{
	if (GraphEditorWidget.IsValid())
	{
		GraphEditorWidget->SelectAllNodes();
	}
}

void FUMSEDialogueEditorToolkit::OnAutoLayout()
{
	if (!Document.IsValid())
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("AutoLayoutTransaction", "Auto Layout Dialogue"));

	Document->AutoLayout();

	if (DialogueGraph)
	{
		FUMSEDialogueGraphRebuildScope RebuildGuard(DialogueGraph);
		for (UEdGraphNode* Node : DialogueGraph->Nodes)
		{
			if (UUMSEDialogueGraphNode* DialogueNode = Cast<UUMSEDialogueGraphNode>(Node))
			{
				DialogueNode->PullPositionFromDocument();
			}
		}
	}

	if (GraphEditorWidget.IsValid())
	{
		GraphEditorWidget->NotifyGraphChanged();
		GraphEditorWidget->ZoomToFit(/*bOnlySelection*/ false);
	}
}

void FUMSEDialogueEditorToolkit::OnRunValidation()
{
	if (!Document.IsValid())
	{
		return;
	}

	TArray<FUMSEDialogueIssue> Issues;
	Document->Validate(Issues);

	ValidationIssues.Reset(Issues.Num());
	for (const FUMSEDialogueIssue& Issue : Issues)
	{
		ValidationIssues.Add(MakeShared<FUMSEDialogueIssue>(Issue));
	}

	if (ValidationListView.IsValid())
	{
		ValidationListView->RequestListRefresh();
	}

	PushIssuesToNodes(Issues);
}

void FUMSEDialogueEditorToolkit::PushIssuesToNodes(const TArray<FUMSEDialogueIssue>& Issues)
{
	if (!DialogueGraph)
	{
		return;
	}

	// Collect per branch: the worst severity wins the colour, and every message for
	// that branch is shown together.
	struct FNodeMessage
	{
		EUMSEDialogueIssueSeverity Severity = EUMSEDialogueIssueSeverity::Info;
		TArray<FString> Lines;
	};

	TMap<FUMSEBranchKey, FNodeMessage> ByBranch;

	for (const FUMSEDialogueIssue& Issue : Issues)
	{
		FNodeMessage& Message = ByBranch.FindOrAdd(Issue.Branch);
		if (static_cast<uint8>(Issue.Severity) > static_cast<uint8>(Message.Severity))
		{
			Message.Severity = Issue.Severity;
		}
		Message.Lines.Add(Issue.Message.ToString());
	}

	for (UEdGraphNode* Node : DialogueGraph->Nodes)
	{
		UUMSEDialogueGraphNode* DialogueNode = Cast<UUMSEDialogueGraphNode>(Node);
		if (!DialogueNode)
		{
			continue;
		}

		if (const FNodeMessage* Message = ByBranch.Find(DialogueNode->BranchKey))
		{
			// EMessageSeverity counts down: lower values are more severe.
			int32 Severity = EMessageSeverity::Info;
			switch (Message->Severity)
			{
			case EUMSEDialogueIssueSeverity::Error:   Severity = EMessageSeverity::Error; break;
			case EUMSEDialogueIssueSeverity::Warning: Severity = EMessageSeverity::Warning; break;
			default:                                  Severity = EMessageSeverity::Info; break;
			}

			DialogueNode->bHasCompilerMessage = true;
			DialogueNode->ErrorType = Severity;
			DialogueNode->ErrorMsg = FString::Join(Message->Lines, TEXT("\n"));
		}
		else
		{
			DialogueNode->bHasCompilerMessage = false;
			DialogueNode->ErrorType = EMessageSeverity::Info;
			DialogueNode->ErrorMsg.Reset();
		}
	}
}

void FUMSEDialogueEditorToolkit::OnShowDialogueProperties()
{
	if (const TSharedPtr<FTabManager> Manager = GetTabManager())
	{
		Manager->TryInvokeTab(PropertiesTabId);
	}
}

void FUMSEDialogueEditorToolkit::OnOpenBlueprintEditor()
{
	if (!Document.IsValid())
	{
		return;
	}

	UBlueprint* DialogueBlueprint = Document->GetBlueprint();
	if (!DialogueBlueprint)
	{
		return;
	}

	FBlueprintEditorModule& BlueprintEditorModule =
		FModuleManager::LoadModuleChecked<FBlueprintEditorModule>("Kismet");

	BlueprintEditorModule.CreateBlueprintEditor(
		EToolkitMode::Standalone, TSharedPtr<IToolkitHost>(), DialogueBlueprint, /*bShouldOpenInDefaultsMode*/ false);
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

bool FUMSEDialogueEditorToolkit::HandlePositionSyncTick(float DeltaTime)
{
	SyncNodePositionsToDocument();
	return true;
}

void FUMSEDialogueEditorToolkit::SyncNodePositionsToDocument()
{
	if (!Document.IsValid() || !DialogueGraph)
	{
		return;
	}

	// Never write positions while the branch array is being restructured: the nodes
	// on screen still hold pre-removal indices, so every write would land on the
	// wrong branch and shuffle the layout.
	if (bStructureChanging)
	{
		return;
	}

	for (UEdGraphNode* Node : DialogueGraph->Nodes)
	{
		UUMSEDialogueGraphNode* DialogueNode = Cast<UUMSEDialogueGraphNode>(Node);
		if (!DialogueNode)
		{
			continue;
		}

		const FVector2D Stored = Document->GetGraphPosition(DialogueNode->BranchKey);
		const FVector2D Current(DialogueNode->NodePosX, DialogueNode->NodePosY);

		// Only write on a real change, otherwise the poll would mark the document
		// dirty every quarter second.
		if (!Stored.Equals(Current, 0.5))
		{
			Document->SetGraphPosition(DialogueNode->BranchKey, Current);
		}
	}
}

void FUMSEDialogueEditorToolkit::RebuildGraph()
{
	if (!DialogueGraph)
	{
		return;
	}

	const bool bHadSelection = bHasSelectedBranch;
	const FUMSEBranchKey PreviousSelection = SelectedBranch;

	DialogueGraph->RebuildFromDocument();

	if (GraphEditorWidget.IsValid())
	{
		GraphEditorWidget->ClearSelectionSet();

		if (bHadSelection && Document.IsValid() && Document->HasBranch(PreviousSelection))
		{
			if (UUMSEDialogueGraphNode* Node = DialogueGraph->FindNodeForBranch(PreviousSelection))
			{
				GraphEditorWidget->SetNodeSelection(Node, true);
			}
		}
		else
		{
			ClearDetails();
		}

		GraphEditorWidget->NotifyGraphChanged();
	}
}

void FUMSEDialogueEditorToolkit::FocusOnBranch(const FUMSEBranchKey& Key)
{
	if (!DialogueGraph || !GraphEditorWidget.IsValid())
	{
		return;
	}

	if (UUMSEDialogueGraphNode* Node = DialogueGraph->FindNodeForBranch(Key))
	{
		GraphEditorWidget->ClearSelectionSet();
		GraphEditorWidget->SetNodeSelection(Node, true);
		GraphEditorWidget->ZoomToFit(/*bOnlySelection*/ true);
	}
}

void FUMSEDialogueEditorToolkit::ShowBranchInDetails(const FUMSEBranchKey& Key)
{
	SelectedBranch = Key;
	bHasSelectedBranch = true;

	if (StructureDetailsView.IsValid() && Document.IsValid())
	{
		// The details view edits the document's own memory directly, so property
		// changes need no copy-back step.
		StructureDetailsView->SetStructureData(Document->GetBranchStruct(Key));
	}
}

void FUMSEDialogueEditorToolkit::ClearDetails()
{
	bHasSelectedBranch = false;

	if (StructureDetailsView.IsValid())
	{
		StructureDetailsView->SetStructureData(nullptr);
	}
}

#undef LOCTEXT_NAMESPACE

#include "SVRoidImportDialog.h"
#include "SVRoidPreviewViewport.h"
#include "VRoidImportSession.h"

#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Framework/Application/SlateApplication.h"
#include "EditorStyleSet.h"
#include "PropertyCustomizationHelpers.h"
#include "AssetThumbnail.h"
#include "Interfaces/IMainFrameModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/Material.h"
#include "Misc/MessageDialog.h"

#define LOCTEXT_NAMESPACE "VRoidImportDialog"

namespace
{
	const FString MainGroupLabel = TEXT("(Main mesh)");
	const FString AllLabel = TEXT("Everything");

	FString SanitizeGroupName(const FString& In)
	{
		FString Out;
		for (TCHAR C : In.TrimStartAndEnd())
		{
			Out.AppendChar(FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('-') ? C : TEXT('_'));
		}
		return Out;
	}
}

bool SVRoidImportDialog::ShowModal(const TSharedPtr<FVRoidImportSession>& Session, const FString& Title)
{
	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(FText::FromString(Title))
		.ClientSize(FVector2D(1400.f, 840.f))
		.SupportsMinimize(false)
		.SupportsMaximize(true)
		.SizingRule(ESizingRule::UserSized);

	TSharedPtr<SVRoidImportDialog> Dialog;
	Window->SetContent(SAssignNew(Dialog, SVRoidImportDialog).Session(Session).ParentWindow(Window));

	TSharedPtr<SWindow> Parent;
	if (FModuleManager::Get().IsModuleLoaded(TEXT("MainFrame")))
	{
		IMainFrameModule& MainFrame = FModuleManager::LoadModuleChecked<IMainFrameModule>(TEXT("MainFrame"));
		Parent = MainFrame.GetParentWindow();
	}
	FSlateApplication::Get().AddModalWindow(Window, Parent, false);
	return Dialog.IsValid() && Dialog->IsConfirmed();
}

void SVRoidImportDialog::Construct(const FArguments& InArgs)
{
	Session = InArgs._Session;
	ParentWindow = InArgs._ParentWindow;
	ThumbnailPool = MakeShareable(new FAssetThumbnailPool(64));

	for (int32 i = 0; i < Session->Build.Slots.Num(); ++i)
	{
		FSlotItemPtr Item = MakeShared<FSlotItem>();
		Item->SlotIndex = i;
		SlotItems.Add(Item);
	}
	RebuildGroupOptions();
	PreviewSelection = PreviewOptions[0];

	const FSlateFontInfo HeaderFont = FEditorStyle::GetFontStyle(TEXT("DetailsView.CategoryFontStyle"));

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FEditorStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(6.f)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Horizontal)

				// ---------------------------------------------------------- Preview
				+ SSplitter::Slot()
				.Value(0.52f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2.f, 2.f, 2.f, 6.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.f, 0.f, 8.f, 0.f)
						[
							SNew(STextBlock).Text(LOCTEXT("PreviewShow", "Preview:"))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SAssignNew(PreviewCombo, SComboBox<TSharedPtr<FString>>)
							.OptionsSource(&PreviewOptions)
							.OnGenerateWidget(this, &SVRoidImportDialog::MakeOptionWidget)
							.OnSelectionChanged_Lambda([this](TSharedPtr<FString> Option, ESelectInfo::Type)
							{
								if (Option.IsValid())
								{
									PreviewSelection = Option;
									ApplyPreviewFilter();
								}
							})
							[
								SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(PreviewSelection.IsValid() ? *PreviewSelection : AllLabel); })
							]
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						.VAlign(VAlign_Center)
						.Padding(12.f, 0.f)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("PreviewHelp", "Pick a group to see which parts will be split off (other parts are ghosted). LMB/RMB drag to orbit, wheel to zoom."))
							.AutoWrapText(true)
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						]
					]
					+ SVerticalBox::Slot()
					.FillHeight(1.f)
					[
						SAssignNew(Viewport, SVRoidPreviewViewport)
					]
				]

				// ---------------------------------------------------------- Options
				+ SSplitter::Slot()
				.Value(0.48f)
				[
					SNew(SVerticalBox)

					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 2.f)
					[
						SNew(STextBlock).Text(this, &SVRoidImportDialog::GetInfoText).AutoWrapText(true)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 2.f)
					[
						SNew(STextBlock)
						.Text(this, &SVRoidImportDialog::GetWarningText)
						.AutoWrapText(true)
						.ColorAndOpacity(FLinearColor(1.f, 0.75f, 0.2f))
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 10.f, 6.f, 2.f)
					[
						SNew(STextBlock).Text(LOCTEXT("SlotsHeader", "Material slots")).Font(HeaderFont)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 2.f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("SlotsHelp", "Choose the parent material of each generated material instance and, optionally, the group the slot is split into. Changes are shown live in the preview."))
						.AutoWrapText(true)
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 4.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(0.30f)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock).Text(LOCTEXT("SetAll", "Set parent for all slots:"))
						]
						+ SHorizontalBox::Slot()
						.FillWidth(0.70f)
						[
							SNew(SObjectPropertyEntryBox)
							.AllowedClass(UMaterialInterface::StaticClass())
							.ObjectPath_Lambda([this]() { return AllParentPath; })
							.OnObjectChanged_Lambda([this](const FAssetData& Asset)
							{
								UMaterialInterface* Parent = Cast<UMaterialInterface>(Asset.GetAsset());
								AllParentPath = Parent ? Parent->GetPathName() : FString();
								if (Parent)
								{
									SetAllParents(Parent);
								}
							})
							.ThumbnailPool(ThumbnailPool)
							.AllowClear(false)
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 4.f, 6.f, 0.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(0.30f)[SNew(STextBlock).Text(LOCTEXT("ColSlot", "Slot")).ColorAndOpacity(FSlateColor::UseSubduedForeground())]
						+ SHorizontalBox::Slot().FillWidth(0.45f)[SNew(STextBlock).Text(LOCTEXT("ColParent", "Parent material")).ColorAndOpacity(FSlateColor::UseSubduedForeground())]
						+ SHorizontalBox::Slot().FillWidth(0.25f)[SNew(STextBlock).Text(LOCTEXT("ColGroup", "Group")).ColorAndOpacity(FSlateColor::UseSubduedForeground())]
					]
					+ SVerticalBox::Slot()
					.FillHeight(1.f)
					.Padding(2.f)
					[
						SNew(SBorder)
						.BorderImage(FEditorStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						[
							SAssignNew(SlotList, SListView<FSlotItemPtr>)
							.ListItemsSource(&SlotItems)
							.SelectionMode(ESelectionMode::None)
							.OnGenerateRow(this, &SVRoidImportDialog::GenerateSlotRow)
						]
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 10.f, 6.f, 2.f)
					[
						SNew(STextBlock).Text(LOCTEXT("GroupsHeader", "Groups (split meshes)")).Font(HeaderFont)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 2.f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("GroupsHelp", "Every group becomes its own skeletal mesh named <Model>_<Group> containing the slots assigned to it (e.g. a group \"Armor\" with the two armor materials)."))
						.AutoWrapText(true)
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 4.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						[
							SAssignNew(NewGroupText, SEditableTextBox)
							.HintText(LOCTEXT("GroupHint", "New group name, e.g. Armor"))
							.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type Type)
							{
								if (Type == ETextCommit::OnEnter) OnAddGroup();
							})
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(4.f, 0.f, 0.f, 0.f)
						[
							SNew(SButton)
							.Text(LOCTEXT("AddGroup", "Add Group"))
							.OnClicked(this, &SVRoidImportDialog::OnAddGroup)
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.MaxHeight(160.f)
					.Padding(6.f, 2.f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SAssignNew(GroupListBox, SVerticalBox)
						]
					]
				]
			]

			// -------------------------------------------------------------- Buttons
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.f, 8.f, 0.f, 0.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				[
					SNullWidget::NullWidget
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.f, 0.f)
				[
					SNew(SButton)
					.ButtonStyle(FEditorStyle::Get(), TEXT("FlatButton.Success"))
					.ContentPadding(FMargin(16.f, 4.f))
					.OnClicked(this, &SVRoidImportDialog::OnImport)
					[
						SNew(STextBlock).Text(LOCTEXT("Import", "Import")).ColorAndOpacity(FLinearColor::White)
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.f, 0.f)
				[
					SNew(SButton)
					.ContentPadding(FMargin(16.f, 4.f))
					.Text(LOCTEXT("Cancel", "Cancel"))
					.OnClicked(this, &SVRoidImportDialog::OnCancel)
				]
			]
		]
	];

	RefreshGroupList();
	Viewport->SetPreviewMesh(Session->PreviewMesh);
	ApplyPreviewFilter();
}

TSharedRef<SWidget> SVRoidImportDialog::MakeOptionWidget(TSharedPtr<FString> Option) const
{
	return SNew(STextBlock).Text(FText::FromString(Option.IsValid() ? *Option : FString()));
}

TSharedRef<ITableRow> SVRoidImportDialog::GenerateSlotRow(FSlotItemPtr Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	const int32 SlotIndex = Item->SlotIndex;
	const FVRMMaterial& Info = Session->GetSlotMaterialInfo(SlotIndex);
	const FString Mode = Info.AlphaMode == EVRMAlphaMode::Blend ? TEXT("Translucent") : (Info.AlphaMode == EVRMAlphaMode::Mask ? TEXT("Masked") : TEXT("Opaque"));
	const FText Tooltip = FText::FromString(FString::Printf(TEXT("%s\n%s%s%s"), *Info.Name, *Mode,
		Info.bDoubleSided ? TEXT(", two sided") : TEXT(""), Info.bMToon ? TEXT(", MToon") : (Info.bUnlit ? TEXT(", unlit") : TEXT(""))));

	return SNew(STableRow<FSlotItemPtr>, OwnerTable)
		.Padding(FMargin(2.f, 3.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.30f)
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f)
			[
				SNew(STextBlock)
				.Text(FText::FromName(Session->Build.Slots[SlotIndex].SlotName))
				.ToolTipText(Tooltip)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.45f)
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f)
			[
				SNew(SObjectPropertyEntryBox)
				.AllowedClass(UMaterialInterface::StaticClass())
				.ObjectPath_Lambda([this, SlotIndex]()
				{
					UMaterialInterface* Parent = Session->SlotParents.IsValidIndex(SlotIndex) ? Session->SlotParents[SlotIndex] : nullptr;
					return Parent ? Parent->GetPathName() : FString();
				})
				.OnObjectChanged_Lambda([this, SlotIndex](const FAssetData& Asset)
				{
					SetSlotParent(SlotIndex, Cast<UMaterialInterface>(Asset.GetAsset()));
				})
				.ThumbnailPool(ThumbnailPool)
				.AllowClear(false)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.25f)
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f)
			[
				SNew(SComboBox<TSharedPtr<FString>>)
				.OptionsSource(&GroupOptions)
				.OnGenerateWidget(this, &SVRoidImportDialog::MakeOptionWidget)
				.OnSelectionChanged_Lambda([this, SlotIndex](TSharedPtr<FString> Option, ESelectInfo::Type)
				{
					if (Option.IsValid())
					{
						SetSlotGroup(SlotIndex, *Option == MainGroupLabel ? FString() : *Option);
					}
				})
				[
					SNew(STextBlock).Text_Lambda([this, SlotIndex]()
					{
						const FString& Group = Session->SlotGroups[SlotIndex];
						return FText::FromString(Group.IsEmpty() ? MainGroupLabel : Group);
					})
				]
			]
		];
}

FText SVRoidImportDialog::GetInfoText() const
{
	const FVRoidImportBuild& B = Session->Build;
	int32 Joints = 0;
	for (const FVRMSpringRaw& S : B.Model.Springs) Joints += S.Joints.Num();
	const FString Base = Session->bEstablishesBase
		? FString::Printf(TEXT("First import: this model also establishes the VRoid base (SKEL_VRoid_Base / SK_VRoid_Base in %s). It still gets its own skeleton SKEL_%s."), *Session->BaseFolder, *B.ModelName)
		: FString::Printf(TEXT("Own skeleton SKEL_%s; inherits the bone rotations of animations made for %s (no stretching to the base's proportions)."), *B.ModelName, *Session->BaseSkeletonPath);
	return FText::FromString(FString::Printf(
		TEXT("%s  (VRM %s)%s\n%d bones, %d material slots, %d morph targets, %d spring chains / %d joints, %d colliders, %d expressions.\n%s"),
		*B.ModelName, B.Model.SpecVersion >= 1 ? TEXT("1.0") : TEXT("0.x"),
		B.Model.Title.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" - \"%s\"%s"), *B.Model.Title, B.Model.Author.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" by %s"), *B.Model.Author)),
		B.Bones.Num(), B.Slots.Num(), B.Morphs.Num(), B.Model.Springs.Num(), Joints, B.Model.Colliders.Num(), B.Model.Expressions.Num(), *Base));
}

FText SVRoidImportDialog::GetWarningText() const
{
	if (Session->Build.Warnings.Num() == 0)
	{
		return FText::GetEmpty();
	}
	return FText::FromString(FString::Join(Session->Build.Warnings, TEXT("\n")));
}

void SVRoidImportDialog::SetSlotParent(int32 SlotIndex, UMaterialInterface* Parent)
{
	if (!Parent || !Session->SlotParents.IsValidIndex(SlotIndex))
	{
		return;
	}
	Session->SlotParents[SlotIndex] = Parent;
	Session->UpdatePreviewMaterial(SlotIndex);
	ApplyPreviewFilter();
}

void SVRoidImportDialog::SetAllParents(UMaterialInterface* Parent)
{
	for (int32 i = 0; i < Session->SlotParents.Num(); ++i)
	{
		Session->SlotParents[i] = Parent;
		Session->UpdatePreviewMaterial(i);
	}
	ApplyPreviewFilter();
}

void SVRoidImportDialog::SetSlotGroup(int32 SlotIndex, const FString& Group)
{
	if (!Session->SlotGroups.IsValidIndex(SlotIndex))
	{
		return;
	}
	Session->SlotGroups[SlotIndex] = Group;
	RefreshGroupList();
	ApplyPreviewFilter();
}

FReply SVRoidImportDialog::OnAddGroup()
{
	const FString Name = SanitizeGroupName(NewGroupText->GetText().ToString());
	if (Name.IsEmpty() || Name == MainGroupLabel || Name == AllLabel)
	{
		return FReply::Handled();
	}
	if (!Session->Groups.ContainsByPredicate([&Name](const FString& G) { return G.Equals(Name, ESearchCase::IgnoreCase); }))
	{
		Session->Groups.Add(Name);
		RebuildGroupOptions();
		RefreshGroupList();
	}
	NewGroupText->SetText(FText::GetEmpty());
	return FReply::Handled();
}

void SVRoidImportDialog::RemoveGroup(FString Group)
{
	Session->Groups.Remove(Group);
	for (FString& SlotGroup : Session->SlotGroups)
	{
		if (SlotGroup == Group) SlotGroup.Empty();
	}
	RebuildGroupOptions();
	RefreshGroupList();
	ApplyPreviewFilter();
}

void SVRoidImportDialog::RebuildGroupOptions()
{
	const FString PreviousPreview = PreviewSelection.IsValid() ? *PreviewSelection : AllLabel;

	GroupOptions.Reset();
	GroupOptions.Add(MakeShared<FString>(MainGroupLabel));
	PreviewOptions.Reset();
	PreviewOptions.Add(MakeShared<FString>(AllLabel));
	PreviewOptions.Add(MakeShared<FString>(MainGroupLabel));
	for (const FString& G : Session->Groups)
	{
		GroupOptions.Add(MakeShared<FString>(G));
		PreviewOptions.Add(MakeShared<FString>(G));
	}

	PreviewSelection = PreviewOptions[0];
	for (const TSharedPtr<FString>& Option : PreviewOptions)
	{
		if (*Option == PreviousPreview) PreviewSelection = Option;
	}

	if (PreviewCombo.IsValid())
	{
		PreviewCombo->RefreshOptions();
	}
	if (SlotList.IsValid())
	{
		SlotList->RebuildList();
	}
}

void SVRoidImportDialog::RefreshGroupList()
{
	if (!GroupListBox.IsValid())
	{
		return;
	}
	GroupListBox->ClearChildren();
	if (Session->Groups.Num() == 0)
	{
		GroupListBox->AddSlot()
		.AutoHeight()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("NoGroups", "No groups: the whole model is imported as one skeletal mesh."))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
		return;
	}
	for (const FString& Group : Session->Groups)
	{
		const int32 Count = Session->GetSlotsOfGroup(Group).Num();
		GroupListBox->AddSlot()
		.AutoHeight()
		.Padding(0.f, 1.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("%s_%s   (%d slot%s)"),
					*Session->Build.ModelName, *Group, Count, Count == 1 ? TEXT("") : TEXT("s"))))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("RemoveGroup", "Remove"))
				.OnClicked_Lambda([this, Group]() { RemoveGroup(Group); return FReply::Handled(); })
			]
		];
	}
}

void SVRoidImportDialog::ApplyPreviewFilter()
{
	if (!Viewport.IsValid() || !Viewport->GetPreviewComponent())
	{
		return;
	}
	USkeletalMeshComponent* Component = Viewport->GetPreviewComponent();
	const FString Filter = PreviewSelection.IsValid() ? *PreviewSelection : AllLabel;
	for (int32 i = 0; i < Session->PreviewMaterials.Num(); ++i)
	{
		const FString& Group = Session->SlotGroups[i];
		const bool bVisible = Filter == AllLabel || (Filter == MainGroupLabel ? Group.IsEmpty() : Group == Filter);
		UMaterialInterface* Material = bVisible ? (UMaterialInterface*)Session->PreviewMaterials[i] : (UMaterialInterface*)Session->GhostMaterial;
		Component->SetMaterial(i, Material);
	}
	Component->MarkRenderStateDirty();
}

FReply SVRoidImportDialog::OnImport()
{
	// Every group needs at least one slot, and the model cannot be split into nothing.
	TArray<FString> EmptyGroups;
	for (const FString& Group : Session->Groups)
	{
		if (Session->GetSlotsOfGroup(Group).Num() == 0) EmptyGroups.Add(Group);
	}
	if (EmptyGroups.Num() > 0)
	{
		const EAppReturnType::Type Answer = FMessageDialog::Open(EAppMsgType::OkCancel, FText::FromString(FString::Printf(
			TEXT("These groups have no material slots and will be skipped:\n%s"), *FString::Join(EmptyGroups, TEXT(", ")))));
		if (Answer != EAppReturnType::Ok)
		{
			return FReply::Handled();
		}
	}

	bConfirmed = true;
	if (TSharedPtr<SWindow> Window = ParentWindow.Pin())
	{
		Window->RequestDestroyWindow();
	}
	return FReply::Handled();
}

FReply SVRoidImportDialog::OnCancel()
{
	bConfirmed = false;
	if (TSharedPtr<SWindow> Window = ParentWindow.Pin())
	{
		Window->RequestDestroyWindow();
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE

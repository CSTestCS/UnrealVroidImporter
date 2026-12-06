// VRoid Importer - import dialog: live preview, per-slot parent material and mesh grouping.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Input/SComboBox.h"

class FVRoidImportSession;
class SVRoidPreviewViewport;
class SEditableTextBox;
class SVerticalBox;
class SWindow;
class FAssetThumbnailPool;
class UMaterialInterface;
struct FAssetData;

class SVRoidImportDialog : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVRoidImportDialog) {}
		SLATE_ARGUMENT(TSharedPtr<FVRoidImportSession>, Session)
		SLATE_ARGUMENT(TSharedPtr<SWindow>, ParentWindow)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	bool IsConfirmed() const { return bConfirmed; }

	/** Shows the dialog modally. Returns true if the user pressed Import. */
	static bool ShowModal(const TSharedPtr<FVRoidImportSession>& Session, const FString& Title);

private:
	struct FSlotItem
	{
		int32 SlotIndex = INDEX_NONE;
	};
	typedef TSharedPtr<FSlotItem> FSlotItemPtr;

	TSharedRef<ITableRow> GenerateSlotRow(FSlotItemPtr Item, const TSharedRef<STableViewBase>& OwnerTable);
	TSharedRef<SWidget> MakeOptionWidget(TSharedPtr<FString> Option) const;
	FText GetInfoText() const;
	FText GetWarningText() const;

	void SetSlotParent(int32 SlotIndex, UMaterialInterface* Parent);
	void SetAllParents(UMaterialInterface* Parent);
	void SetSlotGroup(int32 SlotIndex, const FString& Group);

	FReply OnAddGroup();
	void RemoveGroup(FString Group);
	void RebuildGroupOptions();
	void RefreshGroupList();
	void ApplyPreviewFilter();

	FReply OnImport();
	FReply OnCancel();

	TSharedPtr<FVRoidImportSession> Session;
	TWeakPtr<SWindow> ParentWindow;
	bool bConfirmed = false;

	TArray<FSlotItemPtr> SlotItems;
	TSharedPtr<SListView<FSlotItemPtr>> SlotList;
	TArray<TSharedPtr<FString>> GroupOptions;
	TArray<TSharedPtr<FString>> PreviewOptions;
	TSharedPtr<FString> PreviewSelection;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> PreviewCombo;
	TSharedPtr<SEditableTextBox> NewGroupText;
	TSharedPtr<SVerticalBox> GroupListBox;
	TSharedPtr<SVRoidPreviewViewport> Viewport;
	TSharedPtr<FAssetThumbnailPool> ThumbnailPool;
	FString AllParentPath;
};

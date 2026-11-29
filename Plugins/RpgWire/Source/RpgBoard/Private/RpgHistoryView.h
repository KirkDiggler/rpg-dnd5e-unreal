#pragma once
#include "Widgets/SCompoundWidget.h"
#include "UObject/StrongObjectPtr.h"
#include "RpgPlay.h"

class SScrollBox;
class SVerticalBox;
class SButton;
class APlayerController;

// The view owns selection and focus; the seat owns the story. No RPC or record lookup here.
class SRpgHistoryView final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SRpgHistoryView) {} SLATE_END_ARGS()
    void Construct(const FArguments&, APlayerController* Owner);
    void Sync(TSharedPtr<const TArray<FRpgStoryEntry>> Source, const TArray<FString>& Record, bool DebugAllowed);
    void Open(int32 Entry);
    bool CloseReader();
    int32 SelectedEntry() const { return Selected; }
    int32 PreviewCount() const { return Recent.Num(); }
    void LogPreview() const;
    bool IsReaderOpen() const { return bOpen; }
    FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent&) override;
private:
    TWeakObjectPtr<APlayerController> Owner;
    TStrongObjectPtr<UClass> CueClass;
    TSharedPtr<SVerticalBox> Body;
    TSharedPtr<SScrollBox> List;
    TSharedPtr<SButton> Toggle, Close;
    TArray<int32> Recent; // newest first, append indices in this seat's story
    TSharedPtr<const TArray<FRpgStoryEntry>> Source;
    TArray<FString> DebugLines;
    int32 Count = 0, Selected = INDEX_NONE;
    bool bOpen = false, bDebugAllowed = false, bDebug = false;
    void Rebuild();
    void AddEntry(int32 Index);
    TSharedRef<SWidget> Cue(const FRpgStoryEntry& Entry);
};

#pragma once
#include "Widgets/SCompoundWidget.h"
#include "RpgPlay.h"

class SScrollBox;
class SBox;
class SVerticalBox;
class SButton;

// The view owns selection and focus; the seat owns the story. No RPC or record lookup here.
class SRpgHistoryView final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SRpgHistoryView) {} SLATE_END_ARGS()
    void Construct(const FArguments&);
    void Sync(TSharedPtr<const TArray<FRpgStoryEntry>> Source, const TArray<FString>& Record, bool DebugAllowed, const TSet<FString>& Offers = {});
    TFunction<void(const FString&)> OnReply;
    void Open(int32 Entry);
    void Tick(const FGeometry&, double Now, float Delta) override;
    bool CloseReader();
    int32 SelectedEntry() const { return Selected; }
    int32 PreviewCount() const { return DisplayedCues.Num(); }
    void LogPreview() const;
    bool IsReaderOpen() const { return bOpen; }
    FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent&) override;
private:
    TSharedPtr<SVerticalBox> Body;
    TSet<FString> ReplyMembers;
    struct FSpeechRow
    {
        int32 Index = INDEX_NONE;
        float ReadTimeLeft = 8.f;
        bool bHovered = false;
        TSharedPtr<SWidget> Widget;
        TSharedPtr<SButton> Reply;
    };
    TArray<TSharedPtr<FSpeechRow>> SpeechRows;
    TSharedPtr<SVerticalBox> SpeechList;
    TSharedPtr<SBox> SpeechBox; // separate from the rebuilt recent shortcuts
    void RefreshReply();
    void AppendSpeech(int32 Index);
    void PruneSpeech();
    void ClearSpeech();
    TSharedPtr<SScrollBox> List;
    TSharedPtr<SButton> Toggle, Close;
    TArray<int32> Recent; // newest first, append indices in this seat's story
    TArray<int32> DisplayedCues; // compact widgets built from Recent, not pending arrivals
    TSharedPtr<const TArray<FRpgStoryEntry>> Source;
    TArray<FString> DebugLines;
    int32 Count = 0, Selected = INDEX_NONE;
    bool bOpen = false, bDebugAllowed = false, bDebug = false, bShowAll = false;
    bool bCueHovered = false, bRebuildPending = false;
    uint64 CueGeneration = 0;
    int32 VisibleCount = 0;
    bool ProtectsCompactLayout() const;
    void RenderEntries();
    void Rebuild();
    void AddEntry(int32 Index);
    TSharedRef<SWidget> Cue(const FRpgStoryEntry& Entry);
};

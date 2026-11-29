#pragma once

#include "CoreMinimal.h"
#include "RpgPlay.h"
#include "RpgLobbyModel.generated.h"

enum class ERpgLobbyScreen { Characters, Draft, Entry, Party };
struct FRpgLobbyOption { FString Ref, Name; };
struct FRpgLobbyCharacter { FString Id, Name, Class, Race; int32 Level = 0; };
struct FRpgLobbyMember { FString Player, Character, Name; bool bHost = false, bReady = false, bConnected = false; };
struct FRpgLobbyDungeon { FString Key, Name; };
struct FRpgLobbyDraft
{
    FString Id, Name, Race, Class, Background;
    TArray<FString> Missing;
    TArray<FRpgLobbyOption> Races, Classes, Backgrounds;
    bool bValidationKnown = false;
};
struct FRpgLobbyModel
{
    ERpgLobbyScreen Screen = ERpgLobbyScreen::Characters;
    TArray<FRpgLobbyCharacter> Characters;
    FRpgLobbyDraft Draft;
    FString LobbyId, Code, Host, Player, ChosenDungeon, Error, ResumeSession, SelectedCharacter;
    TArray<FRpgLobbyMember> Members;
    TArray<FRpgLobbyDungeon> Dungeons;
    bool bBusy = false;
    bool bStreaming = false;

    FString StartRefusal() const;
    TArray<FString> DraftFields() const;
};

UCLASS()
class RPGBOARD_API URpgLobby final : public UObject
{
    GENERATED_BODY()
public:
    static URpgLobby* Create(UObject* Outer, FRpgTarget Target);
    const FRpgLobbyModel& Model() const { return State; }
    TFunction<void(const FRpgLobbyModel&)> OnLobby;
    TFunction<void(const FRpgTarget&)> OnSeat;
    void RefreshCharacters();
    void BeginCreate();
    void SetDraftName(FString Value);
    void SetDraftRace(FString Value);
    void SetDraftClass(FString Value);
    void SetDraftBackground(FString Value);
    void ValidateDraft();
    void FinalizeDraft();
    void PlayCharacter(FString Id);
    void Resume();
    void CreateLobby();
    void JoinByCode(FString Code);
    void SetReady(bool bReady);
    void ChooseDungeon(FString Key);
    void Start();
    void Leave();
    void CopyCode() const;
    void Close();
    void BeginDestroy() override;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FRpgLobbyCharacterTest;
    friend class FRpgLobbySeatTest;
    friend class FRpgLobbyClipboardTest;
#endif

private:
    using FApply = TFunction<void(URpgLobby&)>;
    using FWork = TFunction<FApply()>;
    void Run(FWork Work);
    void Publish();
    void WatchRoom();
    void HandOff(const FString& Encounter);
    void SetCharacters(TArray<FRpgLobbyCharacter> Characters);
    void EnterRoom(FString Id, FString Code, FString Host);
    void SetDraftField(FString FRpgLobbyDraft::* Field, FString Value);
    FRpgLobbyModel State;
    FRpgTarget Connection;
    struct FWire;
    TSharedPtr<FWire, ESPMode::ThreadSafe> Wire;
    bool bClosed = false;
};

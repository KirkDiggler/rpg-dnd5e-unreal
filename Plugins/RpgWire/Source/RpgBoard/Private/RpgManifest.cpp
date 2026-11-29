#include "RpgManifest.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RpgSession.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FRpgManifest FRpgManifest::Load(const FString& Path)
{
    FRpgManifest Manifest;
    if (!FPaths::FileExists(Path)) return Manifest;
    FString Text;
    TSharedPtr<FJsonObject> Root;
    if (!FFileHelper::LoadFileToString(Text, *Path) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root) return Manifest;

    const TSharedPtr<FJsonObject>* Index = nullptr;
    if (Root->TryGetObjectField(TEXT("players"), Index) && Index && *Index)
    {
        for (const auto& Field : (*Index)->Values)
        {
            FString Asset;
            if (!Field.Key.IsEmpty() && Field.Value->TryGetString(Asset) && !Asset.IsEmpty())
                Manifest.Players.emplace(TCHAR_TO_UTF8(*Field.Key), MoveTemp(Asset));
        }
    }
    if (Root->TryGetObjectField(TEXT("npcs"), Index) && Index && *Index)
    {
        for (const auto& Field : (*Index)->Values)
        {
            const TSharedPtr<FJsonObject>* Entry = nullptr;
            FString Asset;
            if (!Field.Key.IsEmpty() && Field.Value->TryGetObject(Entry) && Entry && *Entry &&
                (*Entry)->TryGetStringField(TEXT("standing"), Asset) && !Asset.IsEmpty())
                Manifest.NPCs.emplace(TCHAR_TO_UTF8(*Field.Key), MoveTemp(Asset));
        }
    }
    const TSharedPtr<FJsonObject>* Ui = nullptr;
    if (Root->TryGetObjectField(TEXT("ui"), Ui) && Ui && *Ui)
    {
        const auto ReadIndex = [&](const TCHAR* Name, auto& Out)
        {
            const TSharedPtr<FJsonObject>* Values = nullptr;
            if (!(*Ui)->TryGetObjectField(Name, Values) || !Values || !*Values) return;
            for (const auto& Field : (*Values)->Values)
            {
                FString Asset;
                if (!Field.Key.IsEmpty() && Field.Value->TryGetString(Asset) && Asset.StartsWith(TEXT("/Game/")))
                    Out.emplace(TCHAR_TO_UTF8(*Field.Key), MoveTemp(Asset));
            }
        };
        ReadIndex(TEXT("textures"), Manifest.Textures);
        ReadIndex(TEXT("fonts"), Manifest.Fonts);
    }
    return Manifest;
}

FString FRpgManifest::TexturePath(const FString& Name) const
{
    const auto Found = Textures.find(TCHAR_TO_UTF8(*Name));
    return Found == Textures.end() ? FString() : Found->second;
}

FString FRpgManifest::FontPath(const FString& Name) const
{
    const auto Found = Fonts.find(TCHAR_TO_UTF8(*Name));
    return Found == Fonts.end() ? FString() : Found->second;
}

FString FRpgManifest::StandingFor(const rpgwire::Member& Member) const
{
    switch (Member.kind)
    {
        case rpgwire::Member::Kind::Player:
            if (const auto Found = Players.find(Member.class_ref); Found != Players.end()) return Found->second;
            break;
        case rpgwire::Member::Kind::Monster:
            if (const auto Found = NPCs.find(Member.appearance_ref); Found != NPCs.end()) return Found->second;
            break;
        default: break;
    }
    return {};
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgManifestUiTest, "RpgClient.RpgBoard.Panel.ManifestUiResolvesTextureAndFont",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgManifestUiTest::RunTest(const FString& Parameters)
{
    const FString Fixture = FPaths::CreateTempFilename(*FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()), TEXT("p1-ui"), TEXT(".json"));
    const FString Json = TEXT("{\"ui\":{\"textures\":{\"Border\":\"/Game/Test/Border\"},\"fonts\":{\"Title\":\"/Game/Test/Title\"}}}");
    if (!TestTrue(TEXT("saved fixture"), FFileHelper::SaveStringToFile(Json, *Fixture, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))) return false;
    const auto Manifest = FRpgManifest::Load(Fixture);
    IFileManager::Get().Delete(*Fixture);
    TestEqual(TEXT("texture"), Manifest.TexturePath(TEXT("Border")), FString(TEXT("/Game/Test/Border")));
    TestEqual(TEXT("font"), Manifest.FontPath(TEXT("Title")), FString(TEXT("/Game/Test/Title")));
    TestTrue(TEXT("no unlisted texture or font"), Manifest.TexturePath(TEXT("Title")).IsEmpty() && Manifest.FontPath(TEXT("Border")).IsEmpty());
    TestTrue(TEXT("absent mount has no lookup"), FRpgManifest::Load(Fixture).TexturePath(TEXT("Border")).IsEmpty());
    return !HasAnyErrors();
}
#endif

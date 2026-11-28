#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"
#include "RpgBoard.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgNativeDownedTest, "RpgClient.RpgBoard.Native.DownedReplacesNativeWithShape", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgNativeDownedTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("test world"), World)) return false;
    ARpgBoard* Board = World->SpawnActor<ARpgBoard>();
    ACharacter* Stub = World->SpawnActor<ACharacter>(FVector(0, 0, 88), FRotator::ZeroRotator);
    if (TestNotNull(TEXT("board"), Board) && TestNotNull(TEXT("stub character"), Stub))
    {
        const FString Member = TEXT("test-native");
        Board->Figures.Add(Member, Stub);
        Board->NativeFigures.Add(Member);
        Board->NativeClasses.Add(Member, Stub->GetClass());
        Board->SetFigureSide(Member, ERpgSide::Monster);
        Board->SetFigureDowned(Member, true);
        AActor* Replacement = Board->Figures.FindRef(Member);
        TestTrue(TEXT("native actor is replaced"), Replacement && Replacement != Stub);
        TestTrue(TEXT("replacement is the tipped-over S3 shape"), Replacement &&
            Replacement->FindComponentByClass<UProceduralMeshComponent>() &&
            FMath::IsNearlyEqual(Replacement->GetActorRotation().Roll, 90.0));
        Board->SetFigureDowned(Member, false);
        AActor* Restored = Board->Figures.FindRef(Member);
        TestTrue(TEXT("standing restores the native class"), Restored && Restored != Stub && Restored->IsA<ACharacter>());
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgShadowGainTest, "RpgClient.RpgBoard.Native.ShadowOnLostReplacesOnGain", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgShadowGainTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    const FString Member = TEXT("shadow-test");
    Board->PlaceFigure(Member, ERpgSide::Npc, FIntPoint(1, 1));
    Board->SetFigureDowned(Member, true);
    Board->ShadowFigure(Member);
    TestTrue(TEXT("lost leaves a shadow"), Board->HasShadow(Member));
    TArray<FRpgShotSubject> Subjects;
    Board->ShotSubjects(Subjects);
    const auto* Shadow = Subjects.FindByPredicate([&](const auto& Subject) { return Subject.What == Member; });
    TestTrue(TEXT("lost has a shadow footprint rather than a live footprint"), Shadow && Shadow->Hex == TEXT("SHADOW"));
    Board->PlaceFigure(Member, ERpgSide::Npc, FIntPoint(2, 1));
    TestFalse(TEXT("gain replaces the shadow"), Board->HasShadow(Member));
    Board->ShotSubjects(Subjects);
    TestEqual(TEXT("exactly one live footprint after gain"), Subjects.FilterByPredicate([&](const auto& Subject) { return Subject.What == Member && Subject.Hex != TEXT("SHADOW"); }).Num(), 1);
    World->DestroyWorld(false);
    return !HasAnyErrors();
}
#endif

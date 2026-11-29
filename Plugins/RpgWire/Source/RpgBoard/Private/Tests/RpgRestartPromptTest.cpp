#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RpgRestartPrompt.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoloRestartPromptTest,"RpgBoard.Restart.OnlyConfirmedRestartRunsOnce",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSoloRestartPromptTest::RunTest(const FString&)
{
    FRpgRestartPrompt Prompt;
    TestFalse(TEXT("cannot confirm hidden control"),Prompt.Begin());
    Prompt.Offer(); Prompt.Ask(); Prompt.Cancel();
    TestFalse(TEXT("cancel leaves no actionable confirmation"),Prompt.Begin());
    Prompt.Ask(); TestTrue(TEXT("explicit confirm"),Prompt.Begin());
    TestFalse(TEXT("second click sends no RPC"),Prompt.Begin());
    Prompt.Failed(true); TestTrue(TEXT("after abandonment retry continues without another confirmation"),Prompt.Begin());
    return !HasAnyErrors();
}
#endif

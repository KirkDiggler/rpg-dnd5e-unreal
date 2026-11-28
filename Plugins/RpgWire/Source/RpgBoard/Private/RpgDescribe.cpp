#include "RpgDescribe.h"
#include "RpgPlay.h"
#include "RpgSession.h"

namespace
{
FString EventString(const std::string& Value) { return FString(UTF8_TO_TCHAR(Value.c_str())); }

FString EventName(const std::string& Name, const std::string& Id)
{
    return EventString(Name.empty() ? Id : Name);
}

FString Frame(const FString& Subject, const FString& Verb)
{
    return Subject.IsEmpty() || Verb.IsEmpty() ? FString() : Subject + TEXT(" ") + Verb;
}
}

FString DescribeAct(const rpgwire::Act& Event, const FRpgPanelModel&)
{
    using Kind = rpgwire::Act::Kind;
    const FString Subject = EventName(Event.subject_name, Event.subject);
    const FString Target = EventName(Event.target_name, Event.target);
    const FString Verb = EventString(Event.verb);
    if (Event.refused)
    {
        const FString FrameText = Frame(Subject, Verb);
        return FrameText.IsEmpty() ? EventString(Event.refusal) : FrameText + TEXT(": ") + EventString(Event.refusal);
    }
    FString Line = EventString(Event.text);
    if (Line.IsEmpty()) switch (Event.display)
    {
        case Kind::Speech:
            Line = Frame(Subject.IsEmpty() ? TEXT("Someone") : Subject, Event.speech_verb.empty() ? TEXT("says") : EventString(Event.speech_verb));
            if (!Target.IsEmpty()) Line += TEXT(" to ") + Target;
            if (!Event.words.empty()) Line += TEXT(": \"") + EventString(Event.words) + TEXT("\"");
            break;
        case Kind::Answer:
            if (!Subject.IsEmpty()) Line = Subject + TEXT(": ") + (Event.words.empty() ? TEXT("answers") : EventString(Event.words));
            break;
        case Kind::Narration: Line = EventString(Event.words); break;
        case Kind::Temper:
            if (!Subject.IsEmpty() && !Target.IsEmpty() && !Event.detail.empty())
                Line = Subject + TEXT(" deals ") + Target + TEXT(" ") + EventString(Event.detail);
            break;
        case Kind::Door:
            if (!Event.words.empty() && !Event.detail.empty())
                Line = (Subject.IsEmpty() ? FString(TEXT("Someone")) : Subject) + TEXT(": the ") +
                    EventString(Event.words).Replace(TEXT("_"), TEXT(" ")).Replace(TEXT("-"), TEXT(" ")) + TEXT(" is ") + EventString(Event.detail);
            break;
        case Kind::Hold:
            if (!Event.words.empty())
                Line = Frame(Subject, TEXT("holds the ") + EventString(Event.words).Replace(TEXT("_"), TEXT(" ")).Replace(TEXT("-"), TEXT(" ")));
            break;
        case Kind::Walk: Line = Frame(Subject, TEXT("walks")); break;
        case Kind::Stay: Line = Frame(Subject, TEXT("waits")); break;
        case Kind::Attack: Line = Frame(Frame(Subject, TEXT("strikes")), Target); break;
        case Kind::Join: Line = Frame(Subject, TEXT("joins")); break;
        default: Line = Frame(Subject, Verb); break;
    }
    if (!Line.IsEmpty() && !Event.roll_line.empty()) Line += TEXT(" · ") + EventString(Event.roll_line);
    return Line;
}

void AppendEvent(TArray<FString>& Events, FString Line)
{
    if (Line.IsEmpty()) return;
    if (Events.Num() >= 8) Events.RemoveAt(0, Events.Num() - 7);
    Events.Add(MoveTemp(Line));
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

#define RPG_EVENT_TEST(Class, Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, "RpgClient.RpgBoard.Events." Name, \
        EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

RPG_EVENT_TEST(FSpeechWordsTest, "SpeechUsesTheEnginesWords")
bool FSpeechWordsTest::RunTest(const FString& Parameters)
{
    rpgwire::Act Event;
    Event.display = rpgwire::Act::Kind::Speech;
    Event.subject_name = "captain";
    Event.words = "You there. Nobody passes this gate without my say.";
    return TestEqual(TEXT("the authored speech survives unchanged"), DescribeAct(Event, {}),
        FString(TEXT("captain says: \"You there. Nobody passes this gate without my say.\"")));
}

RPG_EVENT_TEST(FAttackWordsTest, "AttackNamesTargetAndRoll")
bool FAttackWordsTest::RunTest(const FString& Parameters)
{
    rpgwire::Act Event;
    Event.display = rpgwire::Act::Kind::Attack;
    Event.subject = "gate-1";
    Event.target = "alice";
    Event.roll_line = "Longsword 20 vs AC 13 — hit";
    return TestEqual(TEXT("uses target and supplied roll"), DescribeAct(Event, {}),
        FString(TEXT("gate-1 strikes alice · Longsword 20 vs AC 13 — hit")));
}

RPG_EVENT_TEST(FRefusalWordsTest, "RefusalIsShownAsTheEngineSaidIt")
bool FRefusalWordsTest::RunTest(const FString& Parameters)
{
    rpgwire::Act Event;
    Event.subject = "alice";
    Event.verb = "walk";
    Event.refused = true;
    Event.refusal = "the gate holds";
    return TestEqual(TEXT("uses refusal, not a successful walk"), DescribeAct(Event, {}),
        FString(TEXT("alice walk: the gate holds")));
}

RPG_EVENT_TEST(FUnknownActWordsTest, "UnknownVerbIsFramedNotInvented")
bool FUnknownActWordsTest::RunTest(const FString& Parameters)
{
    rpgwire::Act Event;
    Event.subject_name = "Alice";
    Event.verb = "unbar";
    return TestEqual(TEXT("only the subject and the verb"), DescribeAct(Event, {}), FString(TEXT("Alice unbar")));
}

RPG_EVENT_TEST(FEventsNewestLastTest, "NewestLast")
bool FEventsNewestLastTest::RunTest(const FString& Parameters)
{
    TArray<FString> Lines;
    AppendEvent(Lines, TEXT("first"));
    AppendEvent(Lines, TEXT("second"));
    AppendEvent(Lines, TEXT("third"));
    return TestTrue(TEXT("delivery order is display order"), Lines == TArray<FString>{TEXT("first"), TEXT("second"), TEXT("third")});
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPanelEventCapTest, "RpgClient.RpgBoard.Panel.EventsListIsCappedAtEightNewestLast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPanelEventCapTest::RunTest(const FString& Parameters)
{
    TArray<FString> Lines;
    for (int32 Index = 0; Index < 11; ++Index) AppendEvent(Lines, FString::FromInt(Index));
    return TestTrue(TEXT("only the newest eight, in arrival order"), Lines.Num() == 8 && Lines[0] == TEXT("3") && Lines.Last() == TEXT("10"));
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
RPG_EVENT_TEST(FSubjectlessActWordsTest, "SubjectlessActIsNotABareVerb")
bool FSubjectlessActWordsTest::RunTest(const FString& Parameters)
{
    rpgwire::Act Event;
    Event.verb = "move";
    return TestTrue(TEXT("a subjectless move bookkeeping entry is not narrated as another move"),
        DescribeAct(Event, {}).IsEmpty());
}

RPG_EVENT_TEST(FRollActWordsTest, "RollLineStaysWithItsAct")
bool FRollActWordsTest::RunTest(const FString& Parameters)
{
    rpgwire::Act Event;
    Event.roll_line = "d300: 1";
    TestTrue(TEXT("a roll with no act frame cannot stand alone"), DescribeAct(Event, {}).IsEmpty());
    Event.display = rpgwire::Act::Kind::Answer;
    Event.words = "toward";
    TestTrue(TEXT("a pick word alone does not frame a roll"), DescribeAct(Event, {}).IsEmpty());
    Event.subject = "keep-2";
    TestEqual(TEXT("a named pick keeps both its outcome and roll"), DescribeAct(Event, {}),
        FString(TEXT("keep-2: toward · d300: 1")));
    return !HasAnyErrors();
}
#endif

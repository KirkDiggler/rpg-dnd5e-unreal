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
        case Kind::Fall: Line = Frame(Subject, TEXT("falls")); break;
        case Kind::Join: Line = Frame(Subject, TEXT("joins")); break;
        case Kind::ScreenWords: Line = EventString(Event.words); break;
        case Kind::Relocate:
            Line = !Event.words.empty() ? EventString(Event.words) : Frame(Subject, TEXT("relocates"));
            break;
        case Kind::FadeOut:
        case Kind::FadeIn:
            break; // a transition has no history sentence of its own
        default: Line = Frame(Subject, Verb); break;
    }
    if (!Line.IsEmpty() && !Event.roll_line.empty()) Line += TEXT(" · ") + EventString(Event.roll_line);
    return Line;
}

void AppendEvent(TArray<FRpgStoryEntry>& Entries, const rpgwire::Act& Event, const FString& Viewer)
{
    rpgwire::Act Described = Event;
    Described.roll_line.clear();
    if (Event.display == rpgwire::Act::Kind::Speech && !Viewer.IsEmpty())
    {
        if (EventString(Event.subject) == Viewer)
        {
            Described.subject_name = "You";
            Described.speech_verb = Event.speech_verb.empty() ? "say" : Event.speech_verb;
            if (Described.speech_verb.ends_with('s')) Described.speech_verb.pop_back();
        }
        if (EventString(Event.target) == Viewer) Described.target_name = "you";
    }
    FString Sentence = DescribeAct(Described, {});
    if (Sentence.IsEmpty()) return;
    auto& Row = Entries.AddDefaulted_GetRef();
    Row.Group = EventString(Event.act);
    Row.Who = EventName(Described.subject_name, Event.subject);
    if (Row.Who.IsEmpty()) Row.Who = TEXT("Someone");
    using K = rpgwire::Act::Kind;
    Row.Kind = Event.display == K::Speech ? TEXT("Speech") : Event.display == K::Answer ? TEXT("Answer") : EventString(Event.verb);
    if (Event.display == K::ScreenWords) Row.Kind = TEXT("Screen words");
    if (Event.display == K::Relocate) Row.Kind = TEXT("Relocation");
    if (Row.Kind.IsEmpty()) Row.Kind = Event.display == K::Join ? TEXT("Join") : TEXT("Event");
    if (Event.display == K::Attack && !Event.detail.empty())
    {
        Row.Kind = EventString(Event.detail);
        Sentence += TEXT(" — ") + Row.Kind;
        if (Event.damage) Sentence += FString::Printf(TEXT(", %d damage"), *Event.damage);
        Row.bAttackCheck = Event.check.has_value();
    }
    if (Event.display == K::Fall) Row.Kind = TEXT("Fall");
    Row.Sentence = MoveTemp(Sentence);
    Row.Words = EventString(Event.words);
    Row.bRoutine = Event.generic_hearing || (Event.display == K::Stay && !Event.refused &&
        Event.text.empty() && Event.words.empty() && !Event.check && Event.roll_line.empty());
    Row.bCatchUp = Event.catch_up;
    Row.bSpeech = Event.display == K::Speech;
    if (Row.bSpeech && !Row.bCatchUp && Event.member_address && !Viewer.IsEmpty() && EventString(Event.target) == Viewer && EventString(Event.subject) != Viewer)
        Row.ReplyMember = EventString(Event.subject);
    // A world round can deliver dozens of patrol moves and table picks after one reply.
    // They stay in the reader. Only foreground outcomes compete for its three shortcuts.
    Row.bCue = Event.display == K::Speech || Event.display == K::ScreenWords || Event.display == K::Relocate ||
        ((Event.display == K::Answer || Event.display == K::Narration) && Event.verb == "speak") ||
        Event.display == K::Attack || Event.display == K::Door || Event.display == K::Hold ||
        (!Viewer.IsEmpty() && EventString(Event.subject) == Viewer && Event.display != K::Join);
    if (!Event.check) Row.OtherRoll = EventString(Event.roll_line);
    if (Event.check)
    {
        const auto& Roll = *Event.check;
        auto& Check = Row.Check.Emplace();
        Check.Label = EventString(Roll.label); Check.Expression = EventString(Roll.expression);
        Check.Total = Roll.total; Check.DieSize = Roll.of;
        if (Roll.against) Check.Against = *Roll.against;
        if (Roll.beaten) Check.Beaten = *Roll.beaten;
        for (int Face : Roll.faces) Check.Faces.Add(Face);
        for (const auto& [Source, Value] : Roll.modifiers) Check.Modifiers.Emplace(EventString(Source), Value);
    }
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
    TArray<FRpgStoryEntry> Entries;
    rpgwire::Act Event; Event.id = "same-delivery-id"; Event.act = "one-exchange"; Event.subject_name = "Commoner";
    for (const char* Line : {"first", "second", "third"}) { Event.text = Line; AppendEvent(Entries, Event, {}); }
    return TestTrue(TEXT("all segments of the delivery survive in order"), Entries.Num() == 3 && Entries[0].Sentence == TEXT("first") && Entries[2].Sentence == TEXT("third") && Entries[1].Who == TEXT("Commoner") && Entries[1].Group == TEXT("one-exchange"));
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPanelEventCapTest, "RpgClient.RpgBoard.Panel.PreviewExpiryDoesNotEraseHistory",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPanelEventCapTest::RunTest(const FString& Parameters)
{
    TArray<FRpgStoryEntry> Entries;
    rpgwire::Act Event;
    for (int Index = 0; Index < 11; ++Index) { Event.text = std::to_string(Index); AppendEvent(Entries, Event, {}); }
    return TestTrue(TEXT("an exchange remains readable after newer cues replace it"), Entries.Num() == 11 && Entries[0].Sentence == TEXT("0") && Entries.Last().Sentence == TEXT("10"));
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

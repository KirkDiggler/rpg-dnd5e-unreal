#pragma once

#include "CoreMinimal.h"

namespace rpgwire { struct Act; }
struct FRpgPanelModel;

FString DescribeAct(const rpgwire::Act& Act, const FRpgPanelModel& Panel);
struct FRpgStoryEntry;
void AppendEvent(TArray<FRpgStoryEntry>& Entries, const rpgwire::Act& Event, const FString& Viewer);

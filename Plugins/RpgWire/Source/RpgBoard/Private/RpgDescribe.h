#pragma once

#include "CoreMinimal.h"

namespace rpgwire { struct Act; }
struct FRpgPanelModel;

FString DescribeAct(const rpgwire::Act& Act, const FRpgPanelModel& Panel);
void AppendEvent(TArray<FString>& Events, FString Line);

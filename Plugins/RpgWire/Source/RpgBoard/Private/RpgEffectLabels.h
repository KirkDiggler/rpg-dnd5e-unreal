#pragma once
#include "CoreMinimal.h"

// session.v1alpha1: zero is missing producer information, not a rules answer.
namespace RpgEffectLabels
{
inline const TCHAR* State(int32 Value)
{
    switch (Value)
    {
        case 1: return TEXT("Applies");
        case 2: return TEXT("Does not apply");
        case 3: return TEXT("Depends");
        case 4: return TEXT("Unavailable");
        default: return TEXT("Unknown effect state");
    }
}
inline const TCHAR* Participation(int32 Value)
{
    switch (Value)
    {
        case 1: return TEXT(""); // contributes now
        case 2: return TEXT(" · later choice");
        default: return TEXT(" · Unknown participation");
    }
}
}

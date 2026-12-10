#pragma once
#include "CoreMinimal.h"
#include "RpgBoard.h"
namespace RpgLook
{
struct FRpgCameraLevel { int32 DistCm; float PitchDeg; float FovDeg; float HeightCm; };
inline constexpr FRpgCameraLevel kRpgCameraLevels[] = {{760,-35,50,125}, {3300,-60,42,96}, {4500,-65,42,96}, {7500,-72,42,96}};
inline constexpr float kRpgEaseSeconds = 0.5f, kRpgDeadZone = 0.4f;
inline constexpr float kRpgTiltMinDeg = -80.f, kRpgTiltMaxDeg = -20.f;
inline constexpr float kRpgRotateDegPerSecond = 70.f;
inline constexpr int32 kRpgDefaultLevel = 1;
inline constexpr float kRollAnimationSeconds = 0.85f, kRollCardWidth = 340.f, kRollRadius = 15.f;
inline constexpr float kShowFadeSeconds = 0.4f, kShowWordsSeconds = 2.0f;
inline constexpr int32 kShowWordsFont = 32;
inline constexpr float kSpeechMenuHeight = 150.f;
inline constexpr float kTargetReferenceHeight = 900.f, kTargetMaxScale = 1.25f;
inline constexpr int32 kTargetFont = 20;
inline constexpr float kPreviewWidth = 410.f, kPreviewHeight = 460.f;
inline constexpr double kTargetRingRadius = 78., kTargetRingWidth = 11., kTargetRingFocusWidth = 22., kTargetRingHeight = 5.;
inline const FLinearColor kTargetRing = FLinearColor::FromSRGBColor(FColor(0x11,0xb9,0xd0));
inline const FLinearColor kTargetRingFocus = FLinearColor::FromSRGBColor(FColor(0xff,0xe0,0x42));
inline constexpr float kHudMinScale = 1.5f;
inline constexpr float kCueWidth = 320.f;
inline constexpr float kCompactWidth = kCueWidth + 24.f;
inline constexpr float kReaderWidth = 555.f, kReaderHeight = 450.f;
inline const FLinearColor kHistoryGold(0.92f, 0.71f, 0.33f), kHistoryPanel(0.025f, 0.033f, 0.04f, 0.95f);
inline constexpr float kHudButtonPaddingX = 10.f, kHudButtonPaddingY = 8.f;
inline const FLinearColor kRpgShadowColour(0.35f, 0.35f, 0.38f, 0.38f);
inline const FLinearColor kPlayer = FLinearColor::FromSRGBColor(FColor(0x31,0x82,0xCE)), kPlayerActive = FLinearColor::FromSRGBColor(FColor(0x63,0xB3,0xED));
inline const FLinearColor kMonster = FLinearColor::FromSRGBColor(FColor(0xE5,0x3E,0x3E)), kMonsterActive = FLinearColor::FromSRGBColor(FColor(0xFC,0x81,0x81));
inline const FLinearColor kNpc = FLinearColor::FromSRGBColor(FColor(0xD6,0x9E,0x2E)), kNpcActive = FLinearColor::FromSRGBColor(FColor(0xF6,0xD5,0x5C));
inline const FLinearColor kDowned = FLinearColor::FromSRGBColor(FColor(0x66,0x66,0x66)), kGround = FLinearColor::FromSRGBColor(FColor(0x2D,0x31,0x38));
inline const FLinearColor kStone{0.55f,0.54f,0.50f}, kWood{0.30f,0.19f,0.10f};
inline const FLinearColor kFloor = FLinearColor::FromSRGBColor(FColor(0x9E,0xA3,0xA8)), kFloorStart = FLinearColor::FromSRGBColor(FColor(0xC9,0xA6,0x6B));
inline constexpr double kSqrt3 = 1.7320508075688772, kFeetPerHex = 5.0, kCmPerFoot = kSqrt3 / kFeetPerHex * 100.0;
// Measured on the castle frame: -90 faces the camera on the -Y side.
inline constexpr double kKingdomCameraFacingYaw = -90.0;
RPGBOARD_API FLinearColor FigureColour(ERpgSide Side, const FString& Word, bool Active, bool Downed);
RPGBOARD_API FString HexOf(const FLinearColor& Colour);
RPGBOARD_API FVector BoxCentre(double OriginXFeet, double OriginYFeet, double ElevationFeet, double HeightFeet);
RPGBOARD_API FVector BoxSize(double DepthFeet, double WidthFeet, double HeightFeet);
}

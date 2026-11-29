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
inline constexpr float kHudReferenceHeight = 720.f, kHudReferenceWidth = 1280.f;
inline constexpr float kHudMinScale = 0.75f, kHudMaxScale = 2.5f;
inline constexpr float kHudPlaqueWidthFraction = 0.78f, kHudLabelScale = 1.2f;
inline constexpr float kHudFrameMargin = 0.18f;
inline constexpr auto kHudBorderTexture = TEXT("T_FantasyWarrior_Frame_Box18_Variant01");
inline constexpr auto kHudPlaqueTexture = TEXT("T_FantasyWarrior_Bar_Horizontal04");
inline constexpr auto kHudLabelFont = TEXT("Grenze-SemiBold_Font");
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

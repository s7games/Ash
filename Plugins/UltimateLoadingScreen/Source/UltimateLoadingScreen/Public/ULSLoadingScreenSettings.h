// Dreamrise Studios™ is a trade name owned and operated by Encanto Invest spol. s r. o.
// © 2025 Encanto Invest spol. s r. o. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ULSLoadingScreenSettings.generated.h"

class UTexture2D;

/** What fills the screen behind the tips/throbber. */
UENUM(BlueprintType)
enum class EULSLoadingScreenBackground : uint8
{
	/** Fullscreen slideshow image that slowly zooms and crossfades. */
	Image,
	/** A movie played once (no loop), centered on black. Tips/throbber overlay on top. */
	Video,
};

/** How a slideshow image is fitted to the screen. */
UENUM(BlueprintType)
enum class EULSImageStretch : uint8
{
	/** Fill the whole screen, distorting the image's aspect ratio if needed. */
	Stretch,
	/** Preserve aspect ratio, fit the whole image on screen, centered (letterboxed on black). */
	Fit,
	/** Native pixel size, centered on black. Small images stay crisp; large ones may overflow. */
	Native,
};

/**
 * Project-wide configuration for the Ultimate Loading Screen.
 *
 * Lives in Project Settings -> Plugins -> Ultimate Loading Screen and is saved
 * to DefaultGame.ini. Slideshow images are soft references preloaded by
 * UULSLoadingScreenSubsystem at game instance startup so they are resident
 * before the first map transition. The loading screen itself runs on the Slate
 * loading thread (MoviePlayer), so everything it displays must be resolved
 * before the load begins - it can never load anything on demand.
 */
UCLASS(Config = Game, DefaultConfig,
	meta = (DisplayName = "Ultimate Loading Screen"))
class ULTIMATELOADINGSCREEN_API UULSLoadingScreenSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Convenience accessor for the immutable project defaults. */
	static const UULSLoadingScreenSettings* Get() { return GetDefault<UULSLoadingScreenSettings>(); }

	//~ Begin UDeveloperSettings Interface
	virtual FName GetCategoryName() const override { return FName(TEXT("Plugins")); }
	//~ End UDeveloperSettings Interface

	/** Master switch. When false no loading screen is set up on map transitions. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen")
	bool bEnabled = true;

	/** Gameplay tips cycled while loading. Empty hides the tip block. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips")
	TArray<FText> Tips;

	/** Title shown above the tip, bottom-left. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips")
	FText TipTitle = NSLOCTEXT("ULSLoadingScreen", "TipTitle", "DID YOU KNOW?");

	/** Font size of the tip title. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips",
		meta = (ClampMin = "6", ClampMax = "48"))
	int32 TitleFontSize = 12;

	/** Font size of the tip text. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips",
		meta = (ClampMin = "6", ClampMax = "48"))
	int32 TipFontSize = 10;

	/** Seconds each tip stays fully visible before cycling to the next. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips",
		meta = (ClampMin = "1.0", ClampMax = "60.0", UIMin = "2.0", UIMax = "15.0", Units = "Seconds"))
	float TipCycleInterval = 6.f;

	/**
	 * Seconds the tip text takes to fade out and then back in when it changes - the
	 * old tip fades to invisible, the text swaps, and the new tip fades in. 0 makes
	 * the change a hard cut.
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips",
		meta = (ClampMin = "0.0", ClampMax = "2.0", UIMin = "0.0", UIMax = "1.0", Units = "Seconds"))
	float TipFadeDuration = 0.4f;

	/** Background slideshow images. Empty falls back to a plain black backdrop. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Slideshow",
		meta = (AllowedClasses = "/Script/Engine.Texture2D"))
	TArray<TSoftObjectPtr<UTexture2D>> Images;

	/**
	 * How each image is fitted to the screen. Stretch fills the screen
	 * (may distort); Fit and Native keep the aspect ratio and center the image
	 * on black. Zoom and crossfade apply in every mode.
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Slideshow")
	EULSImageStretch ImageStretch = EULSImageStretch::Stretch;

	/** Seconds each image is fully visible before crossfading to the next. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Slideshow",
		meta = (ClampMin = "1.0", ClampMax = "60.0", UIMin = "3.0", UIMax = "20.0", Units = "Seconds"))
	float ImageSlideInterval = 8.f;

	/** Crossfade duration between two slideshow images. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Slideshow",
		meta = (ClampMin = "0.0", ClampMax = "5.0", UIMin = "0.25", UIMax = "2.0", Units = "Seconds"))
	float CrossfadeDuration = 1.f;

	/**
	 * Slow zoom applied to slideshow images, in scale per second.
	 * Positive zooms IN, starting from full screen (0.02 = +2% per second).
	 * Negative zooms OUT: the slide starts slightly enlarged and shrinks back to
	 * full screen (-0.02 = -2% per second), never smaller than the screen.
	 * 0 disables the zoom.
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Slideshow",
		meta = (ClampMin = "-0.2", ClampMax = "0.2", UIMin = "-0.05", UIMax = "0.05"))
	float ImageZoomRate = 0.02f;

	/** Background style behind the tips/throbber. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Background")
	EULSLoadingScreenBackground BackgroundMode = EULSLoadingScreenBackground::Image;

	/**
	 * Fill the letterbox/pillarbox bars with a blurred, screen-filling copy of the
	 * image instead of plain black, when the image is fitted with Fit or Native. The
	 * sharp fitted image is drawn on top. Has no effect with Stretch, which already
	 * fills the screen.
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Background",
		meta = (EditCondition = "BackgroundMode == EULSLoadingScreenBackground::Image"))
	bool bBlurBackground = false;

	/**
	 * Video mode: movie file path relative to Content/Movies, WITHOUT extension
	 * (e.g. "LoadingScreen" for Content/Movies/LoadingScreen.mp4). Played once,
	 * not looped, aspect-preserved and centered on black by the movie player.
	 * Playback speed cannot be changed at runtime - encode the video at the
	 * pace you want it shown.
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Background",
		meta = (EditCondition = "BackgroundMode == EULSLoadingScreenBackground::Video"))
	FString LoadingVideoPath;

	/** Seconds the loading screen takes to fade in when it appears. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Timing",
		meta = (ClampMin = "0.0", ClampMax = "3.0", Units = "Seconds"))
	float FadeInDuration = 0.5f;

	/**
	 * Seconds the loading screen stays fully opaque AFTER the load completes,
	 * before the fade-out begins. Masks the post-load frame hitches (shader
	 * compilation, level streaming) so the fade-out plays back smoothly instead
	 * of stuttering. Default 1s.
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Timing",
		meta = (ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.0", UIMax = "5.0", Units = "Seconds"))
	float PostLoadHoldTime = 1.f;

	/** Seconds the loading screen takes to fade out over the game after the hold. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Timing",
		meta = (ClampMin = "0.0", ClampMax = "3.0", Units = "Seconds"))
	float FadeOutDuration = 0.7f;

	/**
	 * Minimum seconds the loading screen stays up even if the load finishes
	 * sooner. Prevents a one-frame flash on warm loads. 0 = no minimum.
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Timing",
		meta = (ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.0", UIMax = "5.0", Units = "Seconds"))
	float MinimumDisplayTime = 2.f;

	/** Shuffle tip and image order each time the loading screen is shown. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen")
	bool bShuffle = true;

	/** Radius of the circular throbber (px). */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Throbber",
		meta = (ClampMin = "2.0", ClampMax = "100.0", UIMin = "8.0", UIMax = "48.0"))
	float ThrobberRadius = 18.f;

	/** Number of pieces (dots) arranged around the throbber. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Throbber",
		meta = (ClampMin = "1", ClampMax = "20"))
	int32 ThrobberNumPieces = 8;

	/** Seconds for one full rotation of the throbber. Smaller spins faster. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Throbber",
		meta = (ClampMin = "0.05", ClampMax = "5.0", UIMin = "0.25", UIMax = "2.0", Units = "Seconds"))
	float ThrobberPeriod = 0.75f;

	/** Tint of the throbber. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Throbber")
	FLinearColor ThrobberColor = FLinearColor::White;

	// --- Ash additions (U4b, 08.11.): own font, rotating seal instead of the circle, centered tip on a dark gradient ---

	/** Font asset for title and tip (empty = engine default font). */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips", meta = (AllowedClasses = "/Script/Engine.Font"))
	FSoftObjectPath TipFont;

	/** Typeface of TipFont used for the tip text. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips")
	FName TipFontTypeface = TEXT("Regular");

	/** Typeface of TipFont used for the title. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips")
	FName TitleFontTypeface = TEXT("Regular");

	/** Center the tip block at the bottom; the throbber then sits at the bottom right. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Tips")
	bool bCenterTips = false;

	/** Image shown instead of the circular throbber; turns once per ThrobberPeriod. Empty = circle. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Throbber", meta = (AllowedClasses = "/Script/Engine.Texture2D"))
	FSoftObjectPath ThrobberImage;

	/** Edge length (px) of ThrobberImage. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Throbber", meta = (ClampMin = "8.0", ClampMax = "256.0"))
	float ThrobberImageSize = 64.f;

	/** Dark vertical gradient (transparent to dark) behind the bottom bar instead of the flat strip. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Background")
	bool bGradientShade = false;

	/** Height of the gradient shade: up to 1 a share of the screen height (Ash: 0.17), above 1 a fixed height in px. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Loading Screen|Background", meta = (ClampMin = "0.02", ClampMax = "1080.0"))
	float GradientShadeHeight = 360.f;
};

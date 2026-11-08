// Dreamrise Studios™ is a trade name owned and operated by Encanto Invest spol. s r. o.
// © 2025 Encanto Invest spol. s r. o. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Slate/DeferredCleanupSlateBrush.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SCompoundWidget.h"

class SImage;

/**
 * Slideshow/tip state shared between the MoviePlayer-hosted loading widget and
 * the post-load fade-out overlay, so the fade-out continues seamlessly from
 * the exact image, zoom and tip the loading screen was showing.
 *
 * Written only by the loading-mode widget (Slate loading thread), read only by
 * the fade-out widget after movie playback has finished (game thread) - the
 * MoviePlayer stop is the synchronization point, so no locking is needed.
 */
/** Phase of the tip fade animation; also carried across the load -> fade-out handoff. */
enum class EULSTipPhase : uint8
{
	Hold,     // fully visible, counting down to the next change
	FadeOut,  // current tip fading to invisible
	FadeIn,   // new tip fading in
};

struct FULSLoadingScreenSharedState
{
	/** Slide on the opaque base (Back) layer - the one currently shown / being revealed. */
	int32        BackIndex    = 0;
	/** Slide on the top (Front) layer - the outgoing one fading out during a crossfade. */
	int32        FrontIndex   = 0;
	bool         bCrossfading = false;
	/** Crossfade progress 0..1. Front opacity = 1 - smoothstep(CrossAlpha). */
	float        CrossAlpha   = 0.f;
	float        ZoomBack     = 1.f;
	float        ZoomFront    = 1.f;
	int32        TipIndex     = 0;
	float        TipAlpha     = 1.f;
	EULSTipPhase TipPhase     = EULSTipPhase::Hold;
};

/** Backdrop style rendered by SULSLoadingScreenWidget. */
enum class EULSLoadingBackdrop : uint8
{
	/** Fullscreen slideshow image, slowly zooming, crossfading, optionally blurred. */
	Image,
	/** Transparent - the MoviePlayer's movie renders beneath this widget. */
	Video,
};

/**
 * Slate loading screen: a fullscreen image that slowly zooms and
 * crossfades between slides, optionally blurred; tips bottom-left, circular
 * throbber bottom-right. The whole screen fades in on show; a second instance
 * in FadeOut mode is placed on the game viewport after the load to fade the
 * screen out.
 *
 * The crossfade uses a fixed pair of layers: the lower (Back) layer is the
 * opaque base showing the current slide, and the upper (Front) layer carries
 * the outgoing slide and fades out on top of it. Exactly one layer is always
 * fully opaque, so the transition never dips to the backdrop at its midpoint
 * and never hard-cuts at its end.
 *
 * THREADING: in Loading mode this widget is ticked/painted on the Slate
 * loading thread while the game thread is blocked - it must never touch
 * UObjects after construction. All display data is copied in by value;
 * texture lifetime is held by FDeferredCleanupSlateBrush.
 */
class SULSLoadingScreenWidget : public SCompoundWidget
{
public:
	enum class EMode : uint8
	{
		/** Hosted by the MoviePlayer during the load. Fades in. */
		Loading,
		/** Game-viewport overlay after the load. Fades out, then fires OnFadeOutFinished. */
		FadeOut,
	};

	SLATE_BEGIN_ARGS(SULSLoadingScreenWidget)
		: _Mode(EMode::Loading)
		, _Backdrop(EULSLoadingBackdrop::Image)
		, _bBlur(false)
		, _ImageStretch(EStretch::ScaleToFill)
		, _TipCycleInterval(6.f)
		, _TipFadeDuration(0.4f)
		, _ImageSlideInterval(8.f)
		, _CrossfadeDuration(1.f)
		, _ImageZoomRate(0.02f)
		, _FadeDuration(0.5f)
		, _FadeHoldTime(0.f)
		, _TitleFontSize(12)
		, _TipFontSize(10)
		, _ThrobberRadius(18.f)
		, _ThrobberNumPieces(8)
		, _ThrobberPeriod(0.75f)
		, _ThrobberColor(FLinearColor::White)
	{}
		SLATE_ARGUMENT(EMode, Mode)
		SLATE_ARGUMENT(EULSLoadingBackdrop, Backdrop)
		SLATE_ARGUMENT(bool, bBlur)
		/** SScaleBox stretch applied to the slideshow images. */
		SLATE_ARGUMENT(EStretch::Type, ImageStretch)
		SLATE_ARGUMENT(TArray<FText>, Tips)
		SLATE_ARGUMENT(FText, TipTitle)
		SLATE_ARGUMENT(TArray<TSharedPtr<FDeferredCleanupSlateBrush>>, Images)
		SLATE_ARGUMENT(TSharedPtr<FULSLoadingScreenSharedState>, SharedState)
		SLATE_ARGUMENT(float, TipCycleInterval)
		/** Seconds for the tip fade-out + fade-in on each change. 0 = hard cut. */
		SLATE_ARGUMENT(float, TipFadeDuration)
		SLATE_ARGUMENT(float, ImageSlideInterval)
		SLATE_ARGUMENT(float, CrossfadeDuration)
		SLATE_ARGUMENT(float, ImageZoomRate)
		/** Fade-in duration in Loading mode, fade-out duration in FadeOut mode. */
		SLATE_ARGUMENT(float, FadeDuration)
		/** FadeOut mode only: seconds held fully opaque before the fade-out begins. */
		SLATE_ARGUMENT(float, FadeHoldTime)
		SLATE_ARGUMENT(int32, TitleFontSize)
		SLATE_ARGUMENT(int32, TipFontSize)
		SLATE_ARGUMENT(float, ThrobberRadius)
		SLATE_ARGUMENT(int32, ThrobberNumPieces)
		SLATE_ARGUMENT(float, ThrobberPeriod)
		SLATE_ARGUMENT(FLinearColor, ThrobberColor)
		/** FadeOut mode only: fired once when the fade-out completes. */
		SLATE_EVENT(FSimpleDelegate, OnFadeOutFinished)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	//~ Begin SWidget Interface
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime,
		const float InDeltaTime) override;
	//~ End SWidget Interface

private:
	/**
	 * One slideshow crossfade layer. The SImage's brush is repointed among the preloaded
	 * slides at each transition (cheap, and only ever done on a hidden or fully-covered
	 * layer so it is never seen); the wrapping SScaleBox carries the Ken Burns zoom render
	 * transform and the crossfade render opacity. When blur fills the letterbox bars, a
	 * matching ScaleToFill copy (Fill) mirrors the sharp layer behind the blur.
	 */
	struct FSlideLayer
	{
		TSharedPtr<SImage>  SharpImage;  // fitted-image brush holder
		TSharedPtr<SWidget> Sharp;       // SScaleBox carrying opacity + zoom transform
		TSharedPtr<SImage>  FillImage;   // ScaleToFill brush holder (blur fill), optional
		TSharedPtr<SWidget> Fill;        // SScaleBox for the fill copy, optional
	};

	/** Repoint a layer's brush(es) to slide ImageIndex. Called only at transitions, always
	 *  on a hidden or fully-covered layer, so the swap (and any refit) is never visible. */
	void SetSlideImage(const FSlideLayer& Layer, int32 ImageIndex);
	/** Push this frame's crossfade opacity and Ken Burns zoom onto a layer's sharp + fill. */
	void ApplySlideVisual(const FSlideLayer& Layer, float Opacity, float Zoom) const;

	FText GetCurrentTip() const;
	FSlateColor GetTipColorAndOpacity() const;

	void WriteSharedState() const;

	// Display data - copied at construction, immutable afterwards.
	EMode Mode = EMode::Loading;
	EULSLoadingBackdrop Backdrop = EULSLoadingBackdrop::Image;
	bool  bBlur = false;
	EStretch::Type ImageStretch = EStretch::ScaleToFill;
	TArray<FText> Tips;
	TArray<TSharedPtr<FDeferredCleanupSlateBrush>> Images;
	/** Opaque base layer: shows the current slide and is revealed beneath the fading Front. */
	FSlideLayer BackLayer;
	/** Top layer: carries the outgoing slide and fades out over the opaque Back layer. */
	FSlideLayer FrontLayer;
	TSharedPtr<FULSLoadingScreenSharedState> SharedState;
	float TipCycleInterval   = 6.f;
	float TipFadeDuration    = 0.4f;
	float ImageSlideInterval = 8.f;
	float CrossfadeDuration  = 1.f;
	float ImageZoomRate      = 0.02f;
	/** Scale a slide starts at: 1.0 when zooming in (rate >= 0), > 1.0 when zooming out (rate < 0). Derived in Construct. */
	float InitialZoom        = 1.f;
	float FadeDuration       = 0.5f;
	float FadeHoldTime       = 0.f;
	float ThrobberRadius     = 18.f;
	int32 ThrobberNumPieces  = 8;
	float ThrobberPeriod     = 0.75f;
	FLinearColor ThrobberColor = FLinearColor::White;
	FSimpleDelegate OnFadeOutFinished;

	// Animation state - only mutated from Tick (single consumer thread).
	int32 BackImageIndex  = 0;   // slide on the opaque base layer (shown / being revealed)
	int32 FrontImageIndex = 0;   // slide on the top layer (fades out during a crossfade)
	float ImageTimer      = 0.f;
	float FadeAlpha       = 0.f; // crossfade progress 0..1; Front opacity = 1 - smoothstep(FadeAlpha)
	bool  bCrossfading    = false;
	float ZoomBack        = 1.f; // Ken Burns scale of the base (Back) slide
	float ZoomFront       = 1.f; // Ken Burns scale of the outgoing (Front) slide during a crossfade

	int32 TipIndex = 0;
	float TipTimer = 0.f;
	float TipAlpha = 1.f;
	EULSTipPhase TipPhase = EULSTipPhase::Hold;

	float TotalTime    = 0.f;
	float ScreenAlpha  = -1.f;
	bool  bFadeOutDone = false;

	// Ash additions: font object and seal image kept alive while the widget lives; the seal turns in Tick.
	TStrongObjectPtr<UObject>  AshFontObject;
	TStrongObjectPtr<UObject>  AshThrobberTexture;
	FSlateBrush                AshThrobberBrush;
	TSharedPtr<SImage>         AshThrobberImage;
};

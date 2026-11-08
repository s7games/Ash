// Dreamrise Studios™ is a trade name owned and operated by Encanto Invest spol. s r. o.
// © 2025 Encanto Invest spol. s r. o. All rights reserved.

#include "SULSLoadingScreenWidget.h"

#include "Fonts/SlateFontInfo.h"
#include "Rendering/SlateRenderTransform.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Engine/Texture2D.h"
#include "ULSLoadingScreenSettings.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif

namespace
{
	/** Blur strength for the slideshow background and the bottom bar when bBlur is on. */
	constexpr float ULSImage_BlurStrength = 28.f;

	/** Top and bottom padding (px) inside the bottom bar, above and below its content. */
	constexpr float ULSBar_VerticalPadding = 30.f;

	/** Left/right inset (px) of the tips and throbber within the bottom bar. */
	constexpr float ULSBar_SidePadding = 48.f;

	/** Gap (px) between the throbber and the tip block. */
	constexpr float ULSBar_ThrobberToTipGap = 20.f;

	/**
	 * Maximum delta (seconds) applied to the animations in a single Tick. The Slate
	 * loading thread can deliver a large delta after a frame hitch during a heavy
	 * load; without this cap a single big delta would jump the crossfade/zoom/tip
	 * fades to their end in one frame (the image "pops" instead of fading). Capping
	 * the step keeps every fade smooth regardless of frame pacing.
	 */
	constexpr float ULSMaxAnimationDelta = 0.1f;
}

void SULSLoadingScreenWidget::Construct(const FArguments& InArgs)
{
	Mode               = InArgs._Mode;
	Backdrop           = InArgs._Backdrop;
	bBlur              = InArgs._bBlur;
	ImageStretch       = InArgs._ImageStretch;
	Tips               = InArgs._Tips;
	Images             = InArgs._Images;
	SharedState        = InArgs._SharedState;
	TipCycleInterval   = FMath::Max(InArgs._TipCycleInterval,   1.f);
	TipFadeDuration    = FMath::Max(InArgs._TipFadeDuration,    0.f);
	ImageSlideInterval = FMath::Max(InArgs._ImageSlideInterval, 1.f);
	CrossfadeDuration  = FMath::Max(InArgs._CrossfadeDuration,  0.f);
	// Negative rate is intentional: it means "zoom out" (see InitialZoom below).
	ImageZoomRate      = FMath::Clamp(InArgs._ImageZoomRate,   -1.f, 1.f);
	FadeDuration       = FMath::Max(InArgs._FadeDuration,       0.f);
	FadeHoldTime       = FMath::Max(InArgs._FadeHoldTime,       0.f);
	ThrobberRadius     = FMath::Max(InArgs._ThrobberRadius,    1.f);
	ThrobberNumPieces  = FMath::Max(InArgs._ThrobberNumPieces, 1);
	ThrobberPeriod     = FMath::Max(InArgs._ThrobberPeriod,    0.05f);
	ThrobberColor      = InArgs._ThrobberColor;
	OnFadeOutFinished  = InArgs._OnFadeOutFinished;

	// Zoom start scale. A positive rate zooms in from 1.0; a negative rate zooms out,
	// so the slide starts enlarged and shrinks back to 1.0 over its full on-screen
	// life (crossfade in, solo, crossfade out), reaching 1.0 as it leaves the screen.
	const float ZoomSpan = ImageSlideInterval + 2.f * CrossfadeDuration;
	InitialZoom = ImageZoomRate < 0.f ? 1.f + (-ImageZoomRate) * ZoomSpan : 1.f;

	// Fresh start: the Back layer shows the first slide at the initial zoom; the Front
	// layer is idle (opacity 0). FadeOut mode overrides these from the shared state below.
	ZoomBack  = InitialZoom;
	ZoomFront = InitialZoom;

	if (Mode == EMode::FadeOut && SharedState.IsValid())
	{
		// Resume from the exact visual state the loading screen ended on.
		// Safe to read here: movie playback has already finished.
		BackImageIndex  = Images.IsValidIndex(SharedState->BackIndex)  ? SharedState->BackIndex  : 0;
		FrontImageIndex = Images.IsValidIndex(SharedState->FrontIndex) ? SharedState->FrontIndex : 0;
		bCrossfading    = SharedState->bCrossfading;
		FadeAlpha       = SharedState->CrossAlpha;
		ZoomBack        = SharedState->ZoomBack;
		ZoomFront       = SharedState->ZoomFront;
		TipIndex        = SharedState->TipIndex;
		TipAlpha        = SharedState->TipAlpha;
		TipPhase        = SharedState->TipPhase;
	}

	SetCanTick(true);

	// Force a repaint every frame so the crossfade alpha is never held by Slate
	// invalidation/fast-path caching (paints the fade smoothly regardless).
	ForceVolatile(true);

	// Loading mode starts black and fades in; FadeOut mode starts fully opaque - it must
	// hide the just-loaded world - then holds and fades out.
	const float InitialScreenAlpha = (Mode == EMode::Loading && FadeDuration > 0.f) ? 0.f : 1.f;
	SetColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, InitialScreenAlpha));

	// Ash: own font asset and seal image from the settings (loaded here on the game thread, kept alive by strong pointers).
	const UULSLoadingScreenSettings* AshSettings = GetDefault<UULSLoadingScreenSettings>();
	UObject* AshFont = AshSettings->TipFont.IsValid() ? AshSettings->TipFont.TryLoad() : nullptr;
	AshFontObject.Reset(AshFont);
	UObject* AshSeal = AshSettings->ThrobberImage.IsValid() ? AshSettings->ThrobberImage.TryLoad() : nullptr;
	AshThrobberTexture.Reset(AshSeal);
	if (AshSeal)
	{
		#if WITH_EDITOR
		// Ash: im ungekochten Spielstart (-game) wird das Siegel erst nach dem Laden übersetzt; sonst fehlt es beim ersten Ladebild.
		if (UTexture* AshSealTex = Cast<UTexture>(AshSeal)) { FTextureCompilingManager::Get().FinishCompilation({AshSealTex}); }
		#endif
		AshThrobberBrush.SetResourceObject(AshSeal);
		AshThrobberBrush.ImageSize = FVector2D(AshSettings->ThrobberImageSize, AshSettings->ThrobberImageSize);
		AshThrobberBrush.DrawAs = ESlateBrushDrawType::Image;
	}

	const FSlateFontInfo TitleFont = AshFont
		? FSlateFontInfo(AshFont, FMath::Max(InArgs._TitleFontSize, 6), AshSettings->TitleFontTypeface)
		: FCoreStyle::GetDefaultFontStyle("Bold",    FMath::Max(InArgs._TitleFontSize, 6));
	const FSlateFontInfo TipFont = AshFont
		? FSlateFontInfo(AshFont, FMath::Max(InArgs._TipFontSize, 6), AshSettings->TipFontTypeface)
		: FCoreStyle::GetDefaultFontStyle("Regular", FMath::Max(InArgs._TipFontSize,  6));

	const bool bVideo = Backdrop == EULSLoadingBackdrop::Video;

	TSharedRef<SOverlay> Root = SNew(SOverlay);

	// Black backdrop. In Video mode during the load the MoviePlayer's movie
	// renders beneath this widget, so the backdrop is omitted to let it show;
	// on fade-out it is added back so the screen fades down to black, not to a
	// hard cut of the torn-down movie.
	if (!bVideo || Mode == EMode::FadeOut)
	{
		Root->AddSlot()
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor::Black)
			.Padding(0.f)
		];
	}

	if (Backdrop == EULSLoadingBackdrop::Image && Images.Num() > 0)
	{
		// Two fixed crossfade layers, Back (bottom) and Front (top). Their brushes are
		// repointed among the preloaded slides at each transition; only render opacity and
		// the Ken Burns zoom transform animate per frame - both paint-time operations that
		// never relayout. Because every overlay slot fills the screen (Fill alignment), a
		// brush change cannot churn the overlay's arrangement, and the change is always made
		// on a hidden or fully-covered layer, so the shown image never flashes.
		auto BuildLayer = [](EStretch::Type LayerStretch, TSharedPtr<SImage>& OutImage) -> TSharedRef<SWidget>
		{
			TSharedRef<SWidget> Box =
				SNew(SScaleBox)
				.Stretch(LayerStretch)
				.RenderTransformPivot(FVector2D(0.5f, 0.5f))
				[
					SAssignNew(OutImage, SImage)
				];
			// Repaint every frame so a layer is never culled while its opacity animates.
			Box->ForceVolatile(true);
			return Box;
		};

		BackLayer.Sharp  = BuildLayer(ImageStretch, BackLayer.SharpImage);
		FrontLayer.Sharp = BuildLayer(ImageStretch, FrontLayer.SharpImage);

		// Blurred fill: when the image is fitted (Fit/Native) it leaves letterbox or
		// pillarbox bars. Behind the sharp image, draw a stretched-to-fill copy of each
		// crossfade layer and a single blur over them, so the bars show a blurred fill that
		// crossfades in step with the sharp image. Skipped for Stretch (already fills).
		const bool bFillBars = bBlur && ImageStretch != EStretch::ScaleToFill;
		if (bFillBars)
		{
			BackLayer.Fill  = BuildLayer(EStretch::ScaleToFill, BackLayer.FillImage);
			FrontLayer.Fill = BuildLayer(EStretch::ScaleToFill, FrontLayer.FillImage);

			Root->AddSlot()[ BackLayer.Fill.ToSharedRef()  ];
			Root->AddSlot()[ FrontLayer.Fill.ToSharedRef() ];

			Root->AddSlot()
			[
				SNew(SBackgroundBlur)
				.BlurStrength(ULSImage_BlurStrength)
				.bApplyAlphaToBlur(true)
			];
		}

		// The sharp images, fitted per ImageStretch and slowly zooming. Back beneath Front.
		Root->AddSlot()[ BackLayer.Sharp.ToSharedRef()  ];
		Root->AddSlot()[ FrontLayer.Sharp.ToSharedRef() ];

		// Seed each layer's brush, opacity and zoom so the very first paint (before any
		// Tick) is correct, including a mid-crossfade resume in FadeOut mode.
		SetSlideImage(BackLayer,  BackImageIndex);
		SetSlideImage(FrontLayer, FrontImageIndex);
		const float InitialFrontOpacity = bCrossfading ? (1.f - FMath::SmoothStep(0.f, 1.f, FadeAlpha)) : 0.f;
		ApplySlideVisual(BackLayer,  1.f,                 ZoomBack);
		ApplySlideVisual(FrontLayer, InitialFrontOpacity, ZoomFront);
	}

	// Bottom bar: throbber then tips (left) on a dark strip that auto-sizes to its
	// content (so it reflects the tip font and throbber size), with vertical padding
	// above and below. The strip is frosted when the background blur is enabled.
	TSharedRef<SOverlay> BottomBar = SNew(SOverlay);

	// Frosted blur behind the bar (matches the background blur).
	if (bBlur)
	{
		BottomBar->AddSlot()
		[
			SNew(SBackgroundBlur)
			.BlurStrength(ULSImage_BlurStrength)
			.bApplyAlphaToBlur(true)
		];
	}

	// Dark tint over the (optionally blurred) backdrop, for text legibility.
	// Ash: optionally a soft vertical gradient (transparent above, dark at the bottom) made of thin bands. Its height is a
	// share of the screen height (GradientShadeHeight <= 1, e.g. 0.17) or, above 1, a fixed height in px. It lies on the
	// image itself (full-screen slot), so the image keeps filling the screen and there is no hard edge.
	if (AshSettings->bGradientShade)
	{
		constexpr int32 NumBands = 48;
		const float Share = AshSettings->GradientShadeHeight <= 1.f ? FMath::Clamp(AshSettings->GradientShadeHeight, 0.02f, 1.f) : 0.f;
		TSharedRef<SVerticalBox> Bands = SNew(SVerticalBox);
		for (int32 Band = 0; Band < NumBands; ++Band)
		{
			const float T = (Band + 0.5f) / NumBands;
			auto BandSlot = Bands->AddSlot();
			if (Share > 0.f)
			{
				BandSlot.FillHeight(1.f);
			}
			else
			{
				BandSlot.AutoHeight();
			}
			BandSlot
			[
				SNew(SBox)
				.HeightOverride(Share > 0.f ? FOptionalSize() : FOptionalSize(AshSettings->GradientShadeHeight / NumBands))
				[
					SNew(SBorder)
					.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.012f, 0.010f, 0.008f, 0.88f * T * T))
					.Padding(0.f)
				]
			];
		}
		if (Share > 0.f)
		{
			Root->AddSlot()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1.f - Share)
				+ SVerticalBox::Slot().FillHeight(Share)
				[
					Bands
				]
			];
		}
		else
		{
			Root->AddSlot()
			.VAlign(VAlign_Bottom)
			[
				Bands
			];
		}
	}
	else
	{
		BottomBar->AddSlot()
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.55f))
			.Padding(0.f)
		];
	}

	// Ash: seal image (turned in Tick) or the circular throbber of the package.
	TSharedRef<SWidget> ThrobberWidget = AshSeal
		? StaticCastSharedRef<SWidget>(SAssignNew(AshThrobberImage, SImage)
			.Image(&AshThrobberBrush)
			.RenderTransformPivot(FVector2D(0.5f, 0.5f)))
		: StaticCastSharedRef<SWidget>(SNew(SCircularThrobber)
			.Radius(ThrobberRadius)
			.NumPieces(ThrobberNumPieces)
			.Period(ThrobberPeriod)
			.ColorAndOpacity(ThrobberColor));

	// Tip block: the title above the single-line (non-wrapping), fading tip. Null
	// when there are no tips so the throbber sits alone.
	TSharedRef<SWidget> TipBlock = SNullWidget::NullWidget;
	if (Tips.Num() > 0)
	{
		TipBlock = SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Font(TitleFont)
				.ColorAndOpacity(FLinearColor::White)
				.Text(InArgs._TipTitle)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 6.f, 0.f, 0.f))
			[
				SNew(STextBlock)
				.Font(TipFont)
				.ColorAndOpacity(this, &SULSLoadingScreenWidget::GetTipColorAndOpacity)
				.Text(this, &SULSLoadingScreenWidget::GetCurrentTip)
			];
	}

	if (AshSettings->bCenterTips)
	{
		// Ash: tip centered at the bottom, seal at the bottom right.
		BottomBar->AddSlot()
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(ULSBar_SidePadding, ULSBar_VerticalPadding, ULSBar_SidePadding, ULSBar_VerticalPadding + 12.f))
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				TipBlock
			]
			+ SOverlay::Slot()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			[
				ThrobberWidget
			]
		];
	}
	else
	{
	// Content row: throbber first (left), then the tip block, both vertically
	// centered. The vertical padding sets the bar height (content plus 2x padding).
	BottomBar->AddSlot()
	.Padding(FMargin(0.f, ULSBar_VerticalPadding, 0.f, ULSBar_VerticalPadding))
	[
		SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Center)
		.Padding(FMargin(ULSBar_SidePadding, 0.f, 0.f, 0.f))
		[
			ThrobberWidget
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Center)
		.Padding(FMargin(ULSBar_ThrobberToTipGap, 0.f, ULSBar_SidePadding, 0.f))
		[
			TipBlock
		]
	];
	}

	Root->AddSlot()
	.VAlign(VAlign_Bottom)
	[
		BottomBar
	];

	ChildSlot
	[
		Root
	];
}

void SULSLoadingScreenWidget::Tick(const FGeometry& AllottedGeometry,
	const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// Cap the per-frame delta so a loading-thread frame hitch cannot jump a fade to
	// its end in a single step (which makes the image pop instead of crossfade).
	const float DeltaTime = FMath::Min(InDeltaTime, ULSMaxAnimationDelta);

	TotalTime += DeltaTime;

	// Ash: the seal turns once per ThrobberPeriod.
	if (AshThrobberImage.IsValid())
	{
		const float Angle = FMath::Fmod(TotalTime / ThrobberPeriod, 1.f) * 2.f * PI;
		AshThrobberImage->SetRenderTransform(FSlateRenderTransform(FQuat2D(Angle)));
	}

	// Whole-screen fade. Only touch ColorAndOpacity while the value actually
	// changes - steady-state repaints are not free on the loading thread.
	// FadeOut holds fully opaque for FadeHoldTime (masking post-load hitches)
	// before the fade begins.
	float NewScreenAlpha;
	if (Mode == EMode::Loading)
	{
		NewScreenAlpha = FadeDuration > 0.f ? FMath::Min(TotalTime / FadeDuration, 1.f) : 1.f;
	}
	else // FadeOut
	{
		const float FadeElapsed = FMath::Max(0.f, TotalTime - FadeHoldTime);
		NewScreenAlpha = FadeDuration > 0.f
			? 1.f - FMath::Min(FadeElapsed / FadeDuration, 1.f)
			: (TotalTime >= FadeHoldTime ? 0.f : 1.f);
	}

	if (NewScreenAlpha != ScreenAlpha)
	{
		ScreenAlpha = NewScreenAlpha;
		SetColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, ScreenAlpha));
	}

	if (Mode == EMode::FadeOut && ScreenAlpha <= 0.f && !bFadeOutDone)
	{
		bFadeOutDone = true;
		SetVisibility(EVisibility::Collapsed);
		SetCanTick(false);

		// The handler removes this widget from the viewport. It defers the
		// actual removal to the next tick - removing it synchronously here
		// would mutate the widget tree mid-Slate-traversal. Return immediately
		// regardless and touch no members afterwards.
		OnFadeOutFinished.ExecuteIfBound();
		return;
	}

	// Tip cycle: hold the current tip, fade it out, swap the text while it is
	// invisible, then fade the new tip in. Falls back to a hard cut when the fade
	// duration is 0.
	if (Tips.Num() > 1)
	{
		switch (TipPhase)
		{
		case EULSTipPhase::Hold:
			TipTimer += DeltaTime;
			if (TipTimer >= TipCycleInterval)
			{
				if (TipFadeDuration > 0.f)
				{
					TipPhase = EULSTipPhase::FadeOut;
				}
				else
				{
					TipIndex = (TipIndex + 1) % Tips.Num();
					TipTimer = 0.f;
				}
			}
			break;

		case EULSTipPhase::FadeOut:
			TipAlpha -= DeltaTime / TipFadeDuration;
			if (TipAlpha <= 0.f)
			{
				// Swap to the next tip while fully invisible, then fade it in.
				TipAlpha = 0.f;
				TipIndex = (TipIndex + 1) % Tips.Num();
				TipPhase = EULSTipPhase::FadeIn;
			}
			break;

		case EULSTipPhase::FadeIn:
			TipAlpha += DeltaTime / TipFadeDuration;
			if (TipAlpha >= 1.f)
			{
				TipAlpha = 1.f;
				TipTimer = 0.f;
				TipPhase = EULSTipPhase::Hold;
			}
			break;
		}
	}

	// Slideshow. The Back layer is the opaque base showing the current slide; on a
	// transition the shown slide is handed up to the Front layer (at the same zoom, so the
	// handoff is pixel-identical) to fade OUT on top, while the next slide takes the now
	// fully-covered Back layer beneath it. Exactly one layer (Back) is always fully opaque,
	// so the crossfade neither dips to the backdrop at its midpoint nor hard-cuts at its end.
	const int32 NumSlides = Images.Num();

	if (NumSlides > 1)
	{
		ImageTimer += DeltaTime;

		if (!bCrossfading)
		{
			// Ken Burns: the shown slide keeps zooming. Clamped at 1.0 so a zoom-out
			// (negative rate) settles at full screen and never exposes the backdrop edges.
			ZoomBack = FMath::Max(ZoomBack + ImageZoomRate * DeltaTime, 1.f);

			if (ImageTimer >= ImageSlideInterval)
			{
				ImageTimer = 0.f;
				const int32 NextIndex = (BackImageIndex + 1) % NumSlides;

				if (CrossfadeDuration > 0.f)
				{
					// Hand the shown slide up to the Front layer at its current zoom, so the
					// Front becomes opaque showing exactly what the Back already shows (no
					// pop). Then place the next slide on the Back layer - now fully covered
					// by the opaque Front, so its brush swap and refit are invisible.
					FrontImageIndex = BackImageIndex;
					ZoomFront       = ZoomBack;
					SetSlideImage(FrontLayer, FrontImageIndex);

					BackImageIndex = NextIndex;
					ZoomBack       = InitialZoom;  // start the next slide's zoom fresh
					SetSlideImage(BackLayer, BackImageIndex);

					bCrossfading = true;
					FadeAlpha    = 0.f;
				}
				else
				{
					// Instant cut (no crossfade): just swap the Back layer's slide.
					BackImageIndex = NextIndex;
					ZoomBack       = InitialZoom;
					SetSlideImage(BackLayer, BackImageIndex);
				}
			}
		}
		else
		{
			// Both layers keep zooming through the crossfade.
			ZoomBack  = FMath::Max(ZoomBack  + ImageZoomRate * DeltaTime, 1.f);
			ZoomFront = FMath::Max(ZoomFront + ImageZoomRate * DeltaTime, 1.f);

			FadeAlpha = FMath::Min(FadeAlpha + DeltaTime / CrossfadeDuration, 1.f);
			if (FadeAlpha >= 1.f)
			{
				// Front layer is now fully transparent; the Back already shows the new slide.
				bCrossfading = false;
				FadeAlpha    = 0.f;
			}
		}
	}
	else if (NumSlides == 1)
	{
		// Single slide: no crossfade, just the slow zoom on the base layer.
		ZoomBack = FMath::Max(ZoomBack + ImageZoomRate * DeltaTime, 1.f);
	}

	// Push this frame's opacity and zoom. The Back base is always fully opaque; the Front
	// layer carries the outgoing slide as it fades out (held at 0 when not crossfading).
	const float FrontOpacity = bCrossfading ? (1.f - FMath::SmoothStep(0.f, 1.f, FadeAlpha)) : 0.f;
	ApplySlideVisual(BackLayer,  1.f,          ZoomBack);
	ApplySlideVisual(FrontLayer, FrontOpacity, ZoomFront);

	if (Mode == EMode::Loading)
	{
		WriteSharedState();
	}
}

void SULSLoadingScreenWidget::SetSlideImage(const FSlideLayer& Layer, int32 ImageIndex)
{
	const FSlateBrush* Brush =
		(Images.IsValidIndex(ImageIndex) && Images[ImageIndex].IsValid())
			? Images[ImageIndex]->GetSlateBrush()
			: nullptr;

	if (Layer.SharpImage.IsValid()) { Layer.SharpImage->SetImage(Brush); }
	if (Layer.FillImage.IsValid())  { Layer.FillImage->SetImage(Brush);  }
}

void SULSLoadingScreenWidget::ApplySlideVisual(const FSlideLayer& Layer, float Opacity, float Zoom) const
{
	// Build the scale through a named local: writing FSlateRenderTransform(FScale2D(Zoom))
	// as a variable initializer would be parsed as a function declaration (most vexing parse).
	const FScale2D ZoomScale(Zoom);
	const FSlateRenderTransform ZoomTransform(ZoomScale);

	if (Layer.Sharp.IsValid())
	{
		Layer.Sharp->SetRenderOpacity(Opacity);
		Layer.Sharp->SetRenderTransform(ZoomTransform);
	}
	if (Layer.Fill.IsValid())
	{
		Layer.Fill->SetRenderOpacity(Opacity);
		Layer.Fill->SetRenderTransform(ZoomTransform);
	}
}

void SULSLoadingScreenWidget::WriteSharedState() const
{
	if (SharedState.IsValid())
	{
		SharedState->BackIndex    = BackImageIndex;
		SharedState->FrontIndex   = FrontImageIndex;
		SharedState->bCrossfading = bCrossfading;
		SharedState->CrossAlpha   = FadeAlpha;
		SharedState->ZoomBack     = ZoomBack;
		SharedState->ZoomFront    = ZoomFront;
		SharedState->TipIndex     = TipIndex;
		SharedState->TipAlpha     = TipAlpha;
		SharedState->TipPhase     = TipPhase;
	}
}

FText SULSLoadingScreenWidget::GetCurrentTip() const
{
	return Tips.IsValidIndex(TipIndex) ? Tips[TipIndex] : FText::GetEmpty();
}

FSlateColor SULSLoadingScreenWidget::GetTipColorAndOpacity() const
{
	// Smoothstep eases the fade the same way the image crossfade does.
	const float Alpha = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(TipAlpha, 0.f, 1.f));
	return FSlateColor(FLinearColor(0.85f, 0.85f, 0.85f, Alpha));
}

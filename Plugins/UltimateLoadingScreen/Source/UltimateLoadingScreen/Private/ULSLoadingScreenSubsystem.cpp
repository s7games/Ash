// Dreamrise Studios™ is a trade name owned and operated by Encanto Invest spol. s r. o.
// © 2025 Encanto Invest spol. s r. o. All rights reserved.

#include "ULSLoadingScreenSubsystem.h"

#include "ULSLoadingScreenSettings.h"
#include "SULSLoadingScreenWidget.h"

#include "ContentStreaming.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "MoviePlayer.h"
#include "Misc/PackageName.h"
#include "Slate/DeferredCleanupSlateBrush.h"
#include "TimerManager.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScaleBox.h"
#include "UObject/UObjectGlobals.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogUltimateLoadingScreen, Log, All);

namespace
{
	/** Fisher-Yates over an array. */
	template <typename T>
	void ShuffleArray(TArray<T>& Array)
	{
		for (int32 i = Array.Num() - 1; i > 0; --i)
		{
			Array.Swap(i, FMath::RandRange(0, i));
		}
	}

	/** Z-order of the post-load fade-out overlay; above typical HUD and UMG layers. */
	constexpr int32 ULSLoadingScreen_OverlayZOrder = 10000;

	/** Maximum seconds to wait for slideshow packages to load before a transition. */
	constexpr float ULSLoadingScreen_PreloadWaitSeconds = 10.f;

	EStretch::Type ToSlateStretch(EULSImageStretch Mode)
	{
		switch (Mode)
		{
		case EULSImageStretch::Fit:    return EStretch::ScaleToFit;
		case EULSImageStretch::Native: return EStretch::None;
		case EULSImageStretch::Stretch:
		default:                       return EStretch::ScaleToFill;
		}
	}

	/**
	 * Force a texture's full mip chain resident. Slideshow textures are only painted
	 * on the Slate loading thread, so the streaming system treats them as unused and
	 * keeps a low mip; bForceMiplevelsToBeResident overrides that. Residency is capped
	 * at the streamer's MaxAllowedMips, so under a non-zero streaming mip bias the
	 * textures should be marked Never Stream for a guaranteed top mip.
	 */
	void SetTextureFullyResident(UTexture2D* Texture, bool bForce)
	{
		if (Texture)
		{
			Texture->bForceMiplevelsToBeResident = bForce;
			// bForceMiplevelsToBeResident is still capped by the streamer (a non-zero
			// streaming mip bias or a tight pool can leave one slide a mip short, so it shows
			// soft and "pops" to full res when the streamer ticks post-load). NeverStream
			// guarantees the top mip. Set and cleared in lockstep with the force flag.
			Texture->NeverStream = bForce;
		}
	}
}

UULSLoadingScreenSubsystem* UULSLoadingScreenSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull)
		: nullptr;

	if (const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr)
	{
		return GameInstance->GetSubsystem<UULSLoadingScreenSubsystem>();
	}
	return nullptr;
}

bool UULSLoadingScreenSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;

	// The loading screen is a purely local presentation concern.
	return !IsRunningDedicatedServer();
}

void UULSLoadingScreenSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	const UULSLoadingScreenSettings* Settings = UULSLoadingScreenSettings::Get();
	bEnabled = Settings->bEnabled;

	// Ash: Engine-Bildschirmmeldungen (z. B. "Preparing SoundWaves") im Spiel aus, im Editor-Play bleiben sie für die Fehlersuche.
	if (!GIsEditor)
	{
		GAreScreenMessagesEnabled = false;
	}

	// Always subscribe (on non-dedicated-server instances) so the screen can be
	// toggled on at runtime; HandlePreLoadMap gates the actual setup on bEnabled.
	PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMap.AddUObject(
		this, &UULSLoadingScreenSubsystem::HandlePreLoadMap);

	MovieFinishedHandle = GetMoviePlayer()->OnMoviePlaybackFinished().AddUObject(
		this, &UULSLoadingScreenSubsystem::HandleMoviePlaybackFinished);

	// Ash: seamless travel (needed for Steam listen servers) bypasses the MoviePlayer.
	SeamlessStartHandle = FWorldDelegates::OnSeamlessTravelStart.AddUObject(
		this, &UULSLoadingScreenSubsystem::HandleSeamlessTravelStart);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(
		this, &UULSLoadingScreenSubsystem::HandlePostLoadMapWithWorld);

	// Preload slideshow textures so they are resident before the first transition.
	// Skipped when disabled at startup; HandlePreLoadMap requests them lazily if the
	// screen is enabled later via SetLoadingScreenEnabled.
	if (bEnabled)
	{
		RequestImagePreload();
	}
}

void UULSLoadingScreenSubsystem::RequestImagePreload()
{
	// Idempotent: the handle pins the textures for the game instance lifetime, so
	// once a request is in flight there is nothing more to do.
	if (ImagePreloadHandle.IsValid())
	{
		return;
	}

	const UULSLoadingScreenSettings* Settings = UULSLoadingScreenSettings::Get();

	// Snapshot the requested images now. The completion callback forces residency on
	// exactly these, not a re-read of the settings at callback time, so it always
	// matches the set actually being loaded even if the settings list changes later.
	TArray<FSoftObjectPath> Paths;
	TArray<TSoftObjectPtr<UTexture2D>> RequestedImages;
	Paths.Reserve(Settings->Images.Num());
	RequestedImages.Reserve(Settings->Images.Num());
	for (const TSoftObjectPtr<UTexture2D>& Image : Settings->Images)
	{
		if (!Image.IsNull())
		{
			Paths.Add(Image.ToSoftObjectPath());
			RequestedImages.Add(Image);
		}
	}

	if (Paths.Num() > 0)
	{
		// Force full mips to stream in once the packages load, so they are resident
		// before any transition needs them. WeakLambda no-ops if the subsystem is gone;
		// the captured snapshot keeps the forced set identical to the requested set.
		FStreamableDelegate OnLoaded = FStreamableDelegate::CreateWeakLambda(this,
			[this, RequestedImages = MoveTemp(RequestedImages)]()
		{
			for (const TSoftObjectPtr<UTexture2D>& Image : RequestedImages)
			{
				ForceTextureResident(Image.Get());
			}
		});

		ImagePreloadHandle = UAssetManager::Get().GetStreamableManager().RequestAsyncLoad(
			MoveTemp(Paths), MoveTemp(OnLoaded), FStreamableManager::DefaultAsyncLoadPriority);
	}
}

void UULSLoadingScreenSubsystem::ForceTextureResident(UTexture2D* Texture)
{
	if (Texture)
	{
		#if WITH_EDITOR
		// Ash: im ungekochten Spielstart (-game) wird die Textur erst nach dem Laden übersetzt; ohne Warten bleibt die erste Folie schwarz.
		FTextureCompilingManager::Get().FinishCompilation({Texture});
		#endif
		SetTextureFullyResident(Texture, true);
		// Track each forced texture so Deinitialize clears exactly these, even if the
		// settings image list changes at runtime.
		ForcedResidentTextures.AddUnique(Texture);
	}
}

void UULSLoadingScreenSubsystem::Deinitialize()
{
	if (PreLoadMapHandle.IsValid())
	{
		FCoreUObjectDelegates::PreLoadMap.Remove(PreLoadMapHandle);
		PreLoadMapHandle.Reset();
	}

	if (MovieFinishedHandle.IsValid())
	{
		GetMoviePlayer()->OnMoviePlaybackFinished().Remove(MovieFinishedHandle);
		MovieFinishedHandle.Reset();
	}

	FWorldDelegates::OnSeamlessTravelStart.Remove(SeamlessStartHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	if (SeamlessRoot.IsValid() && SeamlessViewport.IsValid())
	{
		SeamlessViewport->RemoveViewportWidgetContent(SeamlessRoot.ToSharedRef());
	}
	SeamlessRoot.Reset();

	// Deliver any End still owed so Begin/End listeners are balanced at shutdown.
	if (bEndPending)
	{
		bEndPending = false;
		OnLoadingScreenEnd.Broadcast();
	}

	RemoveFadeOutOverlay();

	// Release the forced mip residency on exactly the textures we forced, so none
	// stays pinned after the game instance ends.
	for (const TWeakObjectPtr<UTexture2D>& ForcedTexture : ForcedResidentTextures)
	{
		SetTextureFullyResident(ForcedTexture.Get(), false);
	}
	ForcedResidentTextures.Empty();

	if (ImagePreloadHandle.IsValid())
	{
		ImagePreloadHandle->ReleaseHandle();
		ImagePreloadHandle.Reset();
	}

	Super::Deinitialize();
}

void UULSLoadingScreenSubsystem::HandlePreLoadMap(const FString& /*MapName*/)
{
	// Deliver any End still owed from a previous transition before starting a new one,
	// so every OnLoadingScreenBegin is matched by exactly one End. Runs before the
	// enabled check so disabling at runtime cannot strand a pending End.
	if (bEndPending)
	{
		bEndPending = false;
		OnLoadingScreenEnd.Broadcast();
	}

	if (!bEnabled)
	{
		return;
	}

	const UULSLoadingScreenSettings* Settings = UULSLoadingScreenSettings::Get();

	// A previous fade-out still on screen is superseded by the new load.
	RemoveFadeOutOverlay();

	// Tips - copied by value into the widget (it must not touch UObjects).
	ShownTips = Settings->Tips;
	ShownBrushes.Reset();

	if (Settings->BackgroundMode == EULSLoadingScreenBackground::Image)
	{
		// Request the textures if not already requested (covers a runtime enable after
		// Initialize skipped the startup preload).
		RequestImagePreload();

		// Block until the image packages are loaded (not their mips yet), in case a
		// transition arrives before the startup preload finished.
		if (ImagePreloadHandle.IsValid() && !ImagePreloadHandle->HasLoadCompleted())
		{
			const EAsyncPackageState::Type State =
				ImagePreloadHandle->WaitUntilComplete(ULSLoadingScreen_PreloadWaitSeconds);
			if (State != EAsyncPackageState::Complete)
			{
				UE_LOG(LogUltimateLoadingScreen, Warning,
					TEXT("Slideshow textures did not finish loading within %.0fs; ")
					TEXT("some slides may be skipped for this transition."),
					ULSLoadingScreen_PreloadWaitSeconds);
			}
		}

		// Collect the textures whose package is loaded and force each to full
		// resolution. A still-loading texture is skipped, never sync-loaded.
		TArray<UTexture2D*> ReadyTextures;
		ReadyTextures.Reserve(Settings->Images.Num());
		for (const TSoftObjectPtr<UTexture2D>& Image : Settings->Images)
		{
			if (UTexture2D* Texture = Image.Get())
			{
				ForceTextureResident(Texture);
				ReadyTextures.Add(Texture);
			}
		}

		if (Settings->bShuffle)
		{
			ShuffleArray(ReadyTextures);
		}

		// Bring every slide to full mips before it is shown. The streamer does not tick
		// during the blocked load, and a plain WaitForStreaming only drains an
		// already-issued request; on the first load after launch the startup warm-up may
		// not have issued one yet, so a slide would show at its lowest resident mip and
		// "pop" to full res when the streamer next ticks. StreamAllResources issues and
		// blocks on the requests now, so the slides are sharp from the first frame.
		IStreamingManager::Get().StreamAllResources(0.0f);

		for (UTexture2D* Texture : ReadyTextures)
		{
			Texture->WaitForStreaming();
		}

		ShownBrushes.Reserve(ReadyTextures.Num());
		for (UTexture2D* Texture : ReadyTextures)
		{
			FSlateBrush Brush;
			Brush.SetResourceObject(Texture);
			Brush.ImageSize = FVector2D(Texture->GetSizeX(), Texture->GetSizeY());
			Brush.DrawAs    = ESlateBrushDrawType::Image;
			Brush.Tiling    = ESlateBrushTileType::NoTile;

			// Deferred-cleanup wrapper: safe to release while the loading thread may
			// still be painting with it, and keeps the texture GC-referenced.
			ShownBrushes.Add(FDeferredCleanupSlateBrush::CreateBrush(Brush));
		}
	}

	if (Settings->bShuffle)
	{
		ShuffleArray(ShownTips);
	}

	const EULSLoadingBackdrop Backdrop =
		Settings->BackgroundMode == EULSLoadingScreenBackground::Video
			? EULSLoadingBackdrop::Video
			: EULSLoadingBackdrop::Image;

	SharedState = MakeShared<FULSLoadingScreenSharedState>();
	bScreenActive = true;

	FLoadingScreenAttributes Attributes;
	Attributes.bAutoCompleteWhenLoadingCompletes = true;
	Attributes.bMoviesAreSkippable               = false;
	Attributes.bWaitForManualStop                = false;
	Attributes.MinimumLoadingScreenDisplayTime   = Settings->MinimumDisplayTime;

	// Video backdrop: the MoviePlayer plays the file aspect-preserved and centered on
	// black, once through (MT_Normal). The widget (tips/throbber) renders over it.
	if (Backdrop == EULSLoadingBackdrop::Video && !Settings->LoadingVideoPath.IsEmpty())
	{
		Attributes.MoviePaths.Add(Settings->LoadingVideoPath);
		Attributes.PlaybackType = EMoviePlaybackType::MT_Normal;
	}

	Attributes.WidgetLoadingScreen =
		SNew(SULSLoadingScreenWidget)
		.Mode(SULSLoadingScreenWidget::EMode::Loading)
		.Tips(ShownTips)
		.TipTitle(Settings->TipTitle)
		.Images(ShownBrushes)
		.SharedState(SharedState)
		.TipCycleInterval(Settings->TipCycleInterval)
		.TipFadeDuration(Settings->TipFadeDuration)
		.ImageSlideInterval(Settings->ImageSlideInterval)
		.CrossfadeDuration(Settings->CrossfadeDuration)
		.ImageZoomRate(Settings->ImageZoomRate)
		.FadeDuration(Settings->FadeInDuration)
		.TitleFontSize(Settings->TitleFontSize)
		.TipFontSize(Settings->TipFontSize)
		.Backdrop(Backdrop)
		.bBlur(Settings->bBlurBackground)
		.ThrobberRadius(Settings->ThrobberRadius)
		.ThrobberNumPieces(Settings->ThrobberNumPieces)
		.ThrobberPeriod(Settings->ThrobberPeriod)
		.ThrobberColor(Settings->ThrobberColor)
		.ImageStretch(ToSlateStretch(Settings->ImageStretch));

	GetMoviePlayer()->SetupLoadingScreen(Attributes);

	bEndPending = true;
	OnLoadingScreenBegin.Broadcast();
}

void UULSLoadingScreenSubsystem::HandleMoviePlaybackFinished()
{
	if (!bScreenActive)
	{
		return;
	}
	bScreenActive = false;

	// The load has completed and the MoviePlayer is handing back to the game.
	// Fire End now (the fade-out below is purely cosmetic). Guarded so a
	// reconciled End from a superseded transition can't be sent twice.
	if (bEndPending)
	{
		bEndPending = false;
		OnLoadingScreenEnd.Broadcast();
	}

	const UULSLoadingScreenSettings* Settings = UULSLoadingScreenSettings::Get();

	UGameViewportClient* Viewport = GetGameInstance() ? GetGameInstance()->GetGameViewportClient() : nullptr;
	if (!Viewport || (Settings->FadeOutDuration <= 0.f && Settings->PostLoadHoldTime <= 0.f))
	{
		return;
	}

	const EULSLoadingBackdrop Backdrop =
		Settings->BackgroundMode == EULSLoadingScreenBackground::Video
			? EULSLoadingBackdrop::Video
			: EULSLoadingBackdrop::Image;

	// Continue from the loading widget's last state and fade out over the game.
	const TSharedRef<SULSLoadingScreenWidget> FadeOutWidget =
		SNew(SULSLoadingScreenWidget)
		.Mode(SULSLoadingScreenWidget::EMode::FadeOut)
		.Tips(ShownTips)
		.TipTitle(Settings->TipTitle)
		.Images(ShownBrushes)
		.SharedState(SharedState)
		.TipCycleInterval(Settings->TipCycleInterval)
		.TipFadeDuration(Settings->TipFadeDuration)
		.ImageSlideInterval(Settings->ImageSlideInterval)
		.CrossfadeDuration(Settings->CrossfadeDuration)
		.ImageZoomRate(Settings->ImageZoomRate)
		.FadeDuration(Settings->FadeOutDuration)
		.FadeHoldTime(Settings->PostLoadHoldTime)
		.TitleFontSize(Settings->TitleFontSize)
		.TipFontSize(Settings->TipFontSize)
		.Backdrop(Backdrop)
		.bBlur(Settings->bBlurBackground)
		.ThrobberRadius(Settings->ThrobberRadius)
		.ThrobberNumPieces(Settings->ThrobberNumPieces)
		.ThrobberPeriod(Settings->ThrobberPeriod)
		.ThrobberColor(Settings->ThrobberColor)
		.ImageStretch(ToSlateStretch(Settings->ImageStretch))
		.OnFadeOutFinished(FSimpleDelegate::CreateUObject(
			this, &UULSLoadingScreenSubsystem::OnFadeOutComplete));

	// The MoviePlayer renders the loading widget at DPI scale 1.0, but
	// AddViewportWidgetContent goes through SGameLayerManager, which wraps it in
	// an SDPIScaler using the game's DPI curve. Without cancelling that, text and
	// the throbber would visibly jump bigger at the load->fade-out handoff. Wrap
	// the overlay in an inverse-DPI scaler so it renders at the same size as the
	// during-load screen.
	float InverseDPIScale = 1.f;
	{
		// GetViewportSize leaves the value untouched if the RHI viewport isn't ready,
		// so seed with zero and fall back to no DPI correction when the size is unknown.
		FVector2D ViewportSize = FVector2D::ZeroVector;
		Viewport->GetViewportSize(ViewportSize);
		if (ViewportSize.X >= 1.f && ViewportSize.Y >= 1.f)
		{
			const float DPIScale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(
				FIntPoint(FMath::RoundToInt(ViewportSize.X), FMath::RoundToInt(ViewportSize.Y)));
			if (DPIScale > KINDA_SMALL_NUMBER)
			{
				InverseDPIScale = 1.f / DPIScale;
			}
		}
	}

	FadeOutRoot =
		SNew(SDPIScaler)
		.DPIScale(InverseDPIScale)
		[
			FadeOutWidget
		];

	// Remember exactly which viewport the overlay went on, so it is always removed
	// from that same one (a later travel can swap the game instance's viewport).
	FadeOutViewport = Viewport;
	Viewport->AddViewportWidgetContent(FadeOutRoot.ToSharedRef(), ULSLoadingScreen_OverlayZOrder);
}

void UULSLoadingScreenSubsystem::OnFadeOutComplete()
{
	// Invoked from inside the fade-out widget's Tick. Detach now, but defer the
	// viewport removal to the next tick: removing it here would mutate the widget tree
	// while Slate is still traversing it. The specific widget is captured so a load
	// starting before the deferred tick cannot have its overlay removed.
	if (!FadeOutRoot.IsValid())
	{
		return;
	}

	const TSharedPtr<SWidget> WidgetToRemove = FadeOutRoot;
	const TWeakObjectPtr<UGameViewportClient> ViewportToCleanup = FadeOutViewport;
	FadeOutRoot.Reset();
	FadeOutViewport.Reset();

	// Remove from the viewport the overlay was added to, captured now: a later travel
	// can swap the game instance's viewport.
	auto RemoveContent = [WidgetToRemove, ViewportToCleanup]()
	{
		if (UGameViewportClient* Viewport = ViewportToCleanup.Get())
		{
			Viewport->RemoveViewportWidgetContent(WidgetToRemove.ToSharedRef());
		}
	};

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateWeakLambda(this, MoveTemp(RemoveContent)));
	}
	// With no world we are tearing down; the viewport drops its content when destroyed.
	// Removing synchronously here would mutate the widget tree from inside the widget's
	// own Tick, so it is intentionally skipped.
}

void UULSLoadingScreenSubsystem::RemoveFadeOutOverlay()
{
	if (!FadeOutRoot.IsValid())
	{
		return;
	}

	// Remove from the viewport it was actually added to (see FadeOutViewport).
	if (UGameViewportClient* Viewport = FadeOutViewport.Get())
	{
		Viewport->RemoveViewportWidgetContent(FadeOutRoot.ToSharedRef());
	}
	FadeOutRoot.Reset();
	FadeOutViewport.Reset();
}

void UULSLoadingScreenSubsystem::HandleSeamlessTravelStart(UWorld* /*World*/, const FString& LevelName)
{
	if (!bEnabled)
	{
		return;
	}
	UGameViewportClient* Viewport = GetGameInstance() ? GetGameInstance()->GetGameViewportClient() : nullptr;
	if (!Viewport)
	{
		return;
	}

	// Same data as a normal load (tips, preloaded slides, shared state); the MoviePlayer setup it also
	// does is harmless - the next blocking load sets it up again.
	HandlePreLoadMap(LevelName);
	const UULSLoadingScreenSettings* Settings = UULSLoadingScreenSettings::Get();

	// Cancel the game DPI scale like the fade-out overlay, so the screen looks the same as during a normal load.
	float InverseDPIScale = 1.f;
	FVector2D ViewportSize = FVector2D::ZeroVector;
	Viewport->GetViewportSize(ViewportSize);
	if (ViewportSize.X >= 1.f && ViewportSize.Y >= 1.f)
	{
		const float DPIScale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(
			FIntPoint(FMath::RoundToInt(ViewportSize.X), FMath::RoundToInt(ViewportSize.Y)));
		if (DPIScale > KINDA_SMALL_NUMBER)
		{
			InverseDPIScale = 1.f / DPIScale;
		}
	}

	if (SeamlessRoot.IsValid() && SeamlessViewport.IsValid())
	{
		SeamlessViewport->RemoveViewportWidgetContent(SeamlessRoot.ToSharedRef());
	}
	SeamlessRoot =
		SNew(SDPIScaler)
		.DPIScale(InverseDPIScale)
		[
			SNew(SULSLoadingScreenWidget)
			.Mode(SULSLoadingScreenWidget::EMode::Loading)
			.Tips(ShownTips)
			.TipTitle(Settings->TipTitle)
			.Images(ShownBrushes)
			.SharedState(SharedState)
			.TipCycleInterval(Settings->TipCycleInterval)
			.TipFadeDuration(Settings->TipFadeDuration)
			.ImageSlideInterval(Settings->ImageSlideInterval)
			.CrossfadeDuration(Settings->CrossfadeDuration)
			.ImageZoomRate(Settings->ImageZoomRate)
			.FadeDuration(Settings->FadeInDuration)
			.TitleFontSize(Settings->TitleFontSize)
			.TipFontSize(Settings->TipFontSize)
			.Backdrop(EULSLoadingBackdrop::Image)
			.bBlur(Settings->bBlurBackground)
			.ThrobberRadius(Settings->ThrobberRadius)
			.ThrobberNumPieces(Settings->ThrobberNumPieces)
			.ThrobberPeriod(Settings->ThrobberPeriod)
			.ThrobberColor(Settings->ThrobberColor)
			.ImageStretch(ToSlateStretch(Settings->ImageStretch))
		];
	SeamlessViewport = Viewport;
	SeamlessTarget = FPackageName::GetShortName(LevelName);
	Viewport->AddViewportWidgetContent(SeamlessRoot.ToSharedRef(), ULSLoadingScreen_OverlayZOrder);
}

void UULSLoadingScreenSubsystem::HandlePostLoadMapWithWorld(UWorld* World)
{
	// Only the destination of a running seamless travel ends the overlay (the transition map loads first).
	if (!SeamlessRoot.IsValid() || !World || UWorld::RemovePIEPrefix(World->GetMapName()) != SeamlessTarget)
	{
		return;
	}
	if (SeamlessViewport.IsValid())
	{
		SeamlessViewport->RemoveViewportWidgetContent(SeamlessRoot.ToSharedRef());
	}
	SeamlessRoot.Reset();
	SeamlessViewport.Reset();
	// Fade out from the same slide and tip, exactly like after a MoviePlayer load.
	HandleMoviePlaybackFinished();
}

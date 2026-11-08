// Dreamrise Studios™ is a trade name owned and operated by Encanto Invest spol. s r. o.
// © 2025 Encanto Invest spol. s r. o. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ULSLoadingScreenSubsystem.generated.h"

struct FStreamableHandle;
class UGameViewportClient;
class UTexture2D;

/** Fired on the game thread when a loading screen begins and ends. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FULSLoadingScreenEvent);

/**
 * Drives the Ultimate Loading Screen (slideshow/video + tips) on every map
 * transition.
 *
 * Hooks FCoreUObjectDelegates::PreLoadMap and hands a Slate widget to the
 * MoviePlayer, which keeps it ticking and rendering on the Slate loading thread
 * while the game thread is blocked in the load. Slideshow textures are
 * async-preloaded at game instance startup so they are resident before the
 * first transition - the loading screen itself can never load anything.
 *
 * Configure via Project Settings -> Plugins -> Ultimate Loading Screen, or
 * toggle/observe it at runtime through this subsystem.
 *
 * Note: the MoviePlayer does not run in PIE - test in standalone game or a
 * packaged build.
 */
UCLASS()
class ULTIMATELOADINGSCREEN_API UULSLoadingScreenSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** Returns the loading screen subsystem for the world's game instance, or null. */
	UFUNCTION(BlueprintCallable, Category = "Ultimate Loading Screen",
		meta = (WorldContext = "WorldContextObject"))
	static UULSLoadingScreenSubsystem* Get(const UObject* WorldContextObject);

	/**
	 * Broadcast on the game thread the moment a loading screen is set up for a
	 * map transition (good for pausing audio, lowering tick rates, etc.).
	 */
	UPROPERTY(BlueprintAssignable, Category = "Ultimate Loading Screen")
	FULSLoadingScreenEvent OnLoadingScreenBegin;

	/**
	 * Broadcast on the game thread when the load completes (the MoviePlayer hands
	 * off, before/independent of the cosmetic fade-out). Paired with
	 * OnLoadingScreenBegin: every Begin is balanced by exactly one End before the
	 * next Begin - if a transition is superseded or the movie player never signals
	 * completion, the pending End is delivered at the start of the next transition.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Ultimate Loading Screen")
	FULSLoadingScreenEvent OnLoadingScreenEnd;

	/**
	 * Enable or disable the loading screen at runtime. Takes effect from the next
	 * map transition; does not affect a screen already on screen. Initialised
	 * from the project setting.
	 */
	UFUNCTION(BlueprintCallable, Category = "Ultimate Loading Screen")
	void SetLoadingScreenEnabled(bool bInEnabled) { bEnabled = bInEnabled; }

	/** Whether a loading screen will be shown on the next map transition. */
	UFUNCTION(BlueprintPure, Category = "Ultimate Loading Screen")
	bool IsLoadingScreenEnabled() const { return bEnabled; }

	/** True between the load starting and the MoviePlayer handing off. */
	UFUNCTION(BlueprintPure, Category = "Ultimate Loading Screen")
	bool IsLoadingScreenActive() const { return bScreenActive; }

	//~ Begin USubsystem
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End USubsystem

private:
	/** PreLoadMap handler - builds the widget and registers it with the MoviePlayer. */
	void HandlePreLoadMap(const FString& MapName);

	/** Ash: seamless travel loads without the MoviePlayer; show the same widget as a viewport overlay instead. */
	void HandleSeamlessTravelStart(UWorld* World, const FString& LevelName);

	/** Ash: destination of a seamless travel loaded - remove the overlay and fade out like after a normal load. */
	void HandlePostLoadMapWithWorld(UWorld* World);

	/**
	 * Fired on the game thread when the MoviePlayer stops. Hands the screen
	 * over to a viewport-overlay copy that fades out from the same visual
	 * state, instead of the hard cut the MoviePlayer does by itself.
	 */
	void HandleMoviePlaybackFinished();

	/**
	 * Fired by the fade-out widget from inside its own Tick when the fade
	 * completes. Detaches the overlay and defers the viewport removal to the
	 * next tick, so the widget tree is not mutated mid-Slate-traversal.
	 */
	void OnFadeOutComplete();

	/** Immediately removes the fade-out overlay. Safe-context callers only (not during Slate tick/paint). */
	void RemoveFadeOutOverlay();

	/**
	 * Async-requests the slideshow textures and pins them for the game instance
	 * lifetime. Idempotent: a no-op once a request is in flight. Called at startup
	 * when enabled, and lazily on the first transition after a runtime enable so
	 * SetLoadingScreenEnabled(true) never leaves the slideshow with no images.
	 */
	void RequestImagePreload();

	/** Force a texture's full mips resident AND record it, so Deinitialize clears exactly the ones we forced. */
	void ForceTextureResident(UTexture2D* Texture);

	FDelegateHandle PreLoadMapHandle;
	FDelegateHandle MovieFinishedHandle;
	FDelegateHandle SeamlessStartHandle;
	FDelegateHandle PostLoadMapHandle;

	/** Ash: overlay shown during a seamless travel, the viewport it went on, and the map it waits for. */
	TSharedPtr<class SWidget> SeamlessRoot;
	TWeakObjectPtr<UGameViewportClient> SeamlessViewport;
	FString SeamlessTarget;

	/** Keeps slideshow textures resident for the game instance lifetime. */
	TSharedPtr<FStreamableHandle> ImagePreloadHandle;

	/** Exactly the textures we set bForceMiplevelsToBeResident on, so Deinitialize clears them precisely. */
	TArray<TWeakObjectPtr<UTexture2D>> ForcedResidentTextures;

	/** Slideshow/tip state mirrored by the loading widget for the fade-out handoff. */
	TSharedPtr<struct FULSLoadingScreenSharedState> SharedState;

	/** Data the active loading screen was built with, reused by the fade-out overlay. */
	TArray<FText> ShownTips;
	TArray<TSharedPtr<class FDeferredCleanupSlateBrush>> ShownBrushes;

	/** Root widget added to the game viewport for the fade-out (a DPI-cancelling wrapper). */
	TSharedPtr<class SWidget> FadeOutRoot;

	/** The exact viewport FadeOutRoot was added to, so it is always removed from the same one. */
	TWeakObjectPtr<UGameViewportClient> FadeOutViewport;

	/** True between PreLoadMap and the movie-finished handoff. Drives the fade-out. */
	bool bScreenActive = false;

	/**
	 * True after OnLoadingScreenBegin is broadcast until its matching
	 * OnLoadingScreenEnd. Kept separate from bScreenActive (which drives the
	 * cosmetic fade-out) so the Begin/End pair stays balanced even when the movie
	 * player never signals completion.
	 */
	bool bEndPending = false;

	/** Runtime enable flag, initialised from the project setting; see SetLoadingScreenEnabled. */
	bool bEnabled = true;
};

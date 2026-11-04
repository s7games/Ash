// Dreamrise Studios™ is a trade name owned and operated by Encanto Invest spol. s r. o.
// © 2025 Encanto Invest spol. s r. o. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

/**
 * Runtime module for the Ultimate Loading Screen plugin.
 *
 * The system is driven entirely by UULSLoadingScreenSubsystem (a game instance
 * subsystem), so the module itself has no startup work to do - it exists to give
 * the plugin a real module identity and a home for any future global wiring.
 */
class FUltimateLoadingScreenModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override {}
	virtual void ShutdownModule() override {}
	//~ End IModuleInterface
};

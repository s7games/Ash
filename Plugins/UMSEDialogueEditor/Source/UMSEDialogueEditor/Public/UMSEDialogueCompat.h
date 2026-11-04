// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Misc/EngineVersionComparison.h"

/**
 * Engine-version shims for UE 5.4 - 5.8.
 *
 * Every difference the plugin depends on is centralised here rather than scattered
 * through the implementation, so supporting a new engine version means editing one
 * file.
 *
 * 5.6 began migrating Slate and graph coordinates from FVector2D to FVector2f. The
 * FVector2D overloads still exist on 5.6+ but are marked with
 * UE_SLATE_DEPRECATED_VECTOR_VIRTUAL_FUNCTION, so overriding them there would raise
 * deprecation warnings - which are errors in most build configurations.
 *
 * Verified directly against installed engine headers:
 *   5.4 - FVector2D only
 *   5.7 - both, FVector2D deprecated
 *   5.8 - both, FVector2D deprecated
 */
#if UE_VERSION_OLDER_THAN(5, 6, 0)
	/** Parameter type for UEdGraphSchema / FEdGraphSchemaAction location arguments. */
	#define UMSE_GRAPH_LOCATION_ARG const FVector2D
	#define UMSE_GRAPH_LOCATION_TO_VECTOR2D(Location) (Location)
#else
	#define UMSE_GRAPH_LOCATION_ARG const FVector2f&
	#define UMSE_GRAPH_LOCATION_TO_VECTOR2D(Location) (FVector2D((Location).X, (Location).Y))
#endif

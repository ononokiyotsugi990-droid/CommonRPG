// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "CoreMinimal.h"

// Check the import root before enumerating files. File reads also verify the final handle.
CHARACTERCORE_API bool IsCharacterLocalDirectory(const FString& Directory);

#if WITH_DEV_AUTOMATION_TESTS
CHARACTERCORE_API bool TestCharacterFileBoundary(const FString& Directory, const FString& Leaf);
#endif

// Read one plain disk file from a trusted local directory. No path components in Leaf.
CHARACTERCORE_API bool ReadCharacterLocalFile(const FString& Directory, const FString& Leaf,
    int32 Limit, TArray64<uint8>& Bytes);

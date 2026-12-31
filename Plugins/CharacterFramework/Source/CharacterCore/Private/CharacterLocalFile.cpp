// SPDX-License-Identifier: MPL-2.0
#include "CharacterLocalFile.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"

static bool MatchesFinalPath(HANDLE File, const FString& Path)
{
    const FString Expected = TEXT("\\\\?\\") + Path;
    TArray<WCHAR> Final;
    Final.SetNumUninitialized(Expected.Len() + 1);
    if (GetFinalPathNameByHandleW(File, Final.GetData(), Final.Num(), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS)
        != DWORD(Expected.Len()) || !Expected.Equals(Final.GetData(), ESearchCase::IgnoreCase))
        return false;
    return true;
}
#endif

bool IsCharacterLocalDirectory(const FString& Directory)
{
#if PLATFORM_WINDOWS
    if (Directory.IsEmpty()) return false;
    FString Path = FPaths::ConvertRelativePathToFull(Directory);
    FPaths::MakePlatformFilename(Path);
    if (Path.Len() < 4 || Path[1] != ':' || Path[2] != '\\' || GetDriveTypeW(*Path.Left(3)) != DRIVE_FIXED)
        return false;
    for (int32 I = 3; I <= Path.Len(); ++I)
    {
        if (I != Path.Len() && Path[I] != '\\') continue;
        const DWORD Flags = GetFileAttributesW(*Path.Left(I));
        if (!(Flags & FILE_ATTRIBUTE_DIRECTORY) || (Flags & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    }
    return true;
#else
    return false;
#endif
}

bool ReadCharacterLocalFile(const FString& Directory, const FString& Leaf, int32 Limit, TArray64<uint8>& Bytes)
{
    Bytes.Reset();
#if PLATFORM_WINDOWS
    if (Directory.IsEmpty() || Leaf.IsEmpty() || Leaf.Len() > 120 || Leaf.Contains(TEXT("..")) || Limit <= 0)
        return false;
    for (TCHAR C : Leaf)
        if (!FChar::IsAlnum(C) && C != '_' && C != '-' && C != '.') return false;

    FString Path = FPaths::ConvertRelativePathToFull(Directory / Leaf);
    FPaths::MakePlatformFilename(Path);
    if (!IsCharacterLocalDirectory(Directory)) return false;

    // Use a literal drive path so a DOS device name cannot redirect the open.
    const FString LiteralPath = TEXT("\\\\?\\") + Path;
    HANDLE File = CreateFileW(*LiteralPath, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (File == INVALID_HANDLE_VALUE) return false;
    ON_SCOPE_EXIT { CloseHandle(File); };
    BY_HANDLE_FILE_INFORMATION Info{};
    if (GetFileType(File) != FILE_TYPE_DISK || !GetFileInformationByHandle(File, &Info) ||
        (Info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) ||
        Info.nNumberOfLinks != 1 || Info.nFileSizeHigh || !Info.nFileSizeLow || Info.nFileSizeLow > uint32(Limit))
        return false;

    // Compare the *whole* resolved name, including the leaf, on the same handle used for reading.
    if (!MatchesFinalPath(File, Path)) return false;

    Bytes.SetNumUninitialized(Info.nFileSizeLow);
    DWORD Count = 0;
    if (ReadFile(File, Bytes.GetData(), Info.nFileSizeLow, &Count, nullptr) && Count == Info.nFileSizeLow)
        return true;
    Bytes.Reset();
#endif
    return false;
}

#if WITH_DEV_AUTOMATION_TESTS
bool TestCharacterFileBoundary(const FString& Directory, const FString& Leaf)
{
#if PLATFORM_WINDOWS
    FString Path = FPaths::ConvertRelativePathToFull(Directory / Leaf);
    FPaths::MakePlatformFilename(Path);
    HANDLE File = CreateFileW(*Path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (File == INVALID_HANDLE_VALUE) return false;
    const bool Correct = MatchesFinalPath(File, Path) &&
        !MatchesFinalPath(File, FPaths::GetPath(Path) + TEXT("_other\\") + Leaf);
    CloseHandle(File);
    return Correct;
#else
    return false;
#endif
}
#endif

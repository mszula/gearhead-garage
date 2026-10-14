// SPDX-License-Identifier: GPL-3.0-or-later
// Where the game's data may be beyond the usual folders, and asking the player for it
#ifndef PLATFORM_DATA_SEARCH_H
#define PLATFORM_DATA_SEARCH_H

#include <string>
#include <vector>

namespace Platform {

/**
 * Folders that may hold the game besides the program's own: the folder a macOS .app sits in
 * (from @p baseDir, the program's directory), the usual install folders of the original on
 * Windows, then the mounted discs and drives (/Volumes on macOS; the drive letters on Windows,
 * CD drives first; /media, /run/media and /mnt on Linux). The caller tries each and its "data"
 * subfolder.
 */
std::vector<std::string> mediaFolders(const std::string &baseDir);

/** The folder that holds the macOS bundle @p path is in ("/A/Game.app/Contents/Resources/" -> "/A"); empty if none */
std::string appBundleFolder(const std::string &path);

/**
 * Asks for a folder with the system's folder dialog (AppleScript on macOS, PowerShell on
 * Windows, zenity or kdialog on Linux); empty when there is no dialog or it was cancelled
 */
std::string pickFolder(const std::string &prompt);

} // namespace Platform

#endif

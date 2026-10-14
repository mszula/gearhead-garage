// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <cstdlib>
#include <string>

#include "platform/data_search.h"
#include "platform/fs.h"

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

namespace Platform {

namespace {

#if defined(__APPLE__) || (defined(__linux__) && !defined(__ANDROID__))
/** The subfolders of @p parent (hidden ones left out) */
void addChildren(const std::string &parent, std::vector<std::string> &out) {
	for (const std::string &name : listDirectory(parent)) {
		const std::string path = joinPath(parent, name);
		if (!name.empty() && name[0] != '.' && isDirectory(path))
			out.push_back(path);
	}
}
#endif

#if !defined(_WIN32)
/** The first line a command prints, without the line end and a trailing slash */
std::string firstLine(const std::string &command) {
#if defined(__APPLE__) || (defined(__linux__) && !defined(__ANDROID__))
	FILE *p = popen(command.c_str(), "r");
#else
	FILE *p = nullptr;
	(void)command;
#endif
	if (!p)
		return std::string();
	char buf[2048];
	std::string line;
	if (std::fgets(buf, sizeof(buf), p))
		line = buf;
#if defined(__APPLE__) || (defined(__linux__) && !defined(__ANDROID__))
	pclose(p);
#endif
	while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
		line.pop_back();
	while (line.size() > 1 && line.back() == '/')
		line.pop_back();
	return line;
}
#endif

/** @p s for a single-quoted shell (or AppleScript / PowerShell) string: no quotes inside */
std::string unquoted(const std::string &s) {
	std::string out;
	for (char c : s)
		if (c != '\'' && c != '"' && c != '\\' && c != '`' && c != '$')
			out += c;
	return out;
}

} // namespace

std::string appBundleFolder(const std::string &path) {
	std::string p = path;
	while (!p.empty()) {
		while (p.size() > 1 && p.back() == '/')
			p.pop_back();
		const std::size_t slash = p.rfind('/');
		if (slash == std::string::npos)
			return std::string();
		const std::string last = p.substr(slash + 1);
		if (last.size() > 4 && last.compare(last.size() - 4, 4, ".app") == 0)
			return slash == 0 ? std::string("/") : p.substr(0, slash);
		if (slash == 0)
			return std::string();
		p.erase(slash);
	}
	return std::string();
}

std::vector<std::string> mediaFolders(const std::string &baseDir) {
	std::vector<std::string> out;
#if defined(__APPLE__)
	// Next to the bundle: the player can put "data" there without opening the package
	const std::string app = appBundleFolder(baseDir);
	if (!app.empty())
		out.push_back(app);
	// Every disc, disk image and drive is mounted under /Volumes
	addChildren("/Volumes", out);
#elif defined(_WIN32)
	(void)baseDir;
	// The original's install folders
	for (const char *env : { "ProgramFiles(x86)", "ProgramFiles" }) {
		if (const char *pf = std::getenv(env)) {
			out.push_back(joinPath(joinPath(pf, "Snap-on"), "Gearhead Garage"));
			out.push_back(joinPath(pf, "Gearhead Garage"));
		}
	}
	// The drives, CD drives first; no "insert a disk" box for an empty drive
	const UINT oldMode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
	const DWORD drives = GetLogicalDrives();
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 2; i < 26; i++) { // not the floppy drives A: and B:
			if (!(drives & (1u << i)))
				continue;
			const char root[4] = { (char)('A' + i), ':', '\\', 0 };
			const bool cd = GetDriveTypeA(root) == DRIVE_CDROM;
			if (cd == (pass == 0))
				out.push_back(std::string(root, 2) + "/");
		}
	}
	SetErrorMode(oldMode);
#elif defined(__linux__) && !defined(__ANDROID__)
	(void)baseDir;
	// Where desktops and handhelds mount discs, USB sticks and SD cards
	std::vector<std::string> parents;
	if (const char *user = std::getenv("USER")) {
		parents.push_back(joinPath("/media", user));
		parents.push_back(joinPath("/run/media", user));
	}
	parents.push_back("/run/media");
	parents.push_back("/media");
	parents.push_back("/mnt");
	for (const std::string &parent : parents)
		addChildren(parent, out);
#else
	(void)baseDir;
#endif
	return out;
}

std::string pickFolder(const std::string &prompt) {
	const std::string text = unquoted(prompt);
#if defined(__APPLE__)
	return firstLine("osascript -e 'tell application \"Finder\" to activate' -e 'POSIX path of (choose folder with prompt \"" +
	                 text + "\")' 2>/dev/null");
#elif defined(_WIN32)
	// The shell's folder dialog (no PowerShell window); UTF-8 like the rest of the file layer
	const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	std::wstring title(text.begin(), text.end());
	BROWSEINFOW bi = {};
	bi.lpszTitle = title.c_str();
	bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_NONEWFOLDERBUTTON;
	std::string picked;
	if (PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&bi)) {
		wchar_t path[MAX_PATH];
		if (SHGetPathFromIDListW(id, path)) {
			const int n = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
			if (n > 1) {
				picked.resize(n - 1);
				WideCharToMultiByte(CP_UTF8, 0, path, -1, &picked[0], n, nullptr, nullptr);
			}
		}
		CoTaskMemFree(id);
	}
	if (SUCCEEDED(com))
		CoUninitialize();
	return picked;
#elif defined(__linux__) && !defined(__ANDROID__)
	std::string picked = firstLine("zenity --file-selection --directory --title='" + text + "' 2>/dev/null");
	if (picked.empty())
		picked = firstLine("kdialog --getexistingdirectory ~ --title '" + text + "' 2>/dev/null");
	return picked;
#else
	(void)text;
	return std::string();
#endif
}

} // namespace Platform

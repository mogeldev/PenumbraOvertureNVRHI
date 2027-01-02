/*
 * This file is part of Penumbra: Overture NVRHI.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See COPYING.txt.
 */

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <knownfolders.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

#include "Setup.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;

static const char *gpFolderName = "Penumbra Overture NVRHI";
static const char *gpGame = "PenumbraOverture.exe";

//////////////////////////////////////////////////////////////////////////
// PATHS
//////////////////////////////////////////////////////////////////////////

static fs::path ToPath(const std::string &asPath) { return fs::u8path(asPath); }

static std::wstring ToLower(std::wstring asText)
{
	std::transform(asText.begin(), asText.end(), asText.begin(), [](wchar_t c) { return (wchar_t)std::towlower(c); });
	return asText;
}

static fs::path GetKnownFolder(const KNOWNFOLDERID &aId)
{
	PWSTR pPath = nullptr;
	fs::path result;
	if(SUCCEEDED(SHGetKnownFolderPath(aId, KF_FLAG_DONT_VERIFY, nullptr, &pPath))) result = pPath;
	CoTaskMemFree(pPath);
	return result;
}

// The parts of a path, so that upper case, links and slashes make no difference.
static std::vector<std::wstring> GetParts(const fs::path &aPath)
{
	std::error_code error;
	fs::path full = fs::weakly_canonical(aPath, error);
	if(error) full = aPath.lexically_normal();
	std::vector<std::wstring> vParts;
	for(const fs::path &part : full) if(!part.empty()) vParts.push_back(ToLower(part.wstring()));
	return vParts;
}

static bool IsSame(const fs::path &aA, const fs::path &aB) { return GetParts(aA) == GetParts(aB); }

static bool IsInside(const fs::path &aPath, const fs::path &aFolder)
{
	const std::vector<std::wstring> vPath = GetParts(aPath), vFolder = GetParts(aFolder);
	return vPath.size() >= vFolder.size() && std::equal(vFolder.begin(), vFolder.end(), vPath.begin());
}

static bool IsFile(const fs::path &aPath) { std::error_code error; return fs::is_regular_file(aPath, error); }

// Is there something in the folder that does not belong to an older version?
static bool HasOtherFiles(const fs::path &aFolder)
{
	std::error_code error;
	return fs::is_directory(aFolder, error) && !fs::is_empty(aFolder, error) && !IsFile(aFolder / gpGame);
}

//////////////////////////////////////////////////////////////////////////
// ORIGINAL GAME
//////////////////////////////////////////////////////////////////////////

std::string FindGameData(const std::string &asFolder, std::string &asError)
{
	asError.clear();
	const fs::path folder = ToPath(asFolder);
	std::error_code error;
	if(asFolder.empty() || !fs::is_directory(folder, error))
	{
		asError = asFolder.empty() ? "Choose the folder of the original game." : "This folder does not exist.";
		return "";
	}
	bool bOther = false;
	for(const fs::path &data : {folder, folder / "redist"})
	{
		if(!IsFile(data / "resources.cfg")) continue;
		// The later games have a resources.cfg too, but not this level.
		if(IsFile(data / "materials.cfg") && IsFile(data / "maps/level00_01_boat_cabin.dae")) return data.u8string();
		bOther = true;
	}
	asError = bOther ? "This is not Penumbra: Overture, or some of its files are missing." : "There is no Penumbra: Overture in this folder.";
	return "";
}

std::string FindSteamGame()
{
	wchar_t vSteam[MAX_PATH];
	DWORD lSize = sizeof(vSteam);
	if(RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, vSteam, &lSize) != ERROR_SUCCESS) return "";

	std::vector<fs::path> vLibraries = {fs::path(vSteam)};
	std::ifstream file(vLibraries[0] / "steamapps/libraryfolders.vdf");
	std::string sLine;
	while(std::getline(file, sLine))
	{
		// "path"		"D:\\SteamLibrary"
		std::vector<std::string> vTexts;
		for(size_t i = 0; i < sLine.size(); ++i)
		{
			if(sLine[i] != '"') continue;
			std::string sText;
			for(++i; i < sLine.size() && sLine[i] != '"'; ++i)
			{
				if(sLine[i] == '\\' && i + 1 < sLine.size()) ++i;
				sText += sLine[i];
			}
			vTexts.push_back(sText);
		}
		if(vTexts.size() == 2 && vTexts[0] == "path") vLibraries.push_back(ToPath(vTexts[1]));
	}

	for(const fs::path &library : vLibraries)
	{
		std::string sError;
		const std::string sData = FindGameData((library / "steamapps/common/Penumbra Overture").make_preferred().u8string(), sError);
		if(!sData.empty()) return sData;
	}
	return "";
}

//////////////////////////////////////////////////////////////////////////
// TARGET
//////////////////////////////////////////////////////////////////////////

std::string GetDefaultTarget()
{
	// The game writes screenshots into its folder, so it has to be one without administrator rights.
	const fs::path folder = GetKnownFolder(FOLDERID_UserProgramFiles);
	return folder.empty() ? "" : (folder / gpFolderName).u8string();
}

bool IsSameFolder(const std::string &asA, const std::string &asB) { return IsSame(ToPath(asA), ToPath(asB)); }

std::string GetTargetIn(const std::string &asFolder, const std::string &asProgram)
{
	const fs::path folder = ToPath(asFolder);
	return (HasOtherFiles(folder) && !IsSame(folder, ToPath(asProgram)) ? folder / gpFolderName : folder).u8string();
}

std::string CheckTarget(const std::string &asTarget, const std::string &asData, const std::string &asProgram)
{
	if(asTarget.empty()) return "Choose a folder for the game.";
	const fs::path target = ToPath(asTarget);
	std::error_code error;
	if(!target.is_absolute() || !fs::exists(target.root_path(), error)) return "This is not a folder on this computer.";
	if(fs::exists(target, error) && !fs::is_directory(target, error)) return "There is a file with this name.";
	if(!asData.empty())
	{
		const fs::path data = ToPath(asData);
		const fs::path original = ToLower(data.filename().wstring()) == L"redist" ? data.parent_path() : data;
		if(IsInside(target, original) || IsInside(data, target)) return "This is the original game. Choose another folder, so that it stays as it is.";
	}
	if(HasOtherFiles(target) && !IsSame(target, ToPath(asProgram))) return "There are other files in this folder. Choose an empty or a new one.";
	return "";
}

//////////////////////////////////////////////////////////////////////////
// COPY
//////////////////////////////////////////////////////////////////////////

struct cCopy
{
	fs::path mSource;
	fs::path mName; // In the target
	uint64_t mlSize;
};
// The name in lower case is the key, so a later file takes the place of an earlier one.
typedef std::map<std::wstring, cCopy> tCopyMap;

static void AddFile(tCopyMap &aFiles, const fs::path &aRoot, const fs::path &aName)
{
	aFiles[ToLower(aName.wstring())] = {aRoot / aName, aName, (uint64_t)fs::file_size(aRoot / aName)};
}

static void AddFolder(tCopyMap &aFiles, const fs::path &aRoot, const char *apName)
{
	if(!fs::is_directory(aRoot / apName)) return;
	for(const fs::directory_entry &entry : fs::recursive_directory_iterator(aRoot / apName))
		if(entry.is_regular_file()) AddFile(aFiles, aRoot, entry.path().lexically_relative(aRoot));
}

void cInstall::Run(const std::string &asData, const std::string &asProgram, const std::string &asTarget)
{
	const fs::path data = ToPath(asData), program = ToPath(asProgram), target = ToPath(asTarget);
	std::vector<fs::path> vNewFiles, vNewFolders;
	fs::path current;
	try
	{
		tCopyMap mapFiles, mapProgram;
		for(const char *pFolder : {"billboards", "config", "core", "fonts", "graphics", "lights", "maps", "models", "music", "particles", "sounds", "textures"})
			AddFolder(mapFiles, data, pFolder);
		AddFile(mapFiles, data, "materials.cfg");

		// Only what belongs to the game, the zip may have been unpacked into a folder with other files.
		if(!IsFile(program / gpGame)) throw std::runtime_error("PenumbraOverture.exe is missing next to the launcher. Unpack the whole zip first.");
		AddFolder(mapProgram, program, "core");
		for(const char *pFile : {gpGame, "PenumbraLauncher.exe", "README.md", "COPYING.txt", "THIRD-PARTY-LICENSES.txt", "NVIDIA-DLSS-LICENSE.txt", "AMD-FSR-LICENSE.txt"})
			if(IsFile(program / pFile)) AddFile(mapProgram, program, pFile);
		for(const fs::directory_entry &entry : fs::directory_iterator(program))
			if(entry.is_regular_file() && ToLower(entry.path().extension().wstring()) == L".dll") AddFile(mapProgram, program, entry.path().filename());

		// The shaders of this project win over files of the game with the same name.
		const bool bSame = IsSame(program, target);
		for(const auto &file : mapProgram)
		{
			if(bSame) mapFiles.erase(file.first);
			else mapFiles[file.first] = file.second;
		}
		std::vector<cCopy> vFiles;
		for(const auto &file : mapFiles) vFiles.push_back(file.second);
		// The launcher looks for this one, so it comes when everything else is there.
		vFiles.push_back({data / "resources.cfg", "resources.cfg", (uint64_t)fs::file_size(data / "resources.cfg")});

		uint64_t lTotal = 0;
		for(const cCopy &file : vFiles) lTotal += file.mlSize;
		mlTotal = lTotal;

		const auto CreateFolder = [&](const fs::path &aFolder)
		{
			std::vector<fs::path> vMissing;
			for(fs::path folder = aFolder; !folder.empty() && !fs::exists(folder); folder = folder.parent_path())
			{
				vMissing.push_back(folder);
				if(folder == folder.parent_path()) break;
			}
			for(size_t i = vMissing.size(); i-- > 0;)
				if(fs::create_directory(vMissing[i])) vNewFolders.push_back(vMissing[i]);
		};
		current = target;
		CreateFolder(target);
		if(fs::space(target).available < lTotal + 50 * 1024 * 1024)
			throw std::runtime_error("There is not enough space. The game needs " + std::to_string(lTotal / (1024 * 1024) + 50) + " MB.");

		for(const cCopy &file : vFiles)
		{
			if(mbCancel) throw std::runtime_error("Cancelled.");
			current = target / file.mName;
			CreateFolder(current.parent_path());
			const bool bNew = !fs::exists(current);
			// With another name first, so that there is never half a file.
			fs::path part = current;
			part += ".part";
			if(!fs::exists(part)) vNewFiles.push_back(part);
			fs::copy_file(file.mSource, part, fs::copy_options::overwrite_existing);
			fs::permissions(part, fs::perms::owner_write, fs::perm_options::add);
			if(!bNew) fs::permissions(current, fs::perms::owner_write, fs::perm_options::add);
			fs::rename(part, current);
			if(bNew) vNewFiles.push_back(current);
			mlCopied += file.mlSize;
		}
	}
	catch(const fs::filesystem_error &error)
	{
		msError = "Could not copy " + (current.empty() ? std::string("the files") : current.u8string()) + " (error " + std::to_string(error.code().value()) + "). Close the game if it is running, or choose another folder.";
	}
	catch(const std::exception &error)
	{
		msError = error.what();
	}
	if(!msError.empty())
	{
		std::error_code error;
		for(const fs::path &file : vNewFiles) fs::remove(file, error);
		// Only works for empty ones, the last ones are inside of the others.
		for(size_t i = vNewFolders.size(); i-- > 0;) fs::remove(vNewFolders[i], error);
	}
	mbDone = true;
}

void cInstall::Start(const std::string &asData, const std::string &asProgram, const std::string &asTarget)
{
	Cancel();
	msError.clear();
	mbCancel = mbDone = false;
	mlCopied = mlTotal = 0;
	mThread = std::thread(&cInstall::Run, this, asData, asProgram, asTarget);
}

void cInstall::Cancel()
{
	mbCancel = true;
	if(mThread.joinable()) mThread.join();
}

bool cInstall::TakeResult(std::string &asError)
{
	if(!mThread.joinable() || !mbDone) return false;
	mThread.join();
	asError = msError;
	return true;
}

//////////////////////////////////////////////////////////////////////////
// WINDOWS
//////////////////////////////////////////////////////////////////////////

eRtxCard GetRtxCard(const std::string &asName)
{
	const auto Has = [&](const char *apText) { return asName.find(apText) != std::string::npos; };
	if(!Has("RTX")) return eRtxCard_None;
	// "RTX 2000 Ada" is newer than its number.
	if(Has("Ada") || Has("Blackwell")) return eRtxCard_New;
	return Has("RTX 20") || Has("RTX 30") || Has("RTX A") || Has("Quadro") || Has("TITAN") ? eRtxCard_Old : eRtxCard_New;
}

eRtxCard FindRtxCard()
{
	eRtxCard best = eRtxCard_None;
	DISPLAY_DEVICEW device = {};
	device.cb = sizeof(device);
	for(DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i)
		best = std::max(best, GetRtxCard(fs::path(device.DeviceString).u8string()));
	return best;
}

std::string GetDesktopLink()
{
	const fs::path folder = GetKnownFolder(FOLDERID_Desktop);
	return folder.empty() ? "" : (folder / (std::string(gpFolderName) + ".lnk")).u8string();
}

std::string CreateLink(const std::string &asLink, const std::string &asProgram)
{
	const fs::path program = ToPath(asProgram);
	const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	IShellLinkW *pLink = nullptr;
	IPersistFile *pFile = nullptr;
	HRESULT result = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pLink));
	if(SUCCEEDED(result)) result = pLink->SetPath(program.c_str());
	if(SUCCEEDED(result)) result = pLink->SetWorkingDirectory(program.parent_path().c_str());
	if(SUCCEEDED(result)) result = pLink->QueryInterface(IID_PPV_ARGS(&pFile));
	if(SUCCEEDED(result)) result = pFile->Save(ToPath(asLink).c_str(), TRUE);
	if(pFile) pFile->Release();
	if(pLink) pLink->Release();
	if(SUCCEEDED(init)) CoUninitialize();
	return SUCCEEDED(result) ? "" : "Could not create the desktop shortcut.";
}

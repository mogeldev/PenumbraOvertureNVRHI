/*
 * This file is part of Penumbra: Overture NVRHI.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See COPYING.txt.
 */

// The files of the first setup on Windows, without its window. It puts this
// program and the data of the original game together in a new folder. All paths
// are UTF-8.

#ifndef PENUMBRA_LAUNCHER_SETUP_H
#define PENUMBRA_LAUNCHER_SETUP_H

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

/** The data of the game in one of the Steam libraries, empty if there is none */
std::string FindSteamGame();
/**
 * Looks for the data of the game in a folder and in its folder "redist", where Steam has it.
 * \return the folder with the data, or empty and the reason in asError
 */
std::string FindGameData(const std::string &asFolder, std::string &asError);

std::string GetDefaultTarget();
/** A folder with other files in it gets a new one inside. */
std::string GetTargetIn(const std::string &asFolder, const std::string &asProgram);
/** \return why the game can not go there, or empty */
std::string CheckTarget(const std::string &asTarget, const std::string &asData, const std::string &asProgram);

bool IsSameFolder(const std::string &asA, const std::string &asB);

enum eRtxCard
{
	eRtxCard_None,
	/** GeForce RTX 20 and 30 and their siblings for work, slow with the models of DLSS 4.5 */
	eRtxCard_Old,
	eRtxCard_New
};
eRtxCard GetRtxCard(const std::string &asName);
/** The best one in this computer */
eRtxCard FindRtxCard();
std::string GetDesktopLink();
/** \return the error, or empty */
std::string CreateLink(const std::string &asLink, const std::string &asProgram);

/** Copies in a thread of its own. */
class cInstall
{
public:
	~cInstall() { Cancel(); }

	/** \param asProgram The folder of the launcher, it can also be the target. */
	void Start(const std::string &asData, const std::string &asProgram, const std::string &asTarget);
	/** Waits for the current file and removes the new ones. */
	void Cancel();

	bool IsRunning() const { return mThread.joinable() && !mbDone; }
	/** True once after the end */
	bool TakeResult(std::string &asError);
	float GetProgress() const { return mlTotal ? (float)((double)mlCopied / (double)mlTotal) : 0.0f; }

private:
	void Run(const std::string &asData, const std::string &asProgram, const std::string &asTarget);

	std::thread mThread;
	std::atomic<bool> mbCancel{false}, mbDone{false};
	std::atomic<uint64_t> mlCopied{0}, mlTotal{0};
	std::string msError;
};

#endif // PENUMBRA_LAUNCHER_SETUP_H

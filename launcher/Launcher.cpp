/*
 * This file is part of Penumbra: Overture NVRHI.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See COPYING.txt.
 */

// A window for all settings of the game. It edits the same settings.cfg as the
// game and starts it. Entries it does not know stay in the file.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_image/SDL_image.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <imgui_stdlib.h>

#include <AL/al.h>
#include <AL/alc.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "Implementation/KeySDL.h"
#include "Implementation/TinyXML/tinyxml.h"
#include "DefaultActions.h"

typedef std::vector<std::pair<std::string, std::string>> tChoices; // Text, value

//////////////////////////////////////////////////////////////////////////
// SETTINGS FILE
//////////////////////////////////////////////////////////////////////////

static TiXmlDocument *gpDoc = new TiXmlDocument;
static bool gbChanged = false;
static std::string gsStatus;
static std::string gsGameDir; // With a slash at the end, empty for the working directory
static std::vector<std::string> gvLevels;
static std::string gsDebugLevel; // Only for the next launch, never written to settings.cfg

static bool FileExists(const std::string &asPath)
{
	SDL_PathInfo info;
	return SDL_GetPathInfo(asPath.c_str(), &info) && info.type == SDL_PATHTYPE_FILE;
}

static bool FolderExists(const std::string &asPath)
{
	SDL_PathInfo info;
	return SDL_GetPathInfo(asPath.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

// The same folder as in cInit::Init.
static std::string GetSettingsFolder()
{
#ifdef _WIN32
	const char *pDocuments = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
	return std::string(pDocuments ? pDocuments : "") + "Penumbra Overture/Episode1/";
#else
	const char *pHome = SDL_getenv("HOME");
	const std::string sRoot = std::string(pHome ? pHome : ".") + "/.frictionalgames/";
	// The game moves the old folder to the new place, but only if the new one does not exist.
	const std::string sOld = sRoot + "Penumbra Overture/Episode1/";
	const std::string sNew = sRoot + "Penumbra/Overture/";
	return !FolderExists(sNew) && FolderExists(sOld) ? sOld : sNew;
#endif
}

static std::string Get(const char *apSection, const std::string &asName, const std::string &asDefault)
{
	const TiXmlElement *pSection = gpDoc->FirstChildElement(apSection);
	const char *pValue = pSection ? pSection->Attribute(asName.c_str()) : nullptr;
	return pValue ? pValue : asDefault;
}

static void Set(const char *apSection, const std::string &asName, const std::string &asValue)
{
	TiXmlElement *pSection = gpDoc->FirstChildElement(apSection);
	if(!pSection)
		pSection = gpDoc->InsertEndChild(TiXmlElement(apSection))->ToElement();

	const char *pOld = pSection->Attribute(asName.c_str());
	if(pOld && asValue == pOld) return;

	pSection->SetAttribute(asName.c_str(), asValue.c_str());
	gbChanged = true;
	gsStatus.clear();
}

static bool GetBool(const char *apSection, const char *apName, bool abDefault)
{
	return SDL_strcasecmp(Get(apSection, apName, abDefault ? "true" : "false").c_str(), "true") == 0;
}

static bool LoadFile(const std::string &asPath)
{
	void *pText = SDL_LoadFile(asPath.c_str(), nullptr);
	if(!pText) return false;

	delete gpDoc;
	gpDoc = new TiXmlDocument;
	gpDoc->Parse(static_cast<const char *>(pText));
	SDL_free(pText);
	return !gpDoc->Error() && gpDoc->FirstChildElement() != nullptr;
}

static void SetDesktopSize()
{
	if(const SDL_DisplayMode *pMode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay()))
	{
		// The size of the mode is in window units, the game uses pixels.
		Set("Screen", "Width", std::to_string((int)(pMode->w * pMode->pixel_density + 0.5f)));
		Set("Screen", "Height", std::to_string((int)(pMode->h * pMode->pixel_density + 0.5f)));
	}
}

static void Load()
{
	const std::string sFile = GetSettingsFolder() + "settings.cfg";
	if(LoadFile(sFile))
	{
		// The game sets the brightness of older files to 1 once, see cInit::Init.
		if(!GetBool("Graphics", "SDL3ShaderGammaInitializedV2", false))
			Set("Graphics", "Gamma", "1.000000");
		gbChanged = false;
		return;
	}

	const bool bBroken = FileExists(sFile);
	if(!LoadFile(gsGameDir + "config/default_settings.cfg"))
	{
		delete gpDoc;
		gpDoc = new TiXmlDocument;
	}
	SetDesktopSize();
	gbChanged = false;
	if(bBroken) gsStatus = "The settings file could not be read. These are the default settings.";
}

static bool Save()
{
	// Tells the game that the brightness is already for its new renderer.
	Set("Graphics", "SDL3ShaderGammaInitializedV2", "true");

	TiXmlPrinter printer;
	gpDoc->Accept(&printer);

	// A new file first, so that an error can not destroy the old one.
	const std::string sFolder = GetSettingsFolder();
	const std::string sFile = sFolder + "settings.cfg", sNew = sFile + ".new";
	if(!SDL_CreateDirectory(sFolder.c_str())
		|| !SDL_SaveFile(sNew.c_str(), printer.CStr(), printer.Size())
		|| !SDL_RenamePath(sNew.c_str(), sFile.c_str()))
	{
		gsStatus = std::string("Could not save: ") + SDL_GetError();
		return false;
	}
	gbChanged = false;
	gsStatus = "Saved.";
	return true;
}

//////////////////////////////////////////////////////////////////////////
// OPTIONS
//////////////////////////////////////////////////////////////////////////

enum eTab { eTab_Display, eTab_Graphics, eTab_RayTracing, eTab_Sound, eTab_Game, eTab_Controls, eTab_Advanced };
enum eOption { eOption_Bool, eOption_Int, eOption_Float, eOption_Choice, eOption_Text };

struct cOption
{
	eTab mTab;
	const char *mpLabel;
	const char *mpSection;
	const char *mpName;
	eOption mType;
	const char *mpDefault; // What the game uses without an entry
	const char *mpHelp;
	float mfMin, mfMax;
	tChoices mvChoices;
	bool (*mpEnabled)();
	const char *mpCost; // Change of the frame rate, see DrawCostNote
};

static bool UseVulkan() { return SDL_strcasecmp(Get("Graphics", "RenderBackend", "OpenGL").c_str(), "vulkan") == 0; }
static bool UseRayTracing() { return UseVulkan() && GetBool("Graphics", "RayTracing", false); }
static bool UseDlss() { return UseRayTracing() && SDL_strcasecmp(Get("Graphics", "DLSS", "Performance").c_str(), "off") != 0; }
static bool UseMultisampling() { return !UseDlss() || !FileExists(gsGameDir + "nvngx_dlss.dll"); }
static bool UsePostEffects() { return GetBool("Graphics", "PostEffects", true); }
static bool UseMotionBlur() { return UsePostEffects() && GetBool("Graphics", "MotionBlur", false); }
static bool SkipsMenu() { return !GetBool("Game", "ShowPreMenu", true) && !GetBool("Game", "ShowMenu", true); }

static std::vector<cOption> gvOptions = {
	{eTab_Display, "Full screen", "Screen", "FullScreen", eOption_Bool, "true", ""},
	{eTab_Display, "VSync", "Screen", "Vsync", eOption_Bool, "false", "No tearing, but the frame rate is limited to the one of the screen."},
	{eTab_Display, "Limit frame rate", "Graphics", "LimitFPS", eOption_Bool, "true", ""},
	{eTab_Display, "Brightness", "Graphics", "Gamma", eOption_Float, "1.000000", "", 0.1f, 3.0f},
	{eTab_Display, "Show frame rate", "Debug", "ShowFPS", eOption_Bool, "false", "Shows the frames per second in the game. F3 shows this and everything below at once."},
	{eTab_Display, "Show frame time", "Debug", "ShowFrameTime", eOption_Bool, "false", "The average and the longest frame of the last second."},
	{eTab_Display, "Show CPU and GPU time", "Debug", "ShowCPUGPUTime", eOption_Bool, "false", "How long they work for a frame. The time of the GPU needs Vulkan."},
	{eTab_Display, "Show draw calls", "Debug", "ShowDrawCalls", eOption_Bool, "false", "With the number of triangles."},
	{eTab_Display, "Show video memory", "Debug", "ShowVideoMemory", eOption_Bool, "false", "Needs Vulkan.", 0, 0, {}, UseVulkan},
	{eTab_Display, "Show renderer", "Debug", "ShowRenderer", eOption_Bool, "false", "With the graphics card, the resolution and DLSS."},
	{eTab_Display, "Show position", "Debug", "ShowPosition", eOption_Bool, "false", "The level and the position in it."},

	{eTab_Graphics, "Renderer", "Graphics", "RenderBackend", eOption_Choice, "OpenGL",
		"Vulkan needs a graphics card with Vulkan 1.3. Without one the game uses OpenGL.", 0, 0,
		{{"OpenGL", "OpenGL"}, {"Vulkan", "Vulkan"}}},
	{eTab_Graphics, "Shader quality", "Graphics", "ShaderQuality", eOption_Choice, "3", "", 0, 0,
		{{"Very low", "0"}, {"Low", "1"}, {"Medium", "2"}, {"High", "3"}}},
	{eTab_Graphics, "Texture quality", "Graphics", "TextureSizeLevel", eOption_Choice, "0", "", 0, 0,
		{{"High", "0"}, {"Medium", "1"}, {"Low", "2"}}},
	{eTab_Graphics, "Texture filter", "Graphics", "TextureFilter", eOption_Choice, "0", "", 0, 0,
		{{"Bilinear", "0"}, {"Trilinear", "1"}}},
	{eTab_Graphics, "Anisotropic filter", "Graphics", "TextureAnisotropy", eOption_Choice, "1.000000",
		"Makes textures sharper that are seen from the side.", 0, 0,
		{{"Off", "0"}, {"2x", "2"}, {"4x", "4"}, {"8x", "8"}, {"16x", "16"}}},
	{eTab_Graphics, "Multisampling", "Graphics", "FSAA", eOption_Choice, "0",
		"Smooth edges with every renderer. With ray tracing, smooth edges on the next tab are better. DLSS does not use it.", 0, 0,
		{{"Off", "0"}, {"2x", "2"}, {"4x", "4"}}, UseMultisampling},
	{eTab_Graphics, "Shadows", "Graphics", "Shadows", eOption_Choice, "0", "", 0, 0,
		{{"On", "0"}, {"Only static", "1"}, {"Off", "2"}}},
	{eTab_Graphics, "Post effects", "Graphics", "PostEffects", eOption_Bool, "true", "Bloom, motion blur, depth of field and the image trail."},
	{eTab_Graphics, "Bloom", "Graphics", "Bloom", eOption_Bool, "true", "", 0, 0, {}, UsePostEffects},
	{eTab_Graphics, "Depth of field", "Graphics", "DepthOfField", eOption_Bool, "true", "", 0, 0, {}, UsePostEffects},
	{eTab_Graphics, "Motion blur", "Graphics", "MotionBlur", eOption_Bool, "false", "", 0, 0, {}, UsePostEffects},
	{eTab_Graphics, "Motion blur strength", "Graphics", "MotionBlurAmount", eOption_Float, "0.300000", "", 0.0f, 1.0f, {}, UseMotionBlur},
	{eTab_Graphics, "Film grain", "Graphics", "NoiseFilter", eOption_Bool, "true", ""},
	{eTab_Graphics, "Refractions", "Graphics", "Refractions", eOption_Bool, "false", "Off in the original game."},

	{eTab_RayTracing, "Ray tracing", "Graphics", "RayTracing", eOption_Bool, "false",
		"Needs the Vulkan renderer and a graphics card with hardware ray tracing. Without one the game uses its normal light.", 0, 0, {}, UseVulkan, "-93% with everything on"},
	{eTab_RayTracing, "Soft shadows", "Graphics", "SoftShadows", eOption_Bool, "true", "", 0, 0, {}, UseRayTracing, "-4%"},
	{eTab_RayTracing, "Indirect light", "Graphics", "IndirectLight", eOption_Bool, "true", "Light that walls and floors throw back. Always on with Modern light.", 0, 0, {}, UseRayTracing, "-15%"},
	{eTab_RayTracing, "Modern light", "Graphics", "ModernLight", eOption_Bool, "true",
		"Brighter lamps, darker corners and automatic exposure. Turn it off for the light of the original game.", 0, 0, {}, UseRayTracing, "-2%"},
	{eTab_RayTracing, "Ambient light", "Graphics", "AmbientLight", eOption_Choice, "Off",
		"The original game brightens everything a little, also where no lamp shines. Needs Modern light. Choose Dim or Original if it is too dark.", 0, 0,
		{{"Off", "Off"}, {"Dim", "Dim"}, {"Original", "Original"}},
		[] { return UseRayTracing() && GetBool("Graphics", "ModernLight", true); }},
	{eTab_RayTracing, "Fence shadows", "Graphics", "FenceShadows", eOption_Bool, "true",
		"Shadows of fences, gratings and chains. Needs Modern light. Only costs frame rate near them.", 0, 0, {},
		[] { return UseRayTracing() && GetBool("Graphics", "ModernLight", true); }, "0 to -25%"},
	{eTab_RayTracing, "Light beams", "Graphics", "LightBeams", eOption_Bool, "true",
		"Dust in the air makes the light of lamps visible. Needs Modern light.", 0, 0, {},
		[] { return UseRayTracing() && GetBool("Graphics", "ModernLight", true); }, "-4%"},
	{eTab_RayTracing, "Reflections", "Graphics", "Reflections", eOption_Bool, "true", "On metal, wet rock, glass and water.", 0, 0, {}, UseRayTracing, "-11%"},
	{eTab_RayTracing, "Particles in reflections", "Graphics", "ReflectionEffects", eOption_Bool, "true",
		"Reflections also show particles and transparent objects. Part of the cost of Reflections.", 0, 0, {},
		[] { return UseRayTracing() && GetBool("Graphics", "Reflections", true); }, "-5%"},
	{eTab_RayTracing, "Smooth edges", "Graphics", "AntiAliasing", eOption_Bool, "true", "DLSS takes its place if it is on.", 0, 0, {}, UseRayTracing, "-13%"},
	{eTab_RayTracing, "DLSS", "Graphics", "DLSS", eOption_Choice, "Performance",
		"Draws fewer pixels and lets a neural network do the rest. Needs a GeForce RTX and the file nvngx_dlss.dll next to the game.", 0, 0,
		{{"Off", "Off"}, {"DLAA, all pixels (-50%)", "DLAA"}, {"Quality (0%)", "Quality"}, {"Balanced (+20%)", "Balanced"},
		 {"Performance (+50%)", "Performance"}, {"Ultra performance (+135%)", "UltraPerformance"}}, UseRayTracing},
	{eTab_RayTracing, "DLSS model", "Graphics", "DLSSModel", eOption_Choice, "Auto",
		"Super Resolution only. NVIDIA uses 4.5 for Performance and Ultra performance, and 4 for the others. Ray Reconstruction chooses its own model.", 0, 0,
		{{"Like NVIDIA", "Auto"}, {"DLSS 4", "4"}, {"DLSS 4.5", "4.5"}}, UseDlss},
	{eTab_RayTracing, "Ray Reconstruction", "Graphics", "RayReconstruction", eOption_Bool, "false",
		"Denoises reflections before tone mapping. Needs Modern light and the RR model from the driver or nvngx_dlssd.dll.", 0, 0, {},
		[] { return UseDlss() && GetBool("Graphics", "ModernLight", true); }, "-45%"},

	{eTab_Sound, "Volume", "Sound", "Volume", eOption_Float, "1.000000", "", 0.0f, 1.0f},
	{eTab_Sound, "Sound device", "Sound", "DeviceName", eOption_Choice, "NULL", ""}, // Filled in main
	{eTab_Sound, "Hardware sound", "Sound", "UseSoundHardware", eOption_Bool, "false", "Turn it off if the sound has errors."},

	{eTab_Game, "Language", "Game", "LanguageFile", eOption_Choice, "English.lang", "Saved games of another language do not work."}, // Filled in main
	{eTab_Game, "Difficulty", "Game", "Difficulty", eOption_Choice, "1", "", 0, 0, {{"Easy", "0"}, {"Normal", "1"}, {"Hard", "2"}}},
	{eTab_Game, "Subtitles", "Game", "Subtitles", eOption_Bool, "true", ""},
	{eTab_Game, "Crosshair", "Game", "ShowCrossHair", eOption_Bool, "false", ""},
	{eTab_Game, "Items flash", "Game", "FlashItems", eOption_Bool, "true", "Items flash shortly when you are near."},
	{eTab_Game, "No personal notes", "Game", "DisablePersonalNotes", eOption_Bool, "false", "Turns off the hints on what to do next."},
	{eTab_Game, "Quick save", "Game", "AllowQuickSave", eOption_Bool, "false", "Save with F4 and load with F5."},
	{eTab_Game, "Simple weapon swing", "Game", "SimpleWeaponSwing", eOption_Bool, "false", "Swing a weapon with a click instead of moving the mouse."},
	{eTab_Game, "Show intro", "Game", "ShowIntro", eOption_Bool, "true", ""},

	{eTab_Controls, "Mouse sensitivity", "Controls", "MouseSensitivity", eOption_Float, "1.000000", "", 0.2f, 5.0f},
	{eTab_Controls, "Invert mouse", "Controls", "InvertMouseY", eOption_Bool, "false", ""},
	{eTab_Controls, "Toggle crouch", "Controls", "ToggleCrouch", eOption_Bool, "true", "Press once to crouch instead of holding the button."},
	{eTab_Controls, "Gamepad sensitivity", "Controls", "GamepadSensitivity", eOption_Float, "1.200000", "", 0.2f, 5.0f},
	{eTab_Controls, "Gamepad dead zone", "Controls", "GamepadDeadzone", eOption_Float, "0.150000", "Raise it if the view moves on its own.", 0.0f, 0.5f},
	{eTab_Controls, "Invert gamepad", "Controls", "InvertGamepadY", eOption_Bool, "false", ""},

	{eTab_Advanced, "Physics accuracy", "Physics", "Accuracy", eOption_Choice, "2", "", 0, 0, {{"Low", "0"}, {"Medium", "1"}, {"High", "2"}}},
	{eTab_Advanced, "Physics updates per second", "Physics", "UpdatesPerSec", eOption_Float, "60.000000", "The game is made for 60.", 30.0f, 240.0f},
	{eTab_Advanced, "Sound channels", "Sound", "MaxSoundChannels", eOption_Int, "32", "", 8, 128},
	{eTab_Advanced, "Mono channels", "Sound", "MaxMonoChannelsHint", eOption_Int, "0", "0 lets the sound library decide.", 0, 256},
	{eTab_Advanced, "Stereo channels", "Sound", "MaxStereoChannelsHint", eOption_Int, "0", "0 lets the sound library decide.", 0, 256},
	{eTab_Advanced, "Sound thread", "Sound", "UseThreading", eOption_Bool, "true", ""},
	{eTab_Advanced, "Sound voice management", "Sound", "UseVoiceManagement", eOption_Bool, "true", ""},
	{eTab_Advanced, "Sound updates per second", "Sound", "StreamUpdateFreq", eOption_Int, "10", "The game uses at least 25.", 10, 200},
	{eTab_Advanced, "Sound buffer size", "Sound", "StreamBufferSize", eOption_Int, "16384", "In bytes. The game uses at least 16384.", 16384, 131072},
	{eTab_Advanced, "Sound buffers", "Sound", "StreamBufferCount", eOption_Int, "4", "", 2, 16},
	{eTab_Advanced, "Generic sound device", "Sound", "ForceGeneric", eOption_Bool, "false", ""},
	{eTab_Advanced, "Show start screens", "Game", "ShowPreMenu", eOption_Bool, "true", "The logos before the menu."},
	{eTab_Advanced, "Show main menu", "Game", "ShowMenu", eOption_Bool, "true", "Without start screens and menu, the game starts in the level below."},
	{eTab_Advanced, "Start level", "Map", "File", eOption_Text, "level00_01_boat_cabin.dae", "A file in the folder maps.", 0, 0, {}, SkipsMenu},
	{eTab_Advanced, "Start position", "Map", "StartPos", eOption_Text, "link1", "", 0, 0, {}, SkipsMenu},
	{eTab_Advanced, "Show health", "Debug", "ShowHealth", eOption_Bool, "false", ""},
	{eTab_Advanced, "Show sounds", "Debug", "ShowSoundsPlaying", eOption_Bool, "false", ""},
	{eTab_Advanced, "Debug interaction", "Debug", "DebugInteraction", eOption_Bool, "false", ""},
	{eTab_Advanced, "Log resources", "Debug", "LogResources", eOption_Bool, "false", ""},
	{eTab_Advanced, "Log sound", "Sound", "LowLevelLogging", eOption_Bool, "false", ""},
};

static cOption &FindOption(const char *apName)
{
	return *std::find_if(gvOptions.begin(), gvOptions.end(),
		[&](const cOption &a) { return strcmp(a.mpName, apName) == 0; });
}

static void FillChoices()
{
	tChoices &vDevices = FindOption("DeviceName").mvChoices;
	vDevices.push_back({"Default", "NULL"});
	if(alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT"))
	{
		// Names one after the other, an empty one is the end.
		const char *pName = alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER);
		for(; pName && *pName; pName += strlen(pName) + 1) vDevices.push_back({pName, pName});
	}

	tChoices &vLanguages = FindOption("LanguageFile").mvChoices;
	char **ppFiles = SDL_GlobDirectory((gsGameDir + "config").c_str(), "*.lang", SDL_GLOB_CASEINSENSITIVE, nullptr);
	for(int i = 0; ppFiles && ppFiles[i]; ++i)
	{
		const std::string sFile = ppFiles[i];
		vLanguages.push_back({sFile.substr(0, sFile.size() - 5), sFile});
	}
	SDL_free(ppFiles);

	const std::string sMaps = gsGameDir + "maps/";
	ppFiles = SDL_GlobDirectory(sMaps.c_str(), "*.dae", SDL_GLOB_CASEINSENSITIVE, nullptr);
	for(int i = 0; ppFiles && ppFiles[i]; ++i)
		if(FileExists(sMaps + ppFiles[i])) gvLevels.emplace_back(ppFiles[i]);
	SDL_free(ppFiles);
	std::sort(gvLevels.begin(), gvLevels.end());
}

//////////////////////////////////////////////////////////////////////////
// WIDGETS
//////////////////////////////////////////////////////////////////////////

static bool BeginRows(const char *apName)
{
	if(!ImGui::BeginTable(apName, 2, ImGuiTableFlags_SizingFixedFit)) return false;
	ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 14);
	ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
	return true;
}

static void Label(const char *apText)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(apText);
	ImGui::TableNextColumn();
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
}

static bool ToNumber(const std::string &asText, double &afNumber)
{
	char *pEnd;
	afNumber = SDL_strtod(asText.c_str(), &pEnd);
	return !asText.empty() && !*pEnd;
}

// The text of a value, or the value itself if it is not in the list.
static std::string GetChoiceText(const tChoices &avChoices, const std::string &asValue)
{
	std::string sText = asValue;
	double fValue, fChoice;
	for(const auto &choice : avChoices)
	{
		// Between two numbers the lower one counts, an anisotropy of 1 is off.
		if(ToNumber(asValue, fValue) && ToNumber(choice.second, fChoice) ? fChoice <= fValue
			: SDL_strcasecmp(choice.second.c_str(), asValue.c_str()) == 0)
			sText = choice.first;
	}
	return sText;
}

static void DrawOption(const cOption &aOption)
{
	const std::string sValue = Get(aOption.mpSection, aOption.mpName, aOption.mpDefault);
	const auto SetValue = [&](const std::string &asValue) { Set(aOption.mpSection, aOption.mpName, asValue); };

	ImGui::PushID(aOption.mpSection);
	ImGui::PushID(aOption.mpName);
	ImGui::BeginDisabled(aOption.mpEnabled && !aOption.mpEnabled());
	Label(aOption.mpLabel);

	switch(aOption.mType)
	{
	case eOption_Bool:
	{
		bool bValue = SDL_strcasecmp(sValue.c_str(), "true") == 0;
		if(ImGui::Checkbox("##value", &bValue)) SetValue(bValue ? "true" : "false");
		break;
	}
	case eOption_Int:
	{
		int lValue = SDL_atoi(sValue.c_str());
		if(ImGui::SliderInt("##value", &lValue, (int)aOption.mfMin, (int)aOption.mfMax, "%d", ImGuiSliderFlags_AlwaysClamp))
			SetValue(std::to_string(lValue));
		break;
	}
	case eOption_Float:
	{
		float fValue = (float)SDL_atof(sValue.c_str());
		if(ImGui::SliderFloat("##value", &fValue, aOption.mfMin, aOption.mfMax, "%.2f", ImGuiSliderFlags_AlwaysClamp))
			SetValue(std::to_string(fValue));
		break;
	}
	case eOption_Choice:
	{
		const std::string sText = GetChoiceText(aOption.mvChoices, sValue);
		if(ImGui::BeginCombo("##value", sText.c_str()))
		{
			for(const auto &choice : aOption.mvChoices)
				if(ImGui::Selectable(choice.first.c_str(), choice.first == sText)) SetValue(choice.second);
			ImGui::EndCombo();
		}
		break;
	}
	case eOption_Text:
	{
		std::string sNew = sValue;
		if(ImGui::InputText("##value", &sNew)) SetValue(sNew);
		break;
	}
	}

	if(aOption.mpCost)
	{
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "%s", aOption.mpCost);
	}
	if(aOption.mpHelp[0])
	{
		ImGui::SameLine();
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextDisabled("%s", aOption.mpHelp);
		ImGui::PopTextWrapPos();
	}
	ImGui::EndDisabled();
	ImGui::PopID();
	ImGui::PopID();
}

static void DrawOptions(eTab aTab)
{
	if(!BeginRows("options")) return;
	for(const cOption &option : gvOptions)
		if(option.mTab == aTab) DrawOption(option);
	ImGui::EndTable();
}

static void DrawCostNote()
{
	// Averages of two levels with DLSS model 4.5, each setting alone was turned off or changed.
	ImGui::PushTextWrapPos(0.0f);
	ImGui::TextDisabled("Percentages: rough change of the frame rate, measured with a GeForce RTX 2080 Ti at 2560 x 1440 and DLSS Quality. "
		"The ones of DLSS are compared to Off with smooth edges. They depend on the level and the graphics card.");
	ImGui::PopTextWrapPos();
}

static void DrawResolution()
{
	if(!BeginRows("resolution")) return;
	Label("Resolution");

	const std::string sNow = Get("Screen", "Width", "800") + " x " + Get("Screen", "Height", "600");
	if(ImGui::BeginCombo("##resolution", sNow.c_str()))
	{
		int lCount = 0;
		SDL_DisplayMode **ppModes = SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(), &lCount);
		std::vector<std::pair<int, int>> vSizes;
		for(int i = 0; i < lCount; ++i)
			vSizes.push_back({(int)(ppModes[i]->w * ppModes[i]->pixel_density + 0.5f), (int)(ppModes[i]->h * ppModes[i]->pixel_density + 0.5f)});
		SDL_free(ppModes);
		std::sort(vSizes.rbegin(), vSizes.rend());
		vSizes.erase(std::unique(vSizes.begin(), vSizes.end()), vSizes.end());

		for(const auto &size : vSizes)
		{
			const std::string sWidth = std::to_string(size.first), sHeight = std::to_string(size.second);
			const std::string sText = sWidth + " x " + sHeight;
			if(ImGui::Selectable(sText.c_str(), sText == sNow))
			{
				Set("Screen", "Width", sWidth);
				Set("Screen", "Height", sHeight);
			}
		}
		ImGui::EndCombo();
	}
	ImGui::EndTable();
}

//////////////////////////////////////////////////////////////////////////
// BUTTONS
//////////////////////////////////////////////////////////////////////////

// The action that waits for a button, or null.
static const cButtonHandlerAction *gpWaiting = nullptr;
static bool gbWaitingForGamepad = false;

static std::string GetKeyText(int alKey)
{
	// The game has no names for its keys, so look for the key of SDL.
	for(int i = 0; i < 128; ++i)
		if(SDLKeyToKey(i) == alKey) return SDL_GetKeyName((SDL_Keycode)i);
	for(int i = 0; i < SDL_SCANCODE_COUNT; ++i)
		if(SDLKeyToKey((int)SDL_SCANCODE_TO_KEYCODE(i)) == alKey) return SDL_GetKeyName(SDL_SCANCODE_TO_KEYCODE(i));
	return "Key " + std::to_string(alKey);
}

static std::string GetButtonText(const std::string &asType, int alValue)
{
	static const char *vMouse[] = {"Left mouse button", "Middle mouse button", "Right mouse button", "Wheel up", "Wheel down"};
	static const char *vGamepad[] = {"A", "B", "X", "Y", "Back", "Guide", "Start", "Left stick", "Right stick", "LB", "RB",
		"D-pad up", "D-pad down", "D-pad left", "D-pad right", "LT", "RT"};
	if(asType == "Keyboard") return GetKeyText(alValue & eKey_MASK);
	if(asType == "MouseButton" && alValue >= 0 && alValue < (int)SDL_arraysize(vMouse)) return vMouse[alValue];
	if(asType == "GamepadButton" && alValue >= 0 && alValue < (int)SDL_arraysize(vGamepad)) return vGamepad[alValue];
	return "-";
}

static std::string GetActionText(const std::string &asName)
{
	std::string sText; // "LeanLeft" to "Lean left"
	for(char c : asName)
	{
		if(!sText.empty() && SDL_isupper(c)) { sText += ' '; c = (char)SDL_tolower(c); }
		sText += c;
	}
	return sText;
}

static void DrawButtons(const cButtonHandlerAction *apActions, const char *apSection, bool abGamepad)
{
	const auto GetType = [&](const cButtonHandlerAction *p) { return Get(apSection, p->msName + "_Type", p->msType); };
	const auto GetValue = [&](const cButtonHandlerAction *p) { return SDL_atoi(Get(apSection, p->msName + "_Val", std::to_string(p->mlVal)).c_str()); };

	ImGui::TextDisabled("%s", abGamepad ? "Click an action, then press a button on the gamepad. Escape cancels."
		: "Click an action, then press a key or mouse button. Escape cancels.");
	if(!BeginRows(apSection)) return;
	for(const cButtonHandlerAction *pAction = apActions; pAction->msName != ""; ++pAction)
	{
		if(!pAction->mbConfig) continue;
		const std::string sText = GetButtonText(GetType(pAction), GetValue(pAction));

		std::string sAlso;
		for(const cButtonHandlerAction *pOther = apActions; pOther->msName != ""; ++pOther)
			if(pOther != pAction && pOther->mbConfig && sText != "-" && GetButtonText(GetType(pOther), GetValue(pOther)) == sText)
				sAlso += (sAlso.empty() ? "Also used for: " : ", ") + GetActionText(pOther->msName);

		ImGui::PushID(pAction->msName.c_str());
		Label(GetActionText(pAction->msName).c_str());
		if(ImGui::Button(gpWaiting == pAction ? "..." : sText.c_str(), ImVec2(ImGui::GetFontSize() * 14, 0)))
		{
			gpWaiting = pAction;
			gbWaitingForGamepad = abGamepad;
		}
		if(abGamepad && sText != "-")
		{
			ImGui::SameLine();
			if(ImGui::Button("Clear"))
			{
				Set(apSection, pAction->msName + "_Type", "None");
				Set(apSection, pAction->msName + "_Val", "-1");
			}
		}
		if(!sAlso.empty())
		{
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "%s", sAlso.c_str());
		}
		ImGui::PopID();
	}
	ImGui::EndTable();
}

// Gives the waiting action its button. The events do not go to the window then.
static void HandleWaiting(const SDL_Event &aEvent)
{
	const char *pType = nullptr;
	int lValue = -1;

	if(aEvent.type == SDL_EVENT_KEY_DOWN)
	{
		if(aEvent.key.key == SDLK_ESCAPE) { gpWaiting = nullptr; return; }
		const eKey key = SDLKeyToKey((int)aEvent.key.key);
		if(!gbWaitingForGamepad && key != eKey_NONE) { pType = "Keyboard"; lValue = key; }
	}
	else if(aEvent.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !gbWaitingForGamepad)
	{
		pType = "MouseButton";
		if(aEvent.button.button == SDL_BUTTON_LEFT) lValue = eMButton_Left;
		else if(aEvent.button.button == SDL_BUTTON_MIDDLE) lValue = eMButton_Middle;
		else if(aEvent.button.button == SDL_BUTTON_RIGHT) lValue = eMButton_Right;
	}
	else if(aEvent.type == SDL_EVENT_MOUSE_WHEEL && !gbWaitingForGamepad && aEvent.wheel.y != 0.0f)
	{
		pType = "MouseButton";
		lValue = aEvent.wheel.y > 0.0f ? eMButton_WheelUp : eMButton_WheelDown;
	}
	else if(aEvent.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && gbWaitingForGamepad)
	{
		pType = "GamepadButton"; // The same order as in SDL
		if(aEvent.gbutton.button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) lValue = aEvent.gbutton.button;
	}
	else if(aEvent.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && gbWaitingForGamepad && aEvent.gaxis.value > 16000)
	{
		pType = "GamepadButton";
		if(aEvent.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) lValue = eGamepadButton_LeftTrigger;
		else if(aEvent.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) lValue = eGamepadButton_RightTrigger;
	}

	if(!pType || lValue < 0) return;
	const char *pSection = gbWaitingForGamepad ? "GamepadKeys" : "Keys";
	Set(pSection, gpWaiting->msName + "_Type", pType);
	Set(pSection, gpWaiting->msName + "_Val", std::to_string(lValue));
	gpWaiting = nullptr;
}

//////////////////////////////////////////////////////////////////////////
// WINDOW
//////////////////////////////////////////////////////////////////////////

static void SetDefaults()
{
	gsDebugLevel.clear();
	// The default file of the game first, then the defaults in its code.
	TiXmlDocument *pNow = gpDoc;
	gpDoc = new TiXmlDocument;
	LoadFile(gsGameDir + "config/default_settings.cfg");
	std::vector<std::string> vValues;
	for(const cOption &option : gvOptions) vValues.push_back(Get(option.mpSection, option.mpName, option.mpDefault));
	delete gpDoc;
	gpDoc = pNow;

	for(size_t i = 0; i < gvOptions.size(); ++i) Set(gvOptions[i].mpSection, gvOptions[i].mpName, vValues[i]);
	SetDesktopSize();
	const auto SetButtons = [](const cButtonHandlerAction *apActions, const char *apSection)
	{
		for(; apActions->msName != ""; ++apActions)
		{
			if(!apActions->mbConfig) continue;
			Set(apSection, apActions->msName + "_Type", apActions->msType);
			Set(apSection, apActions->msName + "_Val", std::to_string(apActions->mlVal));
		}
	};
	SetButtons(gvDefaultActions, "Keys");
	SetButtons(gvDefaultGamepadActions, "GamepadKeys");
	gsStatus = "Default settings, not saved yet.";
}

// True if the launcher can close.
static bool StartGame(const std::string &asLevel)
{
	if(!asLevel.empty() && !FileExists(gsGameDir + "maps/" + asLevel))
	{
		gsStatus = "Level missing: " + asLevel;
		return false;
	}
	const char *pDebug = asLevel.empty() ? nullptr : "--debug-map";
	const char *pBase = SDL_GetBasePath();
#ifdef _WIN32
	const std::string sGame = std::string(pBase ? pBase : "") + "PenumbraOverture.exe";
	const char *vArgs[] = {sGame.c_str(), pDebug, asLevel.c_str(), nullptr};
	SDL_PropertiesID props = SDL_CreateProperties();
	SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)vArgs);
	if(!gsGameDir.empty())
		SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, gsGameDir.c_str());
	SDL_Process *pProcess = SDL_CreateProcessWithProperties(props);
	SDL_DestroyProperties(props);
	if(pProcess)
	{
		SDL_DestroyProcess(pProcess); // The game keeps running
		return true;
	}
	gsStatus = "Could not start " + sGame + ": " + SDL_GetError();
#else
	// Take the place of the launcher. An AppImage goes away when its first process ends.
	const std::string sGame = std::string(pBase ? pBase : "") + "PenumbraOverture";
	if(gsGameDir.empty() || chdir(gsGameDir.c_str()) == 0)
		execl(sGame.c_str(), sGame.c_str(), pDebug, asLevel.c_str(), (char *)nullptr);
	gsStatus = "Could not start " + sGame + ": " + strerror(errno);
#endif
	return false;
}

static void DrawDebug()
{
	ImGui::SeparatorText("Spawn in a level");
	if(gvLevels.empty())
	{
		ImGui::TextDisabled("No levels found. Check the maps folder in the game data.");
		return;
	}

	const char *pNormal = "Normal startup";
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 25);
	if(ImGui::BeginCombo("Level", gsDebugLevel.empty() ? pNormal : gsDebugLevel.c_str(), ImGuiComboFlags_HeightLarge))
	{
		if(ImGui::Selectable(pNormal, gsDebugLevel.empty())) gsDebugLevel.clear();
		for(const std::string &sLevel : gvLevels)
		{
			if(ImGui::Selectable(sLevel.c_str(), sLevel == gsDebugLevel)) gsDebugLevel = sLevel;
			if(sLevel == gsDebugLevel) ImGui::SetItemDefaultFocus();
		}
		ImGui::EndCombo();
	}
	ImGui::TextWrapped("Choose a level, then click Spawn at the bottom right to skip the menus once. Choose Normal startup to switch back to Play.");
	ImGui::TextWrapped("Debug saves are separate. You start without items or story progress from earlier levels.");
}

static void SetStyle(float afScale)
{
	ImGui::StyleColorsDark();
	ImGuiStyle &style = ImGui::GetStyle();
	style.FontSizeBase = 16.0f;
	style.FrameRounding = style.GrabRounding = style.PopupRounding = 3.0f;
	style.FramePadding = ImVec2(8, 5);
	style.ItemSpacing = ImVec2(10, 7);
	style.WindowPadding = ImVec2(20, 16);
	style.Colors[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
	style.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f);
	const ImVec4 accent(0.24f, 0.42f, 0.50f, 1.0f), bright(0.33f, 0.56f, 0.66f, 1.0f), dark(0.13f, 0.20f, 0.24f, 0.9f);
	for(ImGuiCol color : {ImGuiCol_Button, ImGuiCol_FrameBg, ImGuiCol_Tab, ImGuiCol_Header}) style.Colors[color] = dark;
	for(ImGuiCol color : {ImGuiCol_ButtonHovered, ImGuiCol_FrameBgHovered, ImGuiCol_TabHovered, ImGuiCol_HeaderHovered, ImGuiCol_TabSelected, ImGuiCol_TitleBgActive})
		style.Colors[color] = accent;
	for(ImGuiCol color : {ImGuiCol_ButtonActive, ImGuiCol_FrameBgActive, ImGuiCol_HeaderActive, ImGuiCol_CheckMark, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_TabSelectedOverline})
		style.Colors[color] = bright;
	style.ScaleAllSizes(afScale);
	style.FontScaleDpi = afScale;
}

// Draws the whole window. Returns false when the launcher should close.
static bool DrawWindow(SDL_Texture *apBackground, bool abClose)
{
	const ImVec2 vSize = ImGui::GetIO().DisplaySize;
	if(apBackground)
	{
		// Fill the window and keep the shape of the picture.
		const float fScale = std::max(vSize.x / apBackground->w, vSize.y / apBackground->h);
		ImDrawList *pList = ImGui::GetBackgroundDrawList();
		pList->AddImage((ImTextureID)(intptr_t)apBackground, ImVec2(0, 0), ImVec2(apBackground->w * fScale, apBackground->h * fScale));
		pList->AddRectFilled(ImVec2(0, 0), vSize, IM_COL32(8, 12, 15, 165));
	}

	bool bRun = true;
	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(vSize);
	ImGui::Begin("Launcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

	ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.8f);
	ImGui::TextUnformatted("Penumbra: Overture");
	ImGui::PopFont();

	const float fFooter = ImGui::GetFrameHeight() * 1.4f + ImGui::GetStyle().ItemSpacing.y * 2;
	if(ImGui::BeginTabBar("tabs"))
	{
		static const char *vTabs[] = {"Display", "Graphics", "Ray tracing", "Sound", "Game", "Controls", "Advanced"};
		const auto Tab = [&](const char *apName, auto aDraw)
		{
			if(!ImGui::BeginTabItem(apName, nullptr, ImGuiTabItemFlags_NoReorder)) return;
			if(ImGui::BeginChild("content", ImVec2(0, -fFooter), ImGuiChildFlags_AlwaysUseWindowPadding)) aDraw();
			ImGui::EndChild();
			ImGui::EndTabItem();
		};
		for(int i = eTab_Display; i <= eTab_Advanced; ++i)
		{
			if(i == eTab_Advanced)
			{
				Tab("Keys", [] { DrawButtons(gvDefaultActions, "Keys", false); });
				Tab("Gamepad", [] { DrawButtons(gvDefaultGamepadActions, "GamepadKeys", true); });
			}
			Tab(vTabs[i], [&]
			{
				if(i == eTab_Display) DrawResolution();
				if(i == eTab_RayTracing && !UseVulkan()) ImGui::TextDisabled("Choose the Vulkan renderer on the tab Graphics first.");
				DrawOptions((eTab)i);
				if(i == eTab_RayTracing) DrawCostNote();
			});
		}
		Tab("Debug", DrawDebug);
		ImGui::EndTabBar();
	}

	const float fHeight = ImGui::GetFrameHeight() * 1.4f, fWidth = ImGui::GetFontSize() * 8;
	ImGui::SetCursorPosY(vSize.y - fHeight - ImGui::GetStyle().WindowPadding.y);
	if(ImGui::Button("Defaults", ImVec2(fWidth, fHeight))) SetDefaults();
	ImGui::SameLine();
	ImGui::BeginGroup();
	ImGui::PushTextWrapPos(vSize.x - fWidth * 2.5f);
	if(!gsDebugLevel.empty() && (gsStatus.empty() || gsStatus == "Saved."))
		ImGui::Text("Debug: %s", gsDebugLevel.c_str());
	else if(!gsStatus.empty()) ImGui::TextUnformatted(gsStatus.c_str());
	else if(!FileExists(gsGameDir + "resources.cfg"))
		ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "The game data is missing. Put the launcher into the folder of the game.");
	else if(gbChanged) ImGui::TextDisabled("Changes are not saved yet.");
	ImGui::PopTextWrapPos();
	ImGui::EndGroup();

	ImGui::SameLine(vSize.x - fWidth * 2 - ImGui::GetStyle().ItemSpacing.x - ImGui::GetStyle().WindowPadding.x);
	if(ImGui::Button("Save", ImVec2(fWidth, fHeight))) Save();
	ImGui::SameLine();
	ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_ButtonHovered]);
	if(ImGui::Button(gsDebugLevel.empty() ? "Play" : "Spawn", ImVec2(fWidth, fHeight)) && Save() && StartGame(gsDebugLevel)) bRun = false;
	ImGui::PopStyleColor();

	if(abClose)
	{
		if(gbChanged) ImGui::OpenPopup("Save the changes?");
		else bRun = false;
	}
	ImGui::SetNextWindowPos(ImVec2(vSize.x * 0.5f, vSize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if(ImGui::BeginPopupModal("Save the changes?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		if(ImGui::Button("Save", ImVec2(fWidth, 0)))
		{
			if(Save()) bRun = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if(ImGui::Button("Discard", ImVec2(fWidth, 0))) bRun = false;
		ImGui::SameLine();
		if(ImGui::Button("Cancel", ImVec2(fWidth, 0))) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	ImGui::End();
	return bRun;
}

int main(int, char **)
{
	if(!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Penumbra: Overture", SDL_GetError(), nullptr);
		return 1;
	}

	if(!FileExists("resources.cfg"))
		if(const char *pBase = SDL_GetBasePath()) gsGameDir = pBase;

	const float fScale = std::max(SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()), 1.0f);
	SDL_Window *pWindow = nullptr;
	SDL_Renderer *pRenderer = nullptr;
	if(!SDL_CreateWindowAndRenderer("Penumbra: Overture NVRHI Launcher", (int)(980 * fScale), (int)(680 * fScale),
		SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &pWindow, &pRenderer))
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Penumbra: Overture", SDL_GetError(), nullptr);
		return 1;
	}
	SDL_SetWindowMinimumSize(pWindow, (int)(760 * fScale), (int)(480 * fScale));
	SDL_SetRenderVSync(pRenderer, 1);

	// The picture comes from the data of the game, the launcher works without it.
	SDL_Texture *pBackground = IMG_LoadTexture(pRenderer, (gsGameDir + "graphics/menu/menu_background.jpg").c_str());

	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	ImGui::GetIO().Fonts->AddFontDefaultVector();
	SetStyle(fScale);
	ImGui_ImplSDL3_InitForSDLRenderer(pWindow, pRenderer);
	ImGui_ImplSDLRenderer3_Init(pRenderer);

	FillChoices();
	Load();

	bool bRun = true;
	while(bRun)
	{
		bool bClose = false;
		SDL_Event event;
		while(SDL_PollEvent(&event))
		{
			if(event.type == SDL_EVENT_QUIT) bClose = true;
			else if(event.type == SDL_EVENT_GAMEPAD_ADDED) SDL_OpenGamepad(event.gdevice.which);

			if(gpWaiting) HandleWaiting(event);
			else ImGui_ImplSDL3_ProcessEvent(&event);
		}
		if(SDL_GetWindowFlags(pWindow) & SDL_WINDOW_MINIMIZED)
		{
			SDL_Delay(50);
			if(!bClose) continue;
		}

		ImGui_ImplSDLRenderer3_NewFrame();
		ImGui_ImplSDL3_NewFrame();
		ImGui::NewFrame();
		bRun = DrawWindow(pBackground, bClose);
		ImGui::Render();
		SDL_SetRenderDrawColor(pRenderer, 14, 19, 23, 255);
		SDL_RenderClear(pRenderer);
		ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), pRenderer);
		SDL_RenderPresent(pRenderer);
	}

	SDL_Quit();
	return 0;
}

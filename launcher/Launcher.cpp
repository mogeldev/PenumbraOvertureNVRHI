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
#include <cfloat>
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
#ifdef _WIN32
#include "Setup.h"
#include <mutex>
#endif

typedef std::vector<std::pair<std::string, std::string>> tChoices; // Text, value

//////////////////////////////////////////////////////////////////////////
// SETTINGS FILE
//////////////////////////////////////////////////////////////////////////

static TiXmlDocument *gpDoc = new TiXmlDocument;
static bool gbChanged = false;
static std::string gsStatus;
static std::string gsGameDir; // With a slash at the end, empty for the working directory
static std::string gsProgramDir; // The game is here, also with a slash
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

// Files of the original game only have FullScreen.
static void SetWindowMode()
{
	if(Get("Screen", "WindowMode", "").empty())
		Set("Screen", "WindowMode", GetBool("Screen", "FullScreen", true) ? "Exclusive" : "Windowed");
}

static void Load()
{
	const std::string sFile = GetSettingsFolder() + "settings.cfg";
	if(LoadFile(sFile))
	{
		// The game sets the brightness of older files to 1 once, see cInit::Init.
		if(!GetBool("Graphics", "SDL3ShaderGammaInitializedV2", false))
			Set("Graphics", "Gamma", "1.000000");
		SetWindowMode();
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
	SetWindowMode();
	gbChanged = false;
	if(bBroken) gsStatus = "The settings file could not be read. These are the default settings.";
}

static bool UseWindow() { return SDL_strcasecmp(Get("Screen", "WindowMode", "Exclusive").c_str(), "windowed") == 0; }
static bool UseBorderless() { return SDL_strcasecmp(Get("Screen", "WindowMode", "Exclusive").c_str(), "borderless") == 0; }

static bool Save()
{
	// Tells the game that the brightness is already for its new renderer.
	Set("Graphics", "SDL3ShaderGammaInitializedV2", "true");
	// The original game shares this file.
	Set("Screen", "FullScreen", UseWindow() ? "false" : "true");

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

enum eTab { eTab_Display, eTab_Graphics, eTab_RayTracing, eTab_Upscaling, eTab_Sound, eTab_Game, eTab_Controls, eTab_Advanced };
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
static bool UseHdrOutput() { return UseVulkan() && GetBool("Graphics", "HdrOutput", false); }
static bool UseOwnHdrBrightness() { return UseHdrOutput() && !GetBool("Graphics", "HdrSystemBrightness", true); }
static bool UseRayTracing() { return UseVulkan() && GetBool("Graphics", "RayTracing", false); }
static bool IsUpscaler(const char *apName) { return SDL_strcasecmp(Get("Graphics", "Upscaler", "Auto").c_str(), apName) == 0; }
static bool UseUpscaling() { return UseRayTracing() && SDL_strcasecmp(Get("Graphics", "DLSS", "Performance").c_str(), "off") != 0; }
static bool UseDlss() { return UseUpscaling() && !IsUpscaler("FSR"); }
static bool UseMultisampling()
{
	return !(UseDlss() && FileExists(gsGameDir + "nvngx_dlss.dll")) &&
		!(UseUpscaling() && !IsUpscaler("DLSS") && FileExists(gsGameDir + "amd_fidelityfx_upscaler_vk.dll"));
}
static bool UsePostEffects() { return GetBool("Graphics", "PostEffects", true); }
static bool UseMotionBlur() { return UsePostEffects() && GetBool("Graphics", "MotionBlur", false); }
static bool SkipsMenu() { return !GetBool("Game", "ShowPreMenu", true) && !GetBool("Game", "ShowMenu", true); }

static std::vector<cOption> gvOptions = {
	{eTab_Display, "Display mode", "Screen", "WindowMode", eOption_Choice, "Exclusive",
		"Borderless makes it easy to switch to other programs. Exclusive full screen can change the resolution of the screen.", 0, 0,
		{{"Window", "Windowed"}, {"Borderless window", "Borderless"}, {"Exclusive full screen", "Exclusive"}}},
	{eTab_Display, "VSync", "Screen", "Vsync", eOption_Bool, "false", "No tearing, but the frame rate is limited to the one of the screen."},
	{eTab_Display, "Limit frame rate", "Graphics", "LimitFPS", eOption_Bool, "true", "To 60 frames per second. Turn it off to look around more smoothly with a faster screen."},
	{eTab_Display, "NVIDIA Reflex", "Graphics", "Reflex", eOption_Choice, "On",
		"The game reacts faster to the mouse when the graphics card is the slowest part. Boost uses more power. Needs the Vulkan renderer and an NVIDIA card.", 0, 0,
		{{"Off", "Off"}, {"On", "On"}, {"On + boost", "Boost"}}, UseVulkan},
	{eTab_Display, "Brightness", "Graphics", "Gamma", eOption_Float, "1.000000", "", 0.1f, 3.0f},
	{eTab_Display, "HDR output", "Graphics", "HdrOutput", eOption_Bool, "false",
		"Lamps, fire and highlights get brighter than white. Needs the Vulkan renderer and a screen with HDR that is turned on in the system.", 0, 0, {}, UseVulkan},
	{eTab_Display, "HDR brightness from Windows", "Graphics", "HdrSystemBrightness", eOption_Bool, "true",
		"Uses the values of the Windows settings and of the Windows HDR Calibration app. Turn it off to choose your own.", 0, 0, {}, UseHdrOutput},
	{eTab_Display, "HDR peak brightness", "Graphics", "HdrPeak", eOption_Int, "1000", "How bright the brightest light is, in nits. Use the value of your screen.", 400, 2000, {}, UseOwnHdrBrightness},
	{eTab_Display, "HDR base brightness", "Graphics", "HdrPaperWhite", eOption_Int, "200", "How bright menus and everything else are, in nits.", 80, 400, {}, UseOwnHdrBrightness},
	{eTab_Display, "Show frame rate", "Debug", "ShowFPS", eOption_Bool, "false", "Shows the frames per second in the game. F3 shows this and everything below at once."},
	{eTab_Display, "Show frame time", "Debug", "ShowFrameTime", eOption_Bool, "false", "The average and the longest frame of the last second."},
	{eTab_Display, "Show CPU and GPU time", "Debug", "ShowCPUGPUTime", eOption_Bool, "false", "How long they work for a frame. The time of the GPU needs Vulkan. With Reflex also the latency."},
	{eTab_Display, "Show draw calls", "Debug", "ShowDrawCalls", eOption_Bool, "false", "With the number of triangles."},
	{eTab_Display, "Show video memory", "Debug", "ShowVideoMemory", eOption_Bool, "false", "Needs Vulkan.", 0, 0, {}, UseVulkan},
	{eTab_Display, "Show renderer", "Debug", "ShowRenderer", eOption_Bool, "false", "With the graphics card, the resolution and DLSS or FSR."},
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
		"Smooth edges with every renderer. With ray tracing, Smooth edges on the page Ray tracing is better. DLSS and FSR do not use it.", 0, 0,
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
		"Needs the Vulkan renderer and a graphics card with hardware ray tracing. Without one the game uses its normal light. The cost is the one with everything on.", 0, 0, {}, UseVulkan, "-93%"},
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
	{eTab_RayTracing, "Lit particles", "Graphics", "LitParticles", eOption_Bool, "true",
		"Smoke, steam, dust and snow get the light of the lamps around them. Needs Modern light. Only costs frame rate near them.", 0, 0, {},
		[] { return UseRayTracing() && GetBool("Graphics", "ModernLight", true); }, "0 to -12%"},
	{eTab_RayTracing, "Better water", "Graphics", "BetterWater", eOption_Bool, "true",
		"Water bends the view, gets murky with its depth and is dark without light. Needs Modern light. Only costs frame rate near water.", 0, 0, {},
		[] { return UseRayTracing() && GetBool("Graphics", "ModernLight", true); }, "0 to -21%"},
	{eTab_RayTracing, "HDR bloom", "Graphics", "HdrBloom", eOption_Bool, "true",
		"Only bright things like lamps glow, in place of the bloom of the original game. Needs Modern light, and Bloom on the page Graphics.", 0, 0, {},
		[] { return UseRayTracing() && GetBool("Graphics", "ModernLight", true) && UsePostEffects() && GetBool("Graphics", "Bloom", true); }, "0%"},
	{eTab_RayTracing, "Reflections", "Graphics", "Reflections", eOption_Bool, "true", "On metal, wet rock, glass and water.", 0, 0, {}, UseRayTracing, "-11%"},
	{eTab_RayTracing, "Particles in reflections", "Graphics", "ReflectionEffects", eOption_Bool, "true",
		"Reflections also show particles and transparent objects. Part of the cost of Reflections.", 0, 0, {},
		[] { return UseRayTracing() && GetBool("Graphics", "Reflections", true); }, "-5%"},
	{eTab_RayTracing, "Smooth edges", "Graphics", "AntiAliasing", eOption_Bool, "true", "DLSS or FSR takes its place if it is on.", 0, 0, {}, UseRayTracing, "-13%"},
	{eTab_Upscaling, "Upscaling", "Graphics", "DLSS", eOption_Choice, "Performance",
		"Draws fewer pixels and puts the picture together from several of them. Quality is sharper, Performance is faster.", 0, 0,
		{{"Off", "Off"}, {"DLAA, all pixels (-50%)", "DLAA"}, {"Quality (0%)", "Quality"}, {"Balanced (+20%)", "Balanced"},
		 {"Performance (+50%)", "Performance"}, {"Ultra performance (+135%)", "UltraPerformance"}}, UseRayTracing},
	{eTab_Upscaling, "Upscaler", "Graphics", "Upscaler", eOption_Choice, "Auto",
		"DLSS needs a GeForce RTX. FSR works with every card: FSR 4 with a Radeon RX 6000 or newer, FSR 3.1 with the others. Automatic takes DLSS if it is possible.", 0, 0,
		{{"Automatic", "Auto"}, {"NVIDIA DLSS", "DLSS"}, {"AMD FSR", "FSR"}}, UseUpscaling},
	{eTab_Upscaling, "DLSS model", "Graphics", "DLSSModel", eOption_Choice, "Auto",
		"Super Resolution only. NVIDIA uses 4.5 for Performance and Ultra performance, and 4 for the others. Ray Reconstruction chooses its own model.", 0, 0,
		{{"Like NVIDIA", "Auto"}, {"DLSS 4", "4"}, {"DLSS 4.5", "4.5"}}, UseDlss},
	{eTab_Upscaling, "Ray Reconstruction", "Graphics", "RayReconstruction", eOption_Bool, "false",
		"Denoises reflections before tone mapping. Only with DLSS. Needs Modern light and the RR model from the driver or nvngx_dlssd.dll.", 0, 0, {},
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

// Headings above the first option of a group
static const struct { const char *mpName, *mpText; } gvHeadings[] = {
	{"ShowFPS", "Information in the game"},
	{"ShaderQuality", "Quality"}, {"PostEffects", "Effects"},
	{"SoftShadows", "Light and shadows"}, {"Reflections", "Reflections"}, {"AntiAliasing", "Edges"},
	{"MouseSensitivity", "Mouse and keyboard"}, {"GamepadSensitivity", "Gamepad"},
	{"Accuracy", "Physics"}, {"MaxSoundChannels", "Sound"}, {"ShowPreMenu", "Start of the game"}, {"ShowHealth", "Tests and logs"},
};

static cOption &FindOption(const char *apName)
{
	return *std::find_if(gvOptions.begin(), gvOptions.end(),
		[&](const cOption &a) { return strcmp(a.mpName, apName) == 0; });
}

static void FillChoices()
{
	// Again after the setup, when the files of the game are there.
	tChoices &vDevices = FindOption("DeviceName").mvChoices;
	vDevices.clear();
	gvLevels.clear();
	vDevices.push_back({"Default", "NULL"});
	if(alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT"))
	{
		// Names one after the other, an empty one is the end.
		const char *pName = alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER);
		for(; pName && *pName; pName += strlen(pName) + 1) vDevices.push_back({pName, pName});
	}

	tChoices &vLanguages = FindOption("LanguageFile").mvChoices;
	vLanguages.clear();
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

static const ImVec4 gNoteColor(1.0f, 0.7f, 0.3f, 1.0f);
static const ImVec4 gHeadingColor(0.55f, 0.78f, 0.87f, 1.0f);

static void PushSmallFont() { ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.87f); }

// On a wide window the values would be far away from their names.
static float GetRowWidth() { return std::min(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 54); }

static void Heading(const char *apText)
{
	if(ImGui::GetCursorPosY() > ImGui::GetStyle().WindowPadding.y + 1) ImGui::Dummy(ImVec2(0, ImGui::GetFontSize() * 0.5f));
	ImGui::TextColored(gHeadingColor, "%s", apText);
}

static void Note(const char *apText)
{
	PushSmallFont();
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + GetRowWidth());
	ImGui::TextDisabled("%s", apText);
	ImGui::PopTextWrapPos();
	ImGui::PopFont();
}

static bool BeginRows(const char *apName, bool abCosts = false)
{
	if(!ImGui::BeginTable(apName, abCosts ? 3 : 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerH, ImVec2(GetRowWidth(), 0))) return false;
	ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
	if(abCosts) ImGui::TableSetupColumn("Cost", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 6.5f);
	ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 14);
	return true;
}

// The name with a smaller text below it. The value comes next, in the middle of the height and as wide as its column.
static void BeginRow(const char *apName, const std::string &asHelp, const char *apCost = nullptr, bool abWarning = false)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	const float fLine = ImGui::GetTextLineHeight(), fGap = fLine * 0.1f, fFrame = ImGui::GetFrameHeight();
	float fText = fLine;
	if(!asHelp.empty())
	{
		PushSmallFont();
		fText += fGap + ImGui::CalcTextSize(asHelp.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x).y;
		ImGui::PopFont();
	}
	const float fTop = ImGui::GetCursorPosY(), fRow = std::max(fText, fFrame);

	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, fGap));
	ImGui::SetCursorPosY(fTop + (fRow - fText) * 0.5f);
	ImGui::TextUnformatted(apName);
	if(!asHelp.empty())
	{
		PushSmallFont();
		ImGui::PushStyleColor(ImGuiCol_Text, abWarning ? gNoteColor : ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextUnformatted(asHelp.c_str());
		ImGui::PopTextWrapPos();
		ImGui::PopStyleColor();
		ImGui::PopFont();
	}
	ImGui::PopStyleVar();

	if(ImGui::TableGetColumnCount() == 3)
	{
		ImGui::TableNextColumn();
		if(apCost)
		{
			const std::string sCost = std::string(apCost) + " FPS";
			PushSmallFont();
			ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(sCost.c_str()).x,
				fTop + (fRow - ImGui::GetTextLineHeight()) * 0.5f));
			ImGui::TextColored(gNoteColor, "%s", sCost.c_str());
			ImGui::PopFont();
		}
	}
	ImGui::TableNextColumn();
	ImGui::SetCursorPosY(fTop + (fRow - fFrame) * 0.5f);
	ImGui::SetNextItemWidth(-FLT_MIN);
}

// A switch at the right end of the column
static bool Switch(const char *apId, bool *apValue)
{
	const float fHeight = ImGui::GetFrameHeight() * 0.76f, fWidth = fHeight * 1.9f;
	ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - fWidth,
		ImGui::GetCursorPosY() + (ImGui::GetFrameHeight() - fHeight) * 0.5f));
	const ImVec2 vPos = ImGui::GetCursorScreenPos(), vEnd(vPos.x + fWidth, vPos.y + fHeight);
	const bool bClicked = ImGui::InvisibleButton(apId, ImVec2(fWidth, fHeight), ImGuiButtonFlags_EnableNav);
	if(bClicked) *apValue = !*apValue;

	const bool bHovered = ImGui::IsItemHovered();
	const float fRadius = fHeight * 0.5f;
	ImDrawList *pList = ImGui::GetWindowDrawList();
	pList->AddRectFilled(vPos, vEnd, ImGui::GetColorU32(*apValue ? (bHovered ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered) :
		(bHovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg)), fRadius);
	pList->AddRect(vPos, vEnd, ImGui::GetColorU32(ImGuiCol_Border), fRadius);
	pList->AddCircleFilled(ImVec2(*apValue ? vEnd.x - fRadius : vPos.x + fRadius, vPos.y + fRadius), fRadius * 0.68f,
		ImGui::GetColorU32(*apValue ? ImGuiCol_Text : ImGuiCol_TextDisabled));
	if(ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)
		pList->AddRect(ImVec2(vPos.x - 3, vPos.y - 3), ImVec2(vEnd.x + 3, vEnd.y + 3), ImGui::GetColorU32(ImGuiCol_NavCursor), fRadius + 3);
	return bClicked;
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
	BeginRow(aOption.mpLabel, aOption.mpHelp, aOption.mpCost);

	switch(aOption.mType)
	{
	case eOption_Bool:
	{
		bool bValue = SDL_strcasecmp(sValue.c_str(), "true") == 0;
		if(Switch("##value", &bValue)) SetValue(bValue ? "true" : "false");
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

	ImGui::EndDisabled();
	ImGui::PopID();
	ImGui::PopID();
}

static void DrawResolution()
{
	ImGui::BeginDisabled(UseBorderless());
	BeginRow("Resolution", UseBorderless() ? "A borderless window has the resolution of the desktop." : "");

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
	ImGui::EndDisabled();
}

struct cRayLevel
{
	const char *mpName;
	tChoices mvValues; // Name in the section Graphics, value
};

// Only effects. Upscaling is a choice of its own, and the ambient light is a matter of taste.
static const std::vector<cRayLevel> gvRayLevels = {
	{"Low", {{"IndirectLight", "true"}, {"ModernLight", "true"}, {"LitParticles", "true"}, {"HdrBloom", "true"}, {"SoftShadows", "false"}, {"LightBeams", "false"}, {"BetterWater", "false"},
		{"Reflections", "false"}, {"FenceShadows", "false"}, {"ReflectionEffects", "false"}}},
	{"Medium", {{"IndirectLight", "true"}, {"ModernLight", "true"}, {"LitParticles", "true"}, {"HdrBloom", "true"}, {"SoftShadows", "true"}, {"LightBeams", "true"},
		{"BetterWater", "true"}, {"Reflections", "true"}, {"FenceShadows", "false"}, {"ReflectionEffects", "false"}}},
	{"High", {{"IndirectLight", "true"}, {"ModernLight", "true"}, {"LitParticles", "true"}, {"HdrBloom", "true"}, {"SoftShadows", "true"}, {"LightBeams", "true"},
		{"BetterWater", "true"}, {"Reflections", "true"}, {"FenceShadows", "true"}, {"ReflectionEffects", "true"}}},
};

static bool IsRayLevel(const cRayLevel &aLevel)
{
	for(const auto &value : aLevel.mvValues)
		if(GetBool("Graphics", value.first.c_str(), true) != (value.second == "true")) return false;
	return true;
}

static void SetRayLevel(const cRayLevel &aLevel)
{
	for(const auto &value : aLevel.mvValues) Set("Graphics", value.first, value.second);
}

static void DrawRayLevel()
{
	ImGui::BeginDisabled(!UseRayTracing());
	BeginRow("Quality", "Chooses the effects below. Upscaling has its own page.");
	const char *pNow = "Custom";
	for(const cRayLevel &level : gvRayLevels) if(IsRayLevel(level)) pNow = level.mpName;
	if(ImGui::BeginCombo("##quality", pNow))
	{
		for(const cRayLevel &level : gvRayLevels)
			if(ImGui::Selectable(level.mpName, pNow == level.mpName)) SetRayLevel(level);
		ImGui::EndCombo();
	}
	ImGui::EndDisabled();
}

static void DrawOptions(eTab aTab)
{
	bool bCosts = false;
	for(const cOption &option : gvOptions) bCosts |= option.mTab == aTab && option.mpCost;

	bool bOpen = false;
	for(const cOption &option : gvOptions)
	{
		if(option.mTab != aTab) continue;
		for(const auto &heading : gvHeadings)
		{
			if(strcmp(heading.mpName, option.mpName) != 0) continue;
			if(bOpen) ImGui::EndTable();
			bOpen = false;
			Heading(heading.mpText);
		}
		if(!bOpen && !BeginRows("options", bCosts)) return;
		bOpen = true;
		DrawOption(option);
		if(strcmp(option.mpName, "WindowMode") == 0) DrawResolution();
		if(strcmp(option.mpName, "RayTracing") == 0) DrawRayLevel();
	}
	if(bOpen) ImGui::EndTable();
}

static void DrawCostNote()
{
	// Averages of two levels with DLSS model 4.5, each setting alone was turned off or changed.
	ImGui::Spacing();
	Note("Percentages: rough change of the frame rate, measured with a GeForce RTX 2080 Ti at 2560 x 1440 and DLSS Quality with model 4.5. "
		"The ones of upscaling are for DLSS, compared to Off with smooth edges. They depend on the level and the graphics card.");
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

	Note(abGamepad ? "Click a button, then press the new one on the gamepad. Escape cancels."
		: "Click a button, then press the new key or mouse button. Escape cancels.");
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
		BeginRow(GetActionText(pAction->msName).c_str(), sAlso, nullptr, true);
		const float fClear = abGamepad ? ImGui::GetFontSize() * 4 : 0.0f, fSpace = abGamepad ? ImGui::GetStyle().ItemInnerSpacing.x : 0.0f;
		if(ImGui::Button(gpWaiting == pAction ? "..." : sText.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - fClear - fSpace, 0)))
		{
			gpWaiting = pAction;
			gbWaitingForGamepad = abGamepad;
		}
		if(abGamepad)
		{
			ImGui::SameLine(0, fSpace);
			ImGui::BeginDisabled(sText == "-");
			if(ImGui::Button("Clear", ImVec2(fClear, 0)))
			{
				Set(apSection, pAction->msName + "_Type", "None");
				Set(apSection, pAction->msName + "_Val", "-1");
			}
			ImGui::EndDisabled();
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
#ifdef _WIN32
	const std::string sGame = gsProgramDir + "PenumbraOverture.exe";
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
	const std::string sGame = gsProgramDir + "PenumbraOverture";
	if(gsGameDir.empty() || chdir(gsGameDir.c_str()) == 0)
		execl(sGame.c_str(), sGame.c_str(), pDebug, asLevel.c_str(), (char *)nullptr);
	gsStatus = "Could not start " + sGame + ": " + strerror(errno);
#endif
	return false;
}

static void DrawDebug()
{
	Heading("Spawn in a level");
	if(gvLevels.empty())
	{
		ImGui::TextDisabled("No levels found. Check the maps folder in the game data.");
		return;
	}

	const char *pNormal = "Normal startup";
	if(!BeginRows("debug")) return;
	BeginRow("Level", "Choose a level, then click Spawn at the bottom right to skip the menus once. Normal startup switches back to Play.");
	if(ImGui::BeginCombo("##level", gsDebugLevel.empty() ? pNormal : gsDebugLevel.c_str(), ImGuiComboFlags_HeightLarge))
	{
		if(ImGui::Selectable(pNormal, gsDebugLevel.empty())) gsDebugLevel.clear();
		for(const std::string &sLevel : gvLevels)
		{
			if(ImGui::Selectable(sLevel.c_str(), sLevel == gsDebugLevel)) gsDebugLevel = sLevel;
			if(sLevel == gsDebugLevel) ImGui::SetItemDefaultFocus();
		}
		ImGui::EndCombo();
	}
	ImGui::EndTable();
	Note("Debug saves are separate. You start without items or story progress from earlier levels.");
}

static void SetStyle(float afScale)
{
	ImGui::StyleColorsDark();
	ImGuiStyle &style = ImGui::GetStyle();
	style.FontSizeBase = 17.0f;
	style.FrameRounding = style.GrabRounding = style.PopupRounding = 4.0f;
	style.ChildRounding = style.WindowRounding = 6.0f;
	style.FramePadding = ImVec2(10, 5);
	style.ItemSpacing = ImVec2(10, 7);
	style.CellPadding = ImVec2(6, 7);
	style.WindowPadding = ImVec2(18, 14);
	style.ScrollbarSize = 11.0f;
	style.ButtonTextAlign = ImVec2(0.5f, 0.5f);
	style.Colors[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
	style.Colors[ImGuiCol_ChildBg] = ImVec4(0.03f, 0.05f, 0.06f, 0.72f);
	style.Colors[ImGuiCol_PopupBg] = ImVec4(0.05f, 0.08f, 0.10f, 0.98f);
	style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
	style.Colors[ImGuiCol_Text] = ImVec4(0.92f, 0.95f, 0.96f, 1.0f);
	style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.58f, 0.65f, 0.69f, 1.0f);
	style.Colors[ImGuiCol_Border] = ImVec4(0.45f, 0.62f, 0.70f, 0.22f);
	style.Colors[ImGuiCol_TableBorderLight] = ImVec4(0.45f, 0.62f, 0.70f, 0.13f);
	style.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f);
	const ImVec4 accent(0.24f, 0.42f, 0.50f, 1.0f), bright(0.33f, 0.56f, 0.66f, 1.0f), dark(0.13f, 0.20f, 0.24f, 0.9f);
	for(ImGuiCol color : {ImGuiCol_Button, ImGuiCol_FrameBg, ImGuiCol_Tab, ImGuiCol_Header}) style.Colors[color] = dark;
	for(ImGuiCol color : {ImGuiCol_ButtonHovered, ImGuiCol_FrameBgHovered, ImGuiCol_TabHovered, ImGuiCol_HeaderHovered, ImGuiCol_TabSelected, ImGuiCol_TitleBgActive})
		style.Colors[color] = accent;
	for(ImGuiCol color : {ImGuiCol_ButtonActive, ImGuiCol_FrameBgActive, ImGuiCol_HeaderActive, ImGuiCol_CheckMark, ImGuiCol_PlotHistogram, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_TabSelectedOverline})
		style.Colors[color] = bright;
	style.ScaleAllSizes(afScale);
	style.FontScaleDpi = afScale;
}

// The settings that matter most, for the top of the window
static std::string GetSummary()
{
	std::string sText = Get("Screen", "Width", "800") + " x " + Get("Screen", "Height", "600") + "   |   " + (UseVulkan() ? "Vulkan" : "OpenGL");
	if(UseRayTracing()) sText += "   |   Ray tracing";
	if(UseUpscaling())
	{
		std::string sMode = GetChoiceText(FindOption("DLSS").mvChoices, Get("Graphics", "DLSS", "Performance"));
		sText += std::string("   |   ") + (IsUpscaler("DLSS") ? "DLSS " : IsUpscaler("FSR") ? "FSR " : "Upscaling: ") + sMode.substr(0, sMode.find_first_of(",("));
	}
	return sText;
}

static const char *gvPages[] = {"Display", "Graphics", "Ray tracing", "Upscaling", "Sound", "Game", "Controls", "Keys", "Gamepad", "Advanced", "Debug"};
static int glPage = 0;

static void DrawPage(const std::string &asPage)
{
	if(asPage == "Keys") DrawButtons(gvDefaultActions, "Keys", false);
	else if(asPage == "Gamepad") DrawButtons(gvDefaultGamepadActions, "GamepadKeys", true);
	else if(asPage == "Debug") DrawDebug();
	else if(asPage == "Advanced") DrawOptions(eTab_Advanced);
	else
	{
		// The first pages have the same order as the tabs of the options.
		if(glPage == eTab_RayTracing && !UseVulkan()) Note("Choose the Vulkan renderer on the page Graphics first.");
		if(glPage == eTab_Upscaling && !UseRayTracing()) Note("Turn on ray tracing on the page Ray tracing first.");
		DrawOptions((eTab)glPage);
		if(glPage == eTab_RayTracing || glPage == eTab_Upscaling) DrawCostNote();
	}
}

static void DrawPageList()
{
	ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, ImGui::GetFontSize() * 0.15f));
	for(int i = 0; i < (int)SDL_arraysize(gvPages); ++i)
	{
		const bool bSelected = i == glPage;
		const ImVec2 vPos = ImGui::GetCursorScreenPos();
		const float fHeight = ImGui::GetFrameHeight() * 1.12f;
		ImGui::PushStyleColor(ImGuiCol_Button, bSelected ? ImGui::GetStyle().Colors[ImGuiCol_ButtonHovered] : ImVec4(0, 0, 0, 0));
		if(ImGui::Button(gvPages[i], ImVec2(-FLT_MIN, fHeight))) glPage = i;
		ImGui::PopStyleColor();
		if(bSelected)
			ImGui::GetWindowDrawList()->AddRectFilled(vPos, ImVec2(vPos.x + ImGui::GetFontSize() * 0.2f, vPos.y + fHeight), ImGui::GetColorU32(gHeadingColor), 2.0f);
	}
	ImGui::PopStyleVar(2);
}

// Starts a window that fills everything, with the title of the game.
static void BeginMainWindow(const char *apName)
{
	const ImVec2 vSize = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(vSize);
	ImGui::Begin(apName, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

	ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.8f);
	ImGui::TextUnformatted("Penumbra: Overture");
	ImGui::PopFont();
}

//////////////////////////////////////////////////////////////////////////
// SETUP
//////////////////////////////////////////////////////////////////////////

#ifdef _WIN32

struct cPreset
{
	const char *mpName, *mpHelp;
	tChoices mvValues; // Name in the section Graphics, value
	int mlRayLevel; // In gvRayLevels, -1 without ray tracing
};

static const std::vector<cPreset> gvPresets = {
	{"Original", "Looks like the original game. For every graphics card.",
		{{"RenderBackend", "OpenGL"}, {"RayTracing", "false"}, {"TextureAnisotropy", "1.000000"}, {"FSAA", "0"}}, -1},
	{"Modern", "The light of the original game with sharper textures and smooth edges. Needs Vulkan 1.3.",
		{{"RenderBackend", "Vulkan"}, {"RayTracing", "false"}, {"TextureAnisotropy", "16.000000"}, {"FSAA", "4"}}, -1},
	{"Ray tracing low", "New light that walls and floors throw back.",
		{{"RenderBackend", "Vulkan"}, {"RayTracing", "true"}, {"TextureAnisotropy", "16.000000"}, {"FSAA", "0"}}, 0},
	{"Ray tracing medium", "Adds soft shadows, light beams and reflections.",
		{{"RenderBackend", "Vulkan"}, {"RayTracing", "true"}, {"TextureAnisotropy", "16.000000"}, {"FSAA", "0"}}, 1},
	{"Ray tracing high", "Adds shadows of fences and particles in reflections.",
		{{"RenderBackend", "Vulkan"}, {"RayTracing", "true"}, {"TextureAnisotropy", "16.000000"}, {"FSAA", "0"}}, 2},
};

struct cSetup
{
	bool mbActive = false;
	bool mbFinished = false; // Only the last page is left
	std::string msSource, msTarget, msSourceError, msTargetError;
	std::string msData; // Empty if there is no game in msSource
	bool mbHasSettings = false, mbLink = true;
	eRtxCard mCard = eRtxCard_None;
	int mlPreset = -1; // -1 keeps the settings, also the ones of upscaling
	std::string msUpscaling = "Off";
	bool mbRayReconstruction = false;
	std::string msError;
	cInstall mInstall;
};
static cSetup gSetup;

// The dialogs answer in another thread.
static std::mutex gDialogMutex;
static std::string gsPicked;
static int glPickedField = -1;

static void SDLCALL OnFolderPicked(void *apField, const char *const *apFiles, int)
{
	if(!apFiles || !apFiles[0]) return;
	std::lock_guard<std::mutex> lock(gDialogMutex);
	gsPicked = apFiles[0];
	glPickedField = (int)(intptr_t)apField;
}

static void CheckSetup()
{
	gSetup.msData = FindGameData(gSetup.msSource, gSetup.msSourceError);
	gSetup.msTargetError = CheckTarget(gSetup.msTarget, gSetup.msData, gsProgramDir);
	gSetup.msError.clear();
}

static void StartSetup()
{
	gSetup.mbActive = true;
	gSetup.msSource = FindSteamGame();
	gSetup.msTarget = GetDefaultTarget();
	// Only this version of the game has this entry, the settings of the original one are no reason to keep them.
	gSetup.mbHasSettings = !Get("Graphics", "RenderBackend", "").empty();
	gSetup.mCard = FindRtxCard();
	gSetup.mlPreset = gSetup.mbHasSettings ? -1 : gSetup.mCard != eRtxCard_None ? 3 : 1;
	// 4K has so many pixels that fewer of them are enough.
	const SDL_DisplayMode *pMode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
	const float fPixels = pMode ? pMode->w * pMode->h * pMode->pixel_density * pMode->pixel_density : 0.0f;
	gSetup.msUpscaling = fPixels > 6000000.0f ? "Performance" : "Quality";
	CheckSetup();
}

// The presets without ray tracing keep the choice for later, the game does not use it then.
static bool CanUseUpscaling() { return gSetup.mlPreset >= 0 && gvPresets[gSetup.mlPreset].mlRayLevel >= 0; }
static bool CanUseRayReconstruction() { return CanUseUpscaling() && gSetup.mCard != eRtxCard_None && gSetup.msUpscaling != "Off"; }

static void FinishSetup()
{
	const bool bSame = IsSameFolder(gSetup.msTarget, gsProgramDir);
	gsGameDir = gsProgramDir = gSetup.msTarget + "\\";
	FillChoices();
	Load();
	if(gSetup.mlPreset >= 0)
	{
		// These are the same for all presets.
		for(const auto &value : tChoices{{"ShaderQuality", "3"}, {"TextureSizeLevel", "0"}, {"TextureFilter", "1"}, {"PostEffects", "true"}, {"Bloom", "true"},
			{"MotionBlur", "false"}, {"Refractions", "false"}, {"IndirectLight", "true"}, {"ModernLight", "true"}, {"AmbientLight", "Off"}, {"HdrBloom", "true"},
			{"AntiAliasing", "true"}})
			Set("Graphics", value.first, value.second);
		const cPreset &preset = gvPresets[gSetup.mlPreset];
		for(const auto &value : preset.mvValues) Set("Graphics", value.first, value.second);
		if(preset.mlRayLevel >= 0) SetRayLevel(gvRayLevels[preset.mlRayLevel]);
		Set("Graphics", "Upscaler", "Auto");
		Set("Graphics", "DLSS", gSetup.msUpscaling);
		Set("Graphics", "DLSSModel", gSetup.mCard == eRtxCard_Old ? "4" : "Auto");
		Set("Graphics", "RayReconstruction", CanUseRayReconstruction() && gSetup.mbRayReconstruction ? "true" : "false");
	}
	if(!gSetup.mbHasSettings) SetDesktopSize();
	const bool bSaved = Save();
	const std::string sLinkError = gSetup.mbLink ? CreateLink(GetDesktopLink(), gsProgramDir + "PenumbraLauncher.exe") : "";
	if(!bSame)
	{
		// There is a launcher in the new folder now, this one has nothing left to do.
		gSetup.msError = bSaved ? sLinkError : gsStatus;
		if(!sLinkError.empty()) gSetup.mbLink = false;
		gSetup.mbFinished = true;
		return;
	}
	if(bSaved) gsStatus = sLinkError.empty() ? "Installed." : "Installed. " + sLinkError;
	gSetup.mbActive = false;
}

// The last page of the setup. Returns false when the launcher should close.
static bool DrawSetupEnd(bool abClose)
{
	const ImGuiStyle &style = ImGui::GetStyle();
	const ImVec2 vSize = ImGui::GetIO().DisplaySize;
	const float fHeight = ImGui::GetFrameHeight() * 1.3f, fWidth = ImGui::GetFontSize() * 7.5f;
	BeginMainWindow("Setup");
	ImGui::TextDisabled("Initial setup");

	if(ImGui::BeginChild("end", ImVec2(0, vSize.y - ImGui::GetCursorPosY() - fHeight - style.WindowPadding.y * 2), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened))
	{
		const auto Gap = [] { ImGui::Dummy(ImVec2(0, ImGui::GetFontSize() * 0.6f)); };
		ImGui::PushFont(nullptr, style.FontSizeBase * 1.4f);
		ImGui::TextColored(gHeadingColor, "The game is installed");
		ImGui::PopFont();
		Gap();
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextUnformatted(gSetup.mbLink ? "To play, use the new shortcut on your desktop, or start PenumbraLauncher.exe in this folder:" :
			"To play, start PenumbraLauncher.exe in this folder:");
		ImGui::TextColored(gHeadingColor, "%s", gSetup.msTarget.c_str());
		Gap();
		ImGui::TextUnformatted("You do not need this launcher any more. You can delete it, the other files from the zip and the zip itself.");
		if(!gSetup.msError.empty())
		{
			Gap();
			ImGui::TextColored(gNoteColor, "%s", gSetup.msError.c_str());
		}
		ImGui::PopTextWrapPos();
	}
	ImGui::EndChild();

	ImGui::SetCursorPos(ImVec2(vSize.x - fWidth - style.WindowPadding.x, vSize.y - fHeight - style.WindowPadding.y));
	ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_ButtonHovered]);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, style.Colors[ImGuiCol_ButtonActive]);
	const bool bClose = ImGui::Button("Close", ImVec2(fWidth, fHeight));
	ImGui::PopStyleColor(2);
	ImGui::End();
	return !abClose && !bClose;
}

// The name and a smaller text in the second column. An error takes the place of the text.
static void SetupText(const char *apName, const char *apHelp, const std::string &asError)
{
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(apName);
	PushSmallFont();
	ImGui::PushStyleColor(ImGuiCol_Text, asError.empty() ? ImGui::GetStyle().Colors[ImGuiCol_TextDisabled] : gNoteColor);
	ImGui::PushTextWrapPos(0.0f);
	ImGui::TextUnformatted(asError.empty() ? apHelp : asError.c_str());
	ImGui::PopTextWrapPos();
	ImGui::PopStyleColor();
	ImGui::PopFont();
}

static void SetupFolder(int alField, std::string &asFolder, SDL_Window *apWindow)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::PushID(alField);
	const float fButton = ImGui::GetFontSize() * 5.5f, fSpace = ImGui::GetStyle().ItemInnerSpacing.x;
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - fButton - fSpace);
	if(ImGui::InputText("##folder", &asFolder)) CheckSetup();
	ImGui::SameLine(0, fSpace);
	if(ImGui::Button("Browse", ImVec2(fButton, 0)))
		SDL_ShowOpenFolderDialog(OnFolderPicked, (void *)(intptr_t)alField, apWindow, FolderExists(asFolder) ? asFolder.c_str() : nullptr, false);
	ImGui::PopID();
}

// Draws the first setup. Returns false when the launcher should close.
static bool DrawSetup(SDL_Window *apWindow, bool abClose)
{
	{
		std::lock_guard<std::mutex> lock(gDialogMutex);
		if(glPickedField >= 0 && !gSetup.mInstall.IsRunning())
		{
			if(glPickedField == 0) gSetup.msSource = gsPicked;
			else gSetup.msTarget = GetTargetIn(gsPicked, gsProgramDir);
			CheckSetup();
		}
		glPickedField = -1;
	}

	std::string sError;
	if(gSetup.mInstall.TakeResult(sError))
	{
		if(sError.empty()) FinishSetup();
		else gSetup.msError = sError;
	}
	if(gSetup.mbFinished) return DrawSetupEnd(abClose);

	const bool bRunning = gSetup.mInstall.IsRunning();
	const ImGuiStyle &style = ImGui::GetStyle();
	const ImVec2 vSize = ImGui::GetIO().DisplaySize;
	const float fHeight = ImGui::GetFrameHeight() * 1.3f, fWidth = ImGui::GetFontSize() * 7.5f;
	BeginMainWindow("Setup");
	ImGui::TextDisabled("Initial setup");

	if(ImGui::BeginChild("fields", ImVec2(0, vSize.y - ImGui::GetCursorPosY() - fHeight - style.WindowPadding.y * 2), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened))
	{
		ImGui::BeginDisabled(bRunning);
		ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(style.CellPadding.x * 2, style.CellPadding.x * 2.5f));
		if(ImGui::BeginTable("setup", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp))
		{
			ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 1.15f);
			ImGui::TableSetupColumn("Text", ImGuiTableColumnFlags_WidthStretch, 1.0f);

			SetupFolder(0, gSetup.msSource, apWindow);
			SetupText("Original game", "The folder of Penumbra: Overture from Steam, GOG or a disc.", gSetup.msSourceError);

			SetupFolder(1, gSetup.msTarget, apWindow);
			SetupText("Install to", "The new game goes here and needs about 1 GB. The original game stays as it is, but both use the same saved games and settings.",
				gSetup.msTargetError);

			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			const char *pKeep = "Keep my settings";
			if(ImGui::BeginCombo("##preset", gSetup.mlPreset < 0 ? pKeep : gvPresets[gSetup.mlPreset].mpName, ImGuiComboFlags_HeightLarge))
			{
				if(gSetup.mbHasSettings && ImGui::Selectable(pKeep, gSetup.mlPreset < 0)) gSetup.mlPreset = -1;
				for(int i = 0; i < (int)gvPresets.size(); ++i)
					if(ImGui::Selectable(gvPresets[i].mpName, i == gSetup.mlPreset)) gSetup.mlPreset = i;
				ImGui::EndCombo();
			}
			std::string sPreset = gSetup.mlPreset < 0 ? "From the version that you already have." : gvPresets[gSetup.mlPreset].mpHelp;
			if(gSetup.mlPreset >= 0 && gvPresets[gSetup.mlPreset].mlRayLevel >= 0 && gSetup.mCard == eRtxCard_None)
				sPreset += " No GeForce RTX found: without hardware ray tracing the game uses its normal light.";
			SetupText("Graphics", (sPreset + " You can change everything later.").c_str(), "");

			const bool bKeep = gSetup.mlPreset < 0;
			const auto GetUpscalingText = [](const std::string &asValue)
			{
				// The costs in the list are for another model.
				const std::string sText = GetChoiceText(FindOption("DLSS").mvChoices, asValue);
				return sText.substr(0, sText.find(" ("));
			};
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::BeginDisabled(!CanUseUpscaling());
			if(ImGui::BeginCombo("##upscaling", GetUpscalingText(bKeep ? Get("Graphics", "DLSS", "Performance") : gSetup.msUpscaling).c_str()))
			{
				for(const auto &choice : FindOption("DLSS").mvChoices)
					if(ImGui::Selectable(GetUpscalingText(choice.second).c_str(), choice.second == gSetup.msUpscaling)) gSetup.msUpscaling = choice.second;
				ImGui::EndCombo();
			}
			ImGui::EndDisabled();
			SetupText("Upscaling", bKeep ? "From your settings." : !CanUseUpscaling() ? "Only with ray tracing." : gSetup.mCard != eRtxCard_None ?
				"DLSS draws fewer pixels and lets a neural network do the rest. Quality is sharper, Performance is faster." :
				"FSR draws fewer pixels and puts the picture together from several of them. Quality is sharper, Performance is faster.", "");

			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			bool bReconstruction = bKeep ? GetBool("Graphics", "RayReconstruction", false) : CanUseRayReconstruction() && gSetup.mbRayReconstruction;
			ImGui::BeginDisabled(!CanUseRayReconstruction());
			if(Switch("##reconstruction", &bReconstruction)) gSetup.mbRayReconstruction = bReconstruction;
			ImGui::EndDisabled();
			SetupText("Ray Reconstruction", bKeep ? "From your settings." : !CanUseRayReconstruction() ? "Only with DLSS." :
				"Another neural network takes the noise out of reflections. Can cost more than half of the frame rate.", "");

			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			Switch("##link", &gSetup.mbLink);
			SetupText("Desktop shortcut", "Opens this launcher.", "");
			ImGui::EndTable();
		}
		ImGui::PopStyleVar();
		ImGui::EndDisabled();
	}
	ImGui::EndChild();

	const float fBottom = vSize.y - fHeight - style.WindowPadding.y, fRight = vSize.x - fWidth - style.WindowPadding.x;
	const float fEnd = fRight - style.ItemSpacing.x * 1.5f;
	ImGui::SetCursorPosY(fBottom);
	if(bRunning)
	{
		const float fProgress = gSetup.mInstall.GetProgress();
		ImGui::ProgressBar(fProgress, ImVec2(fEnd - style.WindowPadding.x, fHeight), ("Copying the game: " + std::to_string((int)(fProgress * 100.0f)) + "%").c_str());
	}
	else if(!gSetup.msError.empty())
	{
		ImGui::SetCursorPosY(fBottom + (fHeight - ImGui::CalcTextSize(gSetup.msError.c_str(), nullptr, false, fEnd - style.WindowPadding.x).y) * 0.5f);
		ImGui::PushTextWrapPos(fEnd);
		ImGui::TextColored(gNoteColor, "%s", gSetup.msError.c_str());
		ImGui::PopTextWrapPos();
	}
	ImGui::SetCursorPos(ImVec2(fRight, fBottom));
	if(bRunning)
	{
		if(ImGui::Button("Cancel", ImVec2(fWidth, fHeight))) gSetup.mInstall.Cancel();
	}
	else
	{
		ImGui::BeginDisabled(gSetup.msData.empty() || !gSetup.msTargetError.empty());
		ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_ButtonHovered]);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, style.Colors[ImGuiCol_ButtonActive]);
		if(ImGui::Button("Install", ImVec2(fWidth, fHeight)))
		{
			// The folders may have changed since the last check.
			CheckSetup();
			if(!gSetup.msData.empty() && gSetup.msTargetError.empty()) gSetup.mInstall.Start(gSetup.msData, gsProgramDir, gSetup.msTarget);
		}
		ImGui::PopStyleColor(2);
		ImGui::EndDisabled();
	}
	ImGui::End();

	if(abClose) gSetup.mInstall.Cancel();
	return !abClose;
}

#endif // _WIN32

//////////////////////////////////////////////////////////////////////////
// MAIN
//////////////////////////////////////////////////////////////////////////

static void DrawBackground(SDL_Texture *apBackground)
{
	if(!apBackground) return;
	// Fill the window and keep the shape of the picture.
	const ImVec2 vSize = ImGui::GetIO().DisplaySize;
	const float fScale = std::max(vSize.x / apBackground->w, vSize.y / apBackground->h);
	ImDrawList *pList = ImGui::GetBackgroundDrawList();
	pList->AddImage((ImTextureID)(intptr_t)apBackground, ImVec2(0, 0), ImVec2(apBackground->w * fScale, apBackground->h * fScale));
	pList->AddRectFilled(ImVec2(0, 0), vSize, IM_COL32(8, 12, 15, 165));
}

// Draws the whole window. Returns false when the launcher should close.
static bool DrawWindow(SDL_Texture *apBackground, bool abClose)
{
	const ImVec2 vSize = ImGui::GetIO().DisplaySize;
	DrawBackground(apBackground);

	bool bRun = true;
	BeginMainWindow("Launcher");

	const ImGuiStyle &style = ImGui::GetStyle();
	const std::string sSummary = GetSummary();
	const float fSummary = ImGui::CalcTextSize(sSummary.c_str()).x;
	if(fSummary < vSize.x - style.WindowPadding.x * 2 - ImGui::GetItemRectSize().x - ImGui::GetFontSize())
	{
		// On the same height as the lower part of the title
		const float fLine = ImGui::GetItemRectMax().y - ImGui::GetTextLineHeight() * 1.25f;
		ImGui::SameLine(vSize.x - style.WindowPadding.x - fSummary);
		ImGui::SetCursorPosY(fLine);
		ImGui::TextDisabled("%s", sSummary.c_str());
	}

	const float fHeight = ImGui::GetFrameHeight() * 1.3f, fWidth = ImGui::GetFontSize() * 7.5f;
	const float fTop = ImGui::GetCursorPosY(), fPages = vSize.y - fTop - fHeight - style.WindowPadding.y * 2;
	const ImGuiChildFlags flags = ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(style.WindowPadding.x * 0.5f, style.WindowPadding.x * 0.5f));
	if(ImGui::BeginChild("pages", ImVec2(ImGui::GetFontSize() * 9, fPages), flags)) DrawPageList();
	ImGui::EndChild();
	ImGui::PopStyleVar();
	ImGui::SameLine();
	// Every page has its own name, so it keeps its place when it is scrolled.
	if(ImGui::BeginChild(gvPages[glPage], ImVec2(0, fPages), flags)) DrawPage(gvPages[glPage]);
	ImGui::EndChild();

	const float fBottom = vSize.y - fHeight - style.WindowPadding.y;
	ImGui::SetCursorPosY(fBottom);
	if(ImGui::Button("Defaults", ImVec2(fWidth, fHeight))) SetDefaults();

	std::string sText;
	ImVec4 color = style.Colors[ImGuiCol_Text];
	if(!gsDebugLevel.empty() && (gsStatus.empty() || gsStatus == "Saved.")) sText = "Debug: " + gsDebugLevel;
	else if(!gsStatus.empty()) sText = gsStatus;
	else if(!FileExists(gsGameDir + "resources.cfg"))
	{
		sText = "The game data is missing. Put the launcher into the folder of the game.";
		color = gNoteColor;
	}
	else if(gbChanged)
	{
		sText = "Changes are not saved yet.";
		color = style.Colors[ImGuiCol_TextDisabled];
	}
	const float fRight = vSize.x - fWidth * 2 - style.ItemSpacing.x - style.WindowPadding.x;
	if(!sText.empty())
	{
		const float fLeft = style.WindowPadding.x + fWidth + style.ItemSpacing.x * 1.5f, fEnd = fRight - style.ItemSpacing.x * 1.5f;
		ImGui::SameLine(fLeft);
		ImGui::SetCursorPosY(fBottom + (fHeight - ImGui::CalcTextSize(sText.c_str(), nullptr, false, fEnd - fLeft).y) * 0.5f);
		ImGui::PushTextWrapPos(fEnd);
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		ImGui::TextUnformatted(sText.c_str());
		ImGui::PopStyleColor();
		ImGui::PopTextWrapPos();
	}

	ImGui::SetCursorPos(ImVec2(fRight, fBottom));
	if(ImGui::Button("Save", ImVec2(fWidth, fHeight))) Save();
	ImGui::SameLine();
	ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_ButtonHovered]);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, style.Colors[ImGuiCol_ButtonActive]);
	if(ImGui::Button(gsDebugLevel.empty() ? "Play" : "Spawn", ImVec2(fWidth, fHeight)) && Save() && StartGame(gsDebugLevel)) bRun = false;
	ImGui::PopStyleColor(2);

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

	if(const char *pBase = SDL_GetBasePath()) gsProgramDir = pBase;
	if(!FileExists("resources.cfg")) gsGameDir = gsProgramDir;

	const float fScale = std::max(SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()), 1.0f);
	SDL_Window *pWindow = nullptr;
	SDL_Renderer *pRenderer = nullptr;
	if(!SDL_CreateWindowAndRenderer("Penumbra: Overture NVRHI Launcher", (int)(1040 * fScale), (int)(720 * fScale),
		SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &pWindow, &pRenderer))
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Penumbra: Overture", SDL_GetError(), nullptr);
		return 1;
	}
	SDL_SetWindowMinimumSize(pWindow, (int)(760 * fScale), (int)(480 * fScale));
	SDL_SetRenderVSync(pRenderer, 1);

	// The picture comes from the data of the game, the launcher works without it.
	const auto LoadBackground = [&] { return IMG_LoadTexture(pRenderer, (gsGameDir + "graphics/menu/menu_background.jpg").c_str()); };
	SDL_Texture *pBackground = LoadBackground();

	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	// The font of Windows is easier to read and has more letters, for example for the names of sound devices.
	const char *pWindows = SDL_getenv("WINDIR");
	const std::string sFont = std::string(pWindows ? pWindows : "") + "/Fonts/segoeui.ttf";
	if(!pWindows || !FileExists(sFont) || !ImGui::GetIO().Fonts->AddFontFromFileTTF(sFont.c_str()))
		ImGui::GetIO().Fonts->AddFontDefaultVector();
	SetStyle(fScale);
	ImGui_ImplSDL3_InitForSDLRenderer(pWindow, pRenderer);
	ImGui_ImplSDLRenderer3_Init(pRenderer);

	FillChoices();
	Load();
#ifdef _WIN32
	if(!FileExists(gsGameDir + "resources.cfg")) StartSetup();
#endif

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
#ifdef _WIN32
		if(gSetup.mbActive)
		{
			bRun = DrawSetup(pWindow, bClose);
			if(!gSetup.mbActive) pBackground = LoadBackground();
		}
		else
#endif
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

/*
 * Copyright (C) 2006-2010 - Frictional Games
 *
 * This file is part of Penumbra Overture.
 *
 * Penumbra Overture is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Penumbra Overture is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Penumbra Overture.  If not, see <http://www.gnu.org/licenses/>.
 */
#ifndef GAME_DEFAULT_ACTIONS_H
#define GAME_DEFAULT_ACTIONS_H

// The actions of the game with their default buttons. Also used by the launcher.

#include "System/SystemTypes.h"
#include "Input/InputTypes.h"

using namespace hpl;

struct cButtonHandlerAction
{
	tString msName;
	tString msType;
	int mlVal;
	bool mbConfig;
};

static tString gsLastPlayerAction = "GlowStick";
static cButtonHandlerAction gvDefaultActions[] = {
{"Forward","Keyboard",eKey_w,true},
{"Backward","Keyboard",eKey_s,true},
{"Left","Keyboard",eKey_a,true},
{"Right","Keyboard",eKey_d,true},

{"LeanLeft","Keyboard",eKey_q,true},
{"LeanRight","Keyboard",eKey_e,true},

{"Run","Keyboard",eKey_LSHIFT,true},
{"Jump","Keyboard",eKey_SPACE,true},
{"Crouch","Keyboard",eKey_LCTRL,true},

{"InteractMode","Keyboard",eKey_r,true},
{"LookMode","MouseButton",eMButton_Middle,true},

{"Holster","Keyboard",eKey_x,true},

{"Examine","MouseButton",eMButton_Right,true},
{"Interact","MouseButton",eMButton_Left,true},

{"Inventory","Keyboard",eKey_TAB,true},
{"NoteBook","Keyboard",eKey_n,true},
{"PersonalNotes","Keyboard",eKey_p,true},

{"WheelUp","MouseButton",eMButton_WheelUp,true},
{"WheelDown","MouseButton",eMButton_WheelDown,true},

{"Flashlight","Keyboard",eKey_f,true},
{"GlowStick","Keyboard",eKey_g,true},

{"Escape","Keyboard",eKey_ESCAPE,false},
{"Enter","Keyboard",eKey_RETURN,false},
{"MouseClick","MouseButton",eMButton_Left,false},
{"MouseClickRight","MouseButton",eMButton_Right,false},

{"RightClick","MouseButton",eMButton_Right,false},
{"LeftClick","MouseButton",eMButton_Left,false},

{"One","Keyboard",eKey_1,false},
{"Two","Keyboard",eKey_2,false},
{"Three","Keyboard",eKey_3,false},
{"Four","Keyboard",eKey_4,false},
{"Five","Keyboard",eKey_5,false},
{"Six","Keyboard",eKey_6,false},
{"Seven","Keyboard",eKey_7,false},
{"Eight","Keyboard",eKey_8,false},
{"Nine","Keyboard",eKey_9,false},

//Debug:
{"ResetGame","Keyboard",eKey_F1,false},
{"ToggleInfo","Keyboard",eKey_F3,false},
{"SaveGame","Keyboard",eKey_F4,false},
{"LoadGame","Keyboard",eKey_F5,false},
//{"LockInput","Keyboard",eKey_k,false},
{"Screenshot","Keyboard",eKey_F12,false},
// Several frames in a row, to see flicker
{"BurstScreenshot","Keyboard",eKey_F9,false},

//{"Hit","Keyboard",eKey_h,false},
//{"Log","Keyboard",eKey_l,false},
//{"Taunt","Keyboard",eKey_t,false},
{"PrintLog","Keyboard",eKey_l,false},

{"","",0,false}
};

// Default plug-and-play SDL3 gamepad bindings (secondary actions so keyboard/mouse
// stays intact and both input methods work simultaneously out of the box).
static cButtonHandlerAction gvDefaultGamepadActions[] = {
{"Forward","None",-1,true},
{"Backward","None",-1,true},
{"Left","None",-1,true},
{"Right","None",-1,true},

{"LeanLeft","GamepadButton",eGamepadButton_LeftShoulder,true},
{"LeanRight","GamepadButton",eGamepadButton_RightShoulder,true},

{"Run","GamepadButton",eGamepadButton_LeftStick,true},
{"Jump","GamepadButton",eGamepadButton_A,true},
{"Crouch","GamepadButton",eGamepadButton_B,true},

{"InteractMode","GamepadButton",eGamepadButton_RightStick,true},
{"LookMode","GamepadButton",eGamepadButton_DPadRight,true},

{"Holster","GamepadButton",eGamepadButton_DPadLeft,true},

{"Examine","GamepadButton",eGamepadButton_LeftTrigger,true},
{"Interact","GamepadButton",eGamepadButton_RightTrigger,true},

{"Inventory","GamepadButton",eGamepadButton_Back,true},
{"NoteBook","GamepadButton",eGamepadButton_DPadUp,true},
{"PersonalNotes","GamepadButton",eGamepadButton_DPadDown,true},

{"WheelUp","GamepadButton",eGamepadButton_DPadUp,false},
{"WheelDown","GamepadButton",eGamepadButton_DPadDown,false},

{"Flashlight","GamepadButton",eGamepadButton_X,true},
{"GlowStick","GamepadButton",eGamepadButton_Y,true},

{"Escape","GamepadButton",eGamepadButton_Start,false},

{"","",0,false}
};

#endif // GAME_DEFAULT_ACTIONS_H

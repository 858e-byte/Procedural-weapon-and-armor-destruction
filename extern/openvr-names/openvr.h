// Procedural Armor Destruction, VR edition - the names of OpenVR that CommonLibSSE-NG's headers mention, and nothing else.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This is NOT Valve's openvr.h (its copy is an empty submodule in our CommonLibSSE-NG). The mod never calls OpenVR: the interfaces
// are only declared, so that any use of one is a build error. If the mod ever needs OpenVR, put the real header here instead.
#pragma once

#include <cstdint>

namespace vr
{
	class IVRSystem;
	class IVRChaperone;
	class IVRChaperoneSetup;
	class IVRCompositor;
	class IVROverlay;
	class IVRResources;
	class IVRRenderModels;
	class IVRExtendedDisplay;
	class IVRSettings;
	class IVRApplications;
	class IVRTrackedCamera;
	class IVRScreenshots;
	class IVRDriverManager;
	struct Texture_t;
	struct VRTextureBounds_t;

	enum EVRCompositorError : int;
	enum ETrackedControllerRole : int;
	enum EVREye : int;
	enum EVRSubmitFlags : int { Submit_Default = 0 };
	enum EVRInitError : int { VRInitError_None = 0 };

	using TrackedDeviceIndex_t = std::uint32_t;
	using VROverlayHandle_t = std::uint64_t;

	struct VRControllerAxis_t
	{
		float x, y;
	};
	struct VRControllerState_t
	{
		std::uint32_t      unPacketNum;
		std::uint64_t      ulButtonPressed;
		std::uint64_t      ulButtonTouched;
		VRControllerAxis_t rAxis[5];
	};
	static_assert(sizeof(VRControllerState_t) == 0x40);

	extern const char* const IVROverlay_Version;  // never defined: a use does not link
}

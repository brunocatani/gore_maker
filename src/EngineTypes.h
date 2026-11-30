#pragma once
// The engine types SCISSORS' seams name, declared by CommonLibF4VR. Its
// headers lean on a plugin's precompiled header for what they use, so the
// ones Decals.h reaches are given what they need first; and all of them come
// before the Windows D3D11 header, the order CommonLib's own D3D11
// declarations need.
#include <RE/Bethesda/BSLock.h>
#include <RE/Bethesda/BSTArray.h>
#include <Decals.h>

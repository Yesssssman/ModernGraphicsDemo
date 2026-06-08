// Pre-compiled Header

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN // Exclude rarely-used stuff from Windows headers.
#endif

#include <windows.h>

// Tools > Nuget Package Manager > Intall Microsoft.Direct3D.D3D12 and Microsoft.Direct3D.DXC
// d3dx12.h is not included in Windows kits

#include <d3d12.h>
#include <dxgi1_6.h>
#include <D3Dcompiler.h>
#include <DirectXMath.h>
#include "include/d3dx12/d3dx12.h"

#include <string>
#include <wrl.h>
#include <shellapi.h>

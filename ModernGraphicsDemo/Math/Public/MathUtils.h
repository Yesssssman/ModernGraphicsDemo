#pragma once

#ifndef DIRECTX_MATH_VERSION
#error DirectXMath was not included correctly
#endif

#include "pch.h"

using namespace DirectX;

struct Vertex
{
    XMFLOAT3 position;
    XMFLOAT4 color;
};
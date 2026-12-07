#pragma once
#include <Windows.h>
#include <d3d11.h>
#include <d3d11on12.h>

extern "C" decltype(D3D11CreateDevice) ForwardD3D11CreateDevice;
extern "C" decltype(D3D11CreateDeviceAndSwapChain) ForwardD3D11CreateDeviceAndSwapChain;
extern "C" decltype(D3D11On12CreateDevice) ForwardD3D11On12CreateDevice;

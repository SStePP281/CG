#ifndef D3DUTIL_HPP
#define D3DUTIL_HPP

#include <string>
#include <unordered_map>

#include <Windows.h>
#include <wrl/client.h>

#include <d3d12.h>
#include <DirectXColors.h>
#include <dxgiformat.h>
#include <DirectXCollision.h>

#include <dxcapi.h>
#pragma comment(lib, "dxcompiler.lib")

#include "MathHelper.h"

using Microsoft::WRL::ComPtr;
using namespace DirectX;

class D3DUtil
{
public:
    static ComPtr<ID3D12Resource> CreateDefaultBuffer(ID3D12Device* device, ID3D12GraphicsCommandList* cmdList, const void* initData, UINT64 byteSize, ComPtr<ID3D12Resource>& uploadBuffer);
    static ComPtr<ID3D12Resource> CreateDefaultHeapBuffer(ID3D12Device* device, UINT64 size, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_COMMON);
    
    static UINT CalcConstantBufferSize(UINT byteSize);
    
    static ComPtr<ID3DBlob> CompileShader(const std::wstring& filename, const D3D_SHADER_MACRO* defines, const std::string& entrypoint, const std::string& target);

    static ComPtr<IDxcBlob> CompileDxc(const std::wstring& path, const wchar_t* entry, const wchar_t* target, const std::wstring& includeDir);
    static ComPtr<IDxcBlob> CompileRtLibrary(const std::wstring& path, const std::wstring& includeDir);
};

#endif // !D3DUTIL_HPP
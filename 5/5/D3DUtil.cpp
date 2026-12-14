#include "D3DUtil.h"
#include "ThrowIfFaild.h"

#include <d3dx12.h>
#include <d3dcompiler.h>

#include <iostream>
#include <string> 
#include <filesystem>

ComPtr<ID3D12Resource> D3DUtil::CreateDefaultBuffer(ID3D12Device* device, ID3D12GraphicsCommandList* cmdList, const void* initData, UINT64 byteSize, ComPtr<ID3D12Resource>& uploadBuffer)
{
	ComPtr<ID3D12Resource> defaultBuffer;
	CD3DX12_HEAP_PROPERTIES heapPr = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
	CD3DX12_RESOURCE_DESC bs = CD3DX12_RESOURCE_DESC::Buffer(byteSize);
	ThrowIfFailed(device->CreateCommittedResource(&heapPr, D3D12_HEAP_FLAG_NONE, &bs, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(defaultBuffer.GetAddressOf())));
	heapPr = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
	ThrowIfFailed(device->CreateCommittedResource(&heapPr, D3D12_HEAP_FLAG_NONE, &bs, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(uploadBuffer.GetAddressOf())));

	D3D12_SUBRESOURCE_DATA subResourceData = {};
	subResourceData.pData = initData;
	subResourceData.RowPitch = byteSize;
	subResourceData.SlicePitch = subResourceData.RowPitch;

	CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(defaultBuffer.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
	cmdList->ResourceBarrier(1, &barrier);
	UpdateSubresources<1>(cmdList, defaultBuffer.Get(), uploadBuffer.Get(), 0, 0, 1, &subResourceData);
	barrier = CD3DX12_RESOURCE_BARRIER::Transition(defaultBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_GENERIC_READ);
	cmdList->ResourceBarrier(1, &barrier);

	return defaultBuffer;
}

ComPtr<ID3D12Resource> D3DUtil::CreateDefaultHeapBuffer(ID3D12Device* device, UINT64 size, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES initialState)
{
	auto heapProps = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
	auto desc = CD3DX12_RESOURCE_DESC::Buffer(size, flags);

	ComPtr<ID3D12Resource> resource;

	ThrowIfFailed(device->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &desc, initialState, nullptr, IID_PPV_ARGS(&resource)));

	return resource;
}

UINT D3DUtil::CalcConstantBufferSize(UINT byteSize)
{
	return (byteSize + 255) & ~255;
}

ComPtr<ID3DBlob> D3DUtil::CompileShader(const std::wstring& filename, const D3D_SHADER_MACRO* defines, const std::string& entrypoint, const std::string& target)
{
	UINT compileFlags = 0;

#if defined(DEBUG)||defined(_DEBUG)
	compileFlags = D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif

	HRESULT hr = S_OK;
	ComPtr<ID3DBlob> byteCode = nullptr;
	ComPtr<ID3DBlob> errors;
	hr = D3DCompileFromFile(filename.c_str(), defines, D3D_COMPILE_STANDARD_FILE_INCLUDE, entrypoint.c_str(), target.c_str(), compileFlags, 0, &byteCode, &errors);

	if (errors)
	{
		OutputDebugStringA((char*)errors->GetBufferPointer());
	}
	
	ThrowIfFailed(hr);
	return byteCode;
}

ComPtr<IDxcBlob> D3DUtil::CompileDxc(const std::wstring& path, const wchar_t* entry, const wchar_t* target, const std::wstring& includeDir)
{
	ComPtr<IDxcUtils> utils;
	ComPtr<IDxcCompiler3> compiler;
	ThrowIfFailed(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils)));
	ThrowIfFailed(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)));

	ComPtr<IDxcBlobEncoding> source;
	ThrowIfFailed(utils->LoadFile(path.c_str(), nullptr, &source));

	DxcBuffer buf = {};
	buf.Ptr = source->GetBufferPointer();
	buf.Size = source->GetBufferSize();
	buf.Encoding = DXC_CP_ACP;

	const std::wstring fileDir = std::filesystem::path(path).parent_path().wstring();

	std::vector<LPCWSTR> args =
	{
		path.c_str(),
		L"-T", target,
		L"-I", includeDir.c_str(),
		L"-I", fileDir.c_str()
	};
	if (entry) { args.push_back(L"-E"); args.push_back(entry); }

	ComPtr<IDxcIncludeHandler> includeHandler;
	ThrowIfFailed(utils->CreateDefaultIncludeHandler(&includeHandler));

	ComPtr<IDxcResult> result;
	ThrowIfFailed(compiler->Compile(&buf, args.data(), (UINT32)args.size(), includeHandler.Get(), IID_PPV_ARGS(&result)));

	HRESULT status = S_OK;
	result->GetStatus(&status);
	if (FAILED(status))
	{
		ComPtr<IDxcBlobUtf8> errors;
		result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
		const char* msg = (errors && errors->GetStringLength()) ? errors->GetStringPointer() : "DXC: shader compilation failed";
		OutputDebugStringA(msg);
		throw std::runtime_error(msg);
	}

	ComPtr<IDxcBlob> object;
	ThrowIfFailed(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr));
	return object;
}

ComPtr<IDxcBlob> D3DUtil::CompileRtLibrary(const std::wstring& path, const std::wstring& includeDir)
{
	return CompileDxc(path, nullptr, L"lib_6_3", includeDir);
}

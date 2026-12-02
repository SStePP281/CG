#include "PostProcessPass.h"
#include "D3DUtil.h"
#include "ThrowIfFaild.h"

#include <algorithm>
#include <cstring>
#include "RayTracing.h"

static constexpr UINT SCENE_TEXTURE_COUNT = 4;

namespace RootParam
{
	enum : UINT { Input, SceneTextures, Params, Count };
}

PostProcessPass::PostProcessPass(GraphicsDevice& device, const PostProcessPassDesc& desc) : _desc(desc)
{
	_outputSrv = device.Srv().Allocate(1);
	_outputRtv = device.Rtv().Allocate(1);

	ID3D12Device* d = device.Device();

	CreateOutput(d);
	CreateViews(d);
	CreateParamsBuffer(d);
	BuildRootSignature(d);
	BuildPSO(d);
}

PostProcessPass::~PostProcessPass()
{
	if (_params && _paramsMapped) { _params->Unmap(0, nullptr); }
}

void PostProcessPass::OnResize(GraphicsDevice& device, Resolution res)
{
	_desc.Res = res;

	device.Release().Push(std::move(_output));
	_outputSrv = device.ReallocateSrv(_outputSrv);

	CreateOutput(device.Device());
	CreateViews(device.Device());
}

void PostProcessPass::Release(GraphicsDevice& device)
{
	if (_params && _paramsMapped)
	{
		_params->Unmap(0, nullptr);
		_paramsMapped = nullptr;
	}

	device.Release().Push(std::move(_output), &device.Srv(), _outputSrv);
	device.Release().Push(nullptr, &device.Rtv(), _outputRtv);
	device.Release().Push(std::move(_params));

	_outputSrv = {};
	_outputRtv = {};
}

void PostProcessPass::Execute(ID3D12GraphicsCommandList* cmdList, DescriptorRange input, DescriptorRange sceneTextures, D3D12_CPU_DESCRIPTOR_HANDLE rtv, UINT frameIndex)
{
	assert(input.Valid());

	cmdList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);

	cmdList->SetPipelineState(_pso.Get());
	cmdList->SetGraphicsRootSignature(_rootSignature.Get());

	cmdList->SetGraphicsRootDescriptorTable(RootParam::Input, input.Gpu());
	cmdList->SetGraphicsRootDescriptorTable(RootParam::SceneTextures, sceneTextures.Gpu());
	cmdList->SetGraphicsRootConstantBufferView(RootParam::Params, _params->GetGPUVirtualAddress() + (UINT64)frameIndex * _paramsStride);

	cmdList->IASetVertexBuffers(0, 0, nullptr);
	cmdList->IASetIndexBuffer(nullptr);
	cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	cmdList->DrawInstanced(3, 1, 0, 0);
}

void PostProcessPass::CreateOutput(ID3D12Device* device)
{
	D3D12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Tex2D(_desc.OutputFormat, _desc.Res.Width, _desc.Res.Height, 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);

	D3D12_CLEAR_VALUE clear = {};
	clear.Format = _desc.OutputFormat;
	clear.Color[3] = 1.0f;

	CD3DX12_HEAP_PROPERTIES heapProps(D3D12_HEAP_TYPE_DEFAULT);
	ThrowIfFailed(device->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(&_output)));
}

void PostProcessPass::CreateViews(ID3D12Device* device)
{
	D3D12_RENDER_TARGET_VIEW_DESC rtvDesc = {};
	rtvDesc.Format = _desc.OutputFormat;
	rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	device->CreateRenderTargetView(_output.Get(), &rtvDesc, _outputRtv.Cpu());

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Format = _desc.OutputFormat;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Texture2D.MipLevels = 1;
	device->CreateShaderResourceView(_output.Get(), &srvDesc, _outputSrv.Cpu());
}

void PostProcessPass::CreateParamsBuffer(ID3D12Device* device)
{
	_paramsStride = ((std::max)(_desc.ParamsSize, 1u) + 255) & ~255u;

	CD3DX12_HEAP_PROPERTIES heapProps(D3D12_HEAP_TYPE_UPLOAD);
	CD3DX12_RESOURCE_DESC bufDesc = CD3DX12_RESOURCE_DESC::Buffer((UINT64)_paramsStride * GraphicsDevice::FRAME_COUNT);

	ThrowIfFailed(device->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &bufDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&_params)));

	ThrowIfFailed(_params->Map(0, nullptr, reinterpret_cast<void**>(&_paramsMapped)));
	memset(_paramsMapped, 0, (size_t)_paramsStride * GraphicsDevice::FRAME_COUNT);
}

void PostProcessPass::BuildRootSignature(ID3D12Device* device)
{
	CD3DX12_DESCRIPTOR_RANGE inputRange;
	inputRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0);

	CD3DX12_DESCRIPTOR_RANGE sceneRange;
	sceneRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, SCENE_TEXTURE_COUNT, 1);

	CD3DX12_ROOT_PARAMETER params[RootParam::Count];
	params[RootParam::Input].InitAsDescriptorTable(1, &inputRange, D3D12_SHADER_VISIBILITY_PIXEL);
	params[RootParam::SceneTextures].InitAsDescriptorTable(1, &sceneRange, D3D12_SHADER_VISIBILITY_PIXEL);
	params[RootParam::Params].InitAsConstantBufferView(0, 0, D3D12_SHADER_VISIBILITY_PIXEL);

	CD3DX12_STATIC_SAMPLER_DESC samplers[2] =
	{
		CD3DX12_STATIC_SAMPLER_DESC(0, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP),
		CD3DX12_STATIC_SAMPLER_DESC(1, D3D12_FILTER_MIN_MAG_MIP_POINT,  D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP)
	};

	CD3DX12_ROOT_SIGNATURE_DESC rootSigDesc(RootParam::Count, params, _countof(samplers), samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE);

	ComPtr<ID3DBlob> serialized, error;
	HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), error.GetAddressOf());

	if (error) { OutputDebugStringA((char*)error->GetBufferPointer()); }
	ThrowIfFailed(hr);

	ThrowIfFailed(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&_rootSignature)));
}

void PostProcessPass::BuildPSO(ID3D12Device* device)
{
	std::wstring path(_desc.ShaderPath.begin(), _desc.ShaderPath.end());

	ComPtr<ID3DBlob> vs = D3DUtil::CompileShader(path, nullptr, _desc.VS, "vs_5_1");
	ComPtr<ID3DBlob> ps = D3DUtil::CompileShader(path, nullptr, _desc.PS, "ps_5_1");

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
	psoDesc.InputLayout = { nullptr, 0 };
	psoDesc.pRootSignature = _rootSignature.Get();
	psoDesc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	psoDesc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
	psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
	psoDesc.DepthStencilState.DepthEnable = FALSE;
	psoDesc.DepthStencilState.StencilEnable = FALSE;
	psoDesc.DSVFormat = DXGI_FORMAT_UNKNOWN;
	psoDesc.SampleMask = UINT_MAX;
	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	psoDesc.NumRenderTargets = 1;
	psoDesc.RTVFormats[0] = _desc.OutputFormat;
	psoDesc.SampleDesc.Count = 1;

	ThrowIfFailed(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_pso)));
}

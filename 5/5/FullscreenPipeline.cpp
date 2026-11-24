#include "FullscreenPipeline.h"
#include "D3DUtil.h"
#include "ThrowIfFaild.h"

#include <cassert>

FullscreenPipeline::FullscreenPipeline(ID3D12Device* device)
{
	CD3DX12_DESCRIPTOR_RANGE ranges[MAX_INPUTS];
	CD3DX12_ROOT_PARAMETER params[MAX_INPUTS + 1];

	for (UINT i = 0; i < MAX_INPUTS; i++)
	{
		ranges[i].Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, i);
		params[i].InitAsDescriptorTable(1, &ranges[i], D3D12_SHADER_VISIBILITY_PIXEL);
	}
	params[MAX_INPUTS].InitAsConstants(MAX_CONSTANTS, 0, 0, D3D12_SHADER_VISIBILITY_PIXEL);

	CD3DX12_STATIC_SAMPLER_DESC samplers[2] =
	{
		CD3DX12_STATIC_SAMPLER_DESC(0, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP),
		CD3DX12_STATIC_SAMPLER_DESC(1, D3D12_FILTER_MIN_MAG_MIP_POINT,  D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP)
	};

	CD3DX12_ROOT_SIGNATURE_DESC desc(_countof(params), params, _countof(samplers), samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE);

	ComPtr<ID3DBlob> serialized, error;
	HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), error.GetAddressOf());
	if (error) { OutputDebugStringA((char*)error->GetBufferPointer()); }
	ThrowIfFailed(hr);

	ThrowIfFailed(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&_rootSignature)));
}

ComPtr<ID3D12PipelineState> FullscreenPipeline::CreatePSO(ID3D12Device* device, const std::string& shaderPath, const std::string& ps, DXGI_FORMAT format, bool additive) const
{
	std::wstring path(shaderPath.begin(), shaderPath.end());

	ComPtr<ID3DBlob> vsBlob = D3DUtil::CompileShader(path, nullptr, "VS", "vs_5_1");
	ComPtr<ID3DBlob> psBlob = D3DUtil::CompileShader(path, nullptr, ps, "ps_5_1");

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
	psoDesc.pRootSignature = _rootSignature.Get();
	psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
	psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
	psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
	psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);

	if (additive)
	{
		D3D12_RENDER_TARGET_BLEND_DESC& rt = psoDesc.BlendState.RenderTarget[0];
		rt.BlendEnable = TRUE;
		rt.SrcBlend = D3D12_BLEND_ONE;
		rt.DestBlend = D3D12_BLEND_ONE;
		rt.BlendOp = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_ZERO;
		rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	}

	psoDesc.DepthStencilState.DepthEnable = FALSE;
	psoDesc.DepthStencilState.StencilEnable = FALSE;
	psoDesc.SampleMask = UINT_MAX;
	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	psoDesc.NumRenderTargets = 1;
	psoDesc.RTVFormats[0] = format;
	psoDesc.SampleDesc.Count = 1;

	ComPtr<ID3D12PipelineState> pso;
	ThrowIfFailed(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pso)));
	return pso;
}

void FullscreenPipeline::Draw(ID3D12GraphicsCommandList* cmdList, ID3D12PipelineState* pso, std::initializer_list<DescriptorRange> inputs, const void* constants, UINT constantCount, D3D12_CPU_DESCRIPTOR_HANDLE rtv, UINT width, UINT height) const
{
	assert(inputs.size() >= 1 && inputs.size() <= MAX_INPUTS);
	assert(constantCount <= MAX_CONSTANTS);

	D3D12_VIEWPORT viewport = { 0.0f, 0.0f, (float)width, (float)height, 0.0f, 1.0f };
	D3D12_RECT scissor = { 0, 0, (LONG)width, (LONG)height };

	cmdList->RSSetViewports(1, &viewport);
	cmdList->RSSetScissorRects(1, &scissor);
	cmdList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);

	cmdList->SetPipelineState(pso);
	cmdList->SetGraphicsRootSignature(_rootSignature.Get());

	const DescriptorRange* first = inputs.begin();
	for (UINT i = 0; i < MAX_INPUTS; i++)
	{
		const DescriptorRange& srv = (i < inputs.size()) ? first[i] : first[0];
		cmdList->SetGraphicsRootDescriptorTable(i, srv.Gpu());
	}

	if (constantCount > 0) { cmdList->SetGraphicsRoot32BitConstants(MAX_INPUTS, constantCount, constants, 0); }

	cmdList->IASetVertexBuffers(0, 0, nullptr);
	cmdList->IASetIndexBuffer(nullptr);
	cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	cmdList->DrawInstanced(3, 1, 0, 0);
}

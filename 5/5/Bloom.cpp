#include "Bloom.h"
#include "ThrowIfFaild.h"
#include "PathManager.h"
#include "PostProcessPass.h"

#include <algorithm>

static constexpr DXGI_FORMAT BLOOM_FORMAT = HDR_FORMAT;

Bloom::Bloom(GraphicsDevice& device, const FullscreenPipeline& pipeline, Resolution display)
{
	_srv = device.Srv().Allocate(MAX_MIPS);
	_rtv = device.Rtv().Allocate(MAX_MIPS);

	CreateChain(device.Device(), display);

	const std::string shader = LOCAL_PATH + "Shaders/" + POST_PROCESS_FOLDER + "Bloom.hlsl";
	_psoDownsample = pipeline.CreatePSO(device.Device(), shader, "PSDownsample", BLOOM_FORMAT);
	_psoUpsample = pipeline.CreatePSO(device.Device(), shader, "PSUpsample", BLOOM_FORMAT, true);
}

void Bloom::OnResize(GraphicsDevice& device, Resolution display)
{
	device.Release().Push(std::move(_chain));
	_srv = device.ReallocateSrv(_srv);

	CreateChain(device.Device(), display);
}

void Bloom::Execute(ID3D12GraphicsCommandList* cmdList, const FullscreenPipeline& pipeline, DescriptorRange input, const BloomSettings& settings)
{
	auto transition = [&](UINT mip, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
		{
			auto b = CD3DX12_RESOURCE_BARRIER::Transition(_chain.Get(), from, to, mip);
			cmdList->ResourceBarrier(1, &b);
		};

	const D3D12_RESOURCE_STATES SRV = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	const D3D12_RESOURCE_STATES RT = D3D12_RESOURCE_STATE_RENDER_TARGET;

	struct
	{
		float TexelX;
		float TexelY;
		float Radius;
		uint32_t KarisAverage;
	} constants = {};

	for (UINT mip = 0; mip < _mipCount; mip++)
	{
		Resolution src = (mip == 0) ? _display : _mipSize[mip - 1];
		constants = { 1.0f / src.Width, 1.0f / src.Height, settings.Radius, mip == 0 ? 1u : 0u };

		DescriptorRange in = (mip == 0) ? input : _srv.Sub(mip - 1);

		transition(mip, SRV, RT);
		pipeline.Draw(cmdList, _psoDownsample.Get(), { in }, &constants, 4, _rtv.Cpu(mip), _mipSize[mip].Width, _mipSize[mip].Height);
		transition(mip, RT, SRV);
	}

	for (UINT mip = _mipCount - 1; mip > 0; mip--)
	{
		Resolution src = _mipSize[mip];
		constants = { 1.0f / src.Width, 1.0f / src.Height, settings.Radius, 0u };

		transition(mip - 1, SRV, RT);
		pipeline.Draw(cmdList, _psoUpsample.Get(), { _srv.Sub(mip) }, &constants, 4, _rtv.Cpu(mip - 1), _mipSize[mip - 1].Width, _mipSize[mip - 1].Height);
		transition(mip - 1, RT, SRV);
	}
}

void Bloom::CreateChain(ID3D12Device* device, Resolution display)
{
	_display = display;
	_mipCount = 0;

	UINT w = (std::max)(display.Width / 2, 1u);
	UINT h = (std::max)(display.Height / 2, 1u);
	while (_mipCount < MAX_MIPS)
	{
		_mipSize[_mipCount++] = { w, h };
		if (w == 1 && h == 1) { break; }
		w = (std::max)(w / 2, 1u);
		h = (std::max)(h / 2, 1u);
	}

	D3D12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Tex2D(BLOOM_FORMAT, _mipSize[0].Width, _mipSize[0].Height, 1, (UINT16)_mipCount, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
	CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_DEFAULT);
	ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&_chain)));

	for (UINT mip = 0; mip < _mipCount; mip++)
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Format = BLOOM_FORMAT;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.Texture2D.MostDetailedMip = mip;
		srv.Texture2D.MipLevels = 1;
		device->CreateShaderResourceView(_chain.Get(), &srv, _srv.Cpu(mip));

		D3D12_RENDER_TARGET_VIEW_DESC rtv = {};
		rtv.Format = BLOOM_FORMAT;
		rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
		rtv.Texture2D.MipSlice = mip;
		device->CreateRenderTargetView(_chain.Get(), &rtv, _rtv.Cpu(mip));
	}
}

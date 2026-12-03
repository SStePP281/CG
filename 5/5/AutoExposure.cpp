#include "AutoExposure.h"
#include "ThrowIfFaild.h"
#include "PathManager.h"

static constexpr DXGI_FORMAT LUM_FORMAT = DXGI_FORMAT_R16_FLOAT;
static constexpr DXGI_FORMAT ADAPTED_FORMAT = DXGI_FORMAT_R32_FLOAT;

AutoExposure::AutoExposure(GraphicsDevice& device, const FullscreenPipeline& pipeline, float initialEV100)
{
	CreateResources(device);
	ClearAdapted(device.CommandList(), initialEV100);

	const std::string shader = LOCAL_PATH + "Shaders/" + POST_PROCESS_FOLDER + "AutoExposure.hlsl";
	ID3D12Device* d = device.Device();

	_psoLogLum = pipeline.CreatePSO(d, shader, "PSLogLuminance", LUM_FORMAT);
	_psoDownsample = pipeline.CreatePSO(d, shader, "PSDownsample", LUM_FORMAT);
	_psoAdapt = pipeline.CreatePSO(d, shader, "PSAdapt", ADAPTED_FORMAT);
}

void AutoExposure::Execute(ID3D12GraphicsCommandList* cmdList, const FullscreenPipeline& pipeline, DescriptorRange input, const ExposureSettings& settings, float deltaTime)
{
	auto transition = [&](ID3D12Resource* res, UINT sub, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
		{
			auto b = CD3DX12_RESOURCE_BARRIER::Transition(res, from, to, sub);
			cmdList->ResourceBarrier(1, &b);
		};

	const D3D12_RESOURCE_STATES SRV = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	const D3D12_RESOURCE_STATES RT = D3D12_RESOURCE_STATE_RENDER_TARGET;

	if (settings.Auto)
	{
		for (UINT mip = 0; mip < LUM_MIPS; mip++)
		{
			UINT size = LUM_SIZE >> mip;
			DescriptorRange src = (mip == 0) ? input : _lumSrv.Sub(mip - 1);
			ID3D12PipelineState* pso = (mip == 0) ? _psoLogLum.Get() : _psoDownsample.Get();

			transition(_lum.Get(), mip, SRV, RT);
			pipeline.Draw(cmdList, pso, { src }, nullptr, 0, _lumRtv.Cpu(mip), size, size);
			transition(_lum.Get(), mip, RT, SRV);
		}
	}

	UINT previous = _current;
	_current = 1 - _current;

	struct
	{
		float DeltaTime;
		float SpeedUp;
		float SpeedDown;
		float MinEV100;
		float MaxEV100;
		float ManualEV100;
		float Compensation;
		uint32_t Flags;
	} constants =
	{
		deltaTime, settings.SpeedUp, settings.SpeedDown, settings.MinEV100, settings.MaxEV100, settings.ManualEV100, settings.Compensation,
		(settings.Auto ? 1u : 0u) | (_reset ? 2u : 0u)
	};

	transition(_adapted[_current].Get(), 0, SRV, RT);
	pipeline.Draw(cmdList, _psoAdapt.Get(), { _lumSrv.Sub(LUM_MIPS - 1), _adaptedSrv.Sub(previous) }, &constants, sizeof(constants) / 4, _adaptedRtv.Cpu(_current), 1, 1);
	transition(_adapted[_current].Get(), 0, RT, SRV);

	_reset = false;
}

void AutoExposure::ClearAdapted(ID3D12GraphicsCommandList* cmdList, float ev100)
{
	const float clear[4] = { ev100, ev100, ev100, ev100 };

	for (UINT i = 0; i < 2; i++)
	{
		auto toRT = CD3DX12_RESOURCE_BARRIER::Transition(_adapted[i].Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
		cmdList->ResourceBarrier(1, &toRT);

		cmdList->ClearRenderTargetView(_adaptedRtv.Cpu(i), clear, 0, nullptr);

		auto toSRV = CD3DX12_RESOURCE_BARRIER::Transition(_adapted[i].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		cmdList->ResourceBarrier(1, &toSRV);
	}
}

void AutoExposure::CreateResources(GraphicsDevice& device)
{
	ID3D12Device* d = device.Device();
	CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_DEFAULT);

	_lumSrv = device.Srv().Allocate(LUM_MIPS);
	_lumRtv = device.Rtv().Allocate(LUM_MIPS);

	D3D12_RESOURCE_DESC lumDesc = CD3DX12_RESOURCE_DESC::Tex2D(LUM_FORMAT, LUM_SIZE, LUM_SIZE, 1, LUM_MIPS, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
	ThrowIfFailed(d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &lumDesc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&_lum)));

	for (UINT mip = 0; mip < LUM_MIPS; mip++)
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Format = LUM_FORMAT;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.Texture2D.MostDetailedMip = mip;
		srv.Texture2D.MipLevels = 1;
		d->CreateShaderResourceView(_lum.Get(), &srv, _lumSrv.Cpu(mip));

		D3D12_RENDER_TARGET_VIEW_DESC rtv = {};
		rtv.Format = LUM_FORMAT;
		rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
		rtv.Texture2D.MipSlice = mip;
		d->CreateRenderTargetView(_lum.Get(), &rtv, _lumRtv.Cpu(mip));
	}

	_adaptedSrv = device.Srv().Allocate(2);
	_adaptedRtv = device.Rtv().Allocate(2);

	D3D12_RESOURCE_DESC adaptedDesc = CD3DX12_RESOURCE_DESC::Tex2D(ADAPTED_FORMAT, 1, 1, 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
	for (UINT i = 0; i < 2; i++)
	{
		ThrowIfFailed(d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &adaptedDesc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&_adapted[i])));
		d->CreateShaderResourceView(_adapted[i].Get(), nullptr, _adaptedSrv.Cpu(i));
		d->CreateRenderTargetView(_adapted[i].Get(), nullptr, _adaptedRtv.Cpu(i));
	}
}

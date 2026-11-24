#include "PostProcessRenderer.h"
#include "ThrowIfFaild.h"
#include "PathManager.h"

#include <algorithm>
#include <string>

PostProcessRenderer::PostProcessRenderer(GraphicsDevice& device, Resolution render, Resolution display) : _display(display)
{
	ID3D12Device* d = device.Device();

	_sceneColorSrv = device.Srv().Allocate(1);
	_sceneColorRtv = device.Rtv().Allocate(1);
	CreateTarget(d, render, _sceneColor, _sceneColorSrv, _sceneColorRtv);

	_compositeSrv = device.Srv().Allocate(1);
	_compositeRtv = device.Rtv().Allocate(1);
	CreateTarget(d, display, _composite, _compositeSrv, _compositeRtv);

	_pipeline = std::make_unique<FullscreenPipeline>(d);
	_autoExposure = std::make_unique<AutoExposure>(device, *_pipeline, ExposureSettings{}.ManualEV100);
	_bloom = std::make_unique<Bloom>(device, *_pipeline, display);
	_psoComposite = _pipeline->CreatePSO(d, LOCAL_PATH + "Shaders/" + POST_PROCESS_FOLDER + "Bloom.hlsl", "PSComposite", HDR_FORMAT);

	_toneMapPass = CreatePass(device, _toneMap);
}

void PostProcessRenderer::Update(const RenderSettings& settings, float deltaTime)
{
	if (settings.Exposure.Auto != _exposureSettings.Auto) { _autoExposure->Reset(); }

	_exposureSettings = settings.Exposure;
	_bloomSettings = settings.Bloom;
	_deltaTime = deltaTime;

	_toneMap.SetSettings(settings.ToneMap, settings.ColorGrading, settings.Lens);
}

DescriptorRange PostProcessRenderer::ExecuteHdrStage(ID3D12GraphicsCommandList* cmdList, DescriptorRange input)
{
	_autoExposure->Execute(cmdList, *_pipeline, input, _exposureSettings, _deltaTime);

	const bool bloom = _bloomSettings.Enabled && _bloomSettings.Intensity > 0.0f;
	if (!bloom) { return input; }

	_bloom->Execute(cmdList, *_pipeline, input, _bloomSettings);

	struct
	{
		float TexelX;
		float TexelY;
		float Radius;
		uint32_t KarisAverage;
		float Intensity;
		float _pad[3];
	} constants = { 0.0f, 0.0f, 0.0f, 0u, _bloomSettings.Intensity, { 0.0f, 0.0f, 0.0f } };

	auto toRT = CD3DX12_RESOURCE_BARRIER::Transition(_composite.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
	cmdList->ResourceBarrier(1, &toRT);

	_pipeline->Draw(cmdList, _psoComposite.Get(), { input, _bloom->Srv() }, &constants, sizeof(constants) / 4, _compositeRtv.Cpu(), _display.Width, _display.Height);

	auto toSRV = CD3DX12_RESOURCE_BARRIER::Transition(_composite.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	cmdList->ResourceBarrier(1, &toSRV);

	return _compositeSrv;
}

void PostProcessRenderer::SetEffects(GraphicsDevice& device, const std::vector<std::unique_ptr<PostProcessEffect>>& effects, uint64_t effectsVersion)
{
	if (!_effects.empty())
	{
		device.Flush();
		for (EffectPass& e : _effects) { e.Pass->Release(device); }
	}

	_effects.clear();

	for (const auto& effect : effects)
	{
		if (!effect) { continue; }

		try
		{
			_effects.push_back({ effect.get(), CreatePass(device, *effect) });
		}
		catch (...)
		{
			std::string msg = "[PostProcess] Failed to build effect '" + effect->Name + "' (" + effect->ShaderPath() + ")\n";
			OutputDebugStringA(msg.c_str());
		}
	}

	_builtVersion = effectsVersion;
}

void PostProcessRenderer::Execute(ID3D12GraphicsCommandList* cmdList, DescriptorRange input, DescriptorRange sceneTextures, DescriptorRange backBufferRtv, UINT frameIndex)
{
	auto collect = [&](PostProcessSlot slot)
		{
			size_t first = _frameOrder.size();
			for (const EffectPass& e : _effects)
			{
				if (e.Effect->Enabled && e.Effect->Slot() == slot) { _frameOrder.push_back({ e.Effect, e.Pass.get() }); }
			}
			std::stable_sort(_frameOrder.begin() + first, _frameOrder.end(), [](const Step& a, const Step& b) { return a.Effect->Priority < b.Effect->Priority; });
			return _frameOrder.size() - first;
		};

	_frameOrder.clear();

	size_t beforeCount = collect(PostProcessSlot::BeforeTonemapping);

	size_t replacingStart = _frameOrder.size();
	size_t replacing = collect(PostProcessSlot::ReplacingTonemapper);
	if (replacing == 0)
	{
		_frameOrder.push_back({ &_toneMap, _toneMapPass.get() });
	}
	else if (replacing > 1)
	{
		_frameOrder.erase(_frameOrder.begin() + replacingStart + 1, _frameOrder.begin() + replacingStart + replacing);
	}

	collect(PostProcessSlot::AfterTonemapping);

	D3D12_VIEWPORT viewport = { 0.0f, 0.0f, (float)_display.Width, (float)_display.Height, 0.0f, 1.0f };
	D3D12_RECT scissor = { 0, 0, (LONG)_display.Width, (LONG)_display.Height };

	DescriptorRange in = input;

	for (size_t i = 0; i < _frameOrder.size(); i++)
	{
		const Step& step = _frameOrder[i];
		PostProcessPass* pass = step.Pass;

		if (i == beforeCount)
		{
			in = ExecuteHdrStage(cmdList, in);
			cmdList->RSSetViewports(1, &viewport);
			cmdList->RSSetScissorRects(1, &scissor);
		}

		step.Effect->WriteParams(pass->Params(frameIndex));

		bool isLast = (i + 1 == _frameOrder.size());

		if (isLast)
		{
			pass->Execute(cmdList, in, sceneTextures, backBufferRtv.Cpu(), frameIndex);
			continue;
		}

		auto toRT = CD3DX12_RESOURCE_BARRIER::Transition(pass->Output(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
		cmdList->ResourceBarrier(1, &toRT);

		pass->Execute(cmdList, in, sceneTextures, pass->OutputRtv().Cpu(), frameIndex);

		auto toSRV = CD3DX12_RESOURCE_BARRIER::Transition(pass->Output(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		cmdList->ResourceBarrier(1, &toSRV);

		in = pass->OutputSrv();
	}
}

void PostProcessRenderer::OnResize(GraphicsDevice& device, Resolution render, Resolution display)
{
	_display = display;

	device.Release().Push(std::move(_sceneColor));
	_sceneColorSrv = device.ReallocateSrv(_sceneColorSrv);
	CreateTarget(device.Device(), render, _sceneColor, _sceneColorSrv, _sceneColorRtv);

	device.Release().Push(std::move(_composite));
	_compositeSrv = device.ReallocateSrv(_compositeSrv);
	CreateTarget(device.Device(), display, _composite, _compositeSrv, _compositeRtv);

	_bloom->OnResize(device, display);
	_autoExposure->Reset();

	_toneMapPass->OnResize(device, display);
	for (EffectPass& e : _effects) { e.Pass->OnResize(device, display); }
}

std::unique_ptr<PostProcessPass> PostProcessRenderer::CreatePass(GraphicsDevice& device, const PostProcessEffect& effect) const
{
	PostProcessPassDesc desc = {};
	desc.ShaderPath = effect.ShaderPath();
	desc.ParamsSize = effect.ParamsSize();
	desc.OutputFormat = OutputFormatFor(device, effect.Slot());
	desc.Res = _display;

	return std::make_unique<PostProcessPass>(device, desc);
}

DXGI_FORMAT PostProcessRenderer::OutputFormatFor(GraphicsDevice& device, PostProcessSlot slot)
{
	return (slot == PostProcessSlot::BeforeTonemapping) ? HDR_FORMAT : device.BackBufferFormat();
}

void PostProcessRenderer::CreateTarget(ID3D12Device* device, Resolution res, ComPtr<ID3D12Resource>& resource, DescriptorRange srv, DescriptorRange rtv)
{
	D3D12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Tex2D(HDR_FORMAT, res.Width, res.Height, 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);

	D3D12_CLEAR_VALUE clear = {};
	clear.Format = HDR_FORMAT;
	clear.Color[3] = 1.0f;

	CD3DX12_HEAP_PROPERTIES heapProps(D3D12_HEAP_TYPE_DEFAULT);
	ThrowIfFailed(device->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(&resource)));

	D3D12_RENDER_TARGET_VIEW_DESC rtvDesc = {};
	rtvDesc.Format = HDR_FORMAT;
	rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	device->CreateRenderTargetView(resource.Get(), &rtvDesc, rtv.Cpu());

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Format = HDR_FORMAT;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Texture2D.MipLevels = 1;
	device->CreateShaderResourceView(resource.Get(), &srvDesc, srv.Cpu());
}

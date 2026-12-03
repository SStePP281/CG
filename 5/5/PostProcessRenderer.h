#ifndef POST_PROCESS_RENDERER_HPP
#define POST_PROCESS_RENDERER_HPP

#include <memory>
#include <vector>

#include "GraphicsDevice.h"
#include "RenderSettings.h"
#include "PostProcessPass.h"
#include "PostProcessEffect.h"
#include "ToneMapEffect.h"
#include "FullscreenPipeline.h"
#include "AutoExposure.h"
#include "Bloom.h"

class PostProcessRenderer
{
public:
	PostProcessRenderer(GraphicsDevice& device, Resolution render, Resolution display);

	PostProcessRenderer(const PostProcessRenderer&) = delete;
	PostProcessRenderer& operator=(const PostProcessRenderer&) = delete;

	ID3D12Resource* SceneColor() const { return _sceneColor.Get(); }
	DescriptorRange SceneColorSrv() const { return _sceneColorSrv; }
	DescriptorRange SceneColorRtv() const { return _sceneColorRtv; }

	void Update(const RenderSettings& settings, float deltaTime);

	DescriptorRange ExposureSrv() const { return _autoExposure->ExposureSrv(); }

	bool NeedsRebuild(uint64_t effectsVersion) const { return effectsVersion != _builtVersion; }
	void SetEffects(GraphicsDevice& device, const std::vector<std::unique_ptr<PostProcessEffect>>& effects, uint64_t effectsVersion);

	void Execute(ID3D12GraphicsCommandList* cmdList, DescriptorRange input, DescriptorRange sceneTextures, DescriptorRange backBufferRtv, UINT frameIndex);

	void OnResize(GraphicsDevice& device, Resolution render, Resolution display);

private:
	struct EffectPass
	{
		const PostProcessEffect* Effect = nullptr;
		std::unique_ptr<PostProcessPass> Pass;
	};

	std::unique_ptr<PostProcessPass> CreatePass(GraphicsDevice& device, const PostProcessEffect& effect) const;
	static DXGI_FORMAT OutputFormatFor(GraphicsDevice& device, PostProcessSlot slot);

	DescriptorRange ExecuteHdrStage(ID3D12GraphicsCommandList* cmdList, DescriptorRange input);

	static void CreateTarget(ID3D12Device* device, Resolution res, ComPtr<ID3D12Resource>& resource, DescriptorRange srv, DescriptorRange rtv);

private:
	Resolution _display;

	ComPtr<ID3D12Resource> _sceneColor;
	DescriptorRange _sceneColorSrv;
	DescriptorRange _sceneColorRtv;

	std::unique_ptr<FullscreenPipeline> _pipeline;
	std::unique_ptr<AutoExposure> _autoExposure;
	std::unique_ptr<Bloom> _bloom;

	ComPtr<ID3D12Resource> _composite;
	DescriptorRange _compositeSrv;
	DescriptorRange _compositeRtv;
	ComPtr<ID3D12PipelineState> _psoComposite;

	ExposureSettings _exposureSettings;
	BloomSettings _bloomSettings;
	float _deltaTime = 0.0f;

	ToneMapEffect _toneMap;
	std::unique_ptr<PostProcessPass> _toneMapPass;

	std::vector<EffectPass> _effects;
	uint64_t _builtVersion = UINT64_MAX;

	struct Step { const PostProcessEffect* Effect; PostProcessPass* Pass; };
	std::vector<Step> _frameOrder;
};

#endif // !POST_PROCESS_RENDERER_HPP

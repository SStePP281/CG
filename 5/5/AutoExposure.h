#ifndef AUTO_EXPOSURE_HPP
#define AUTO_EXPOSURE_HPP

#include "GraphicsDevice.h"
#include "RenderSettings.h"
#include "FullscreenPipeline.h"

class AutoExposure
{
public:
	AutoExposure(GraphicsDevice& device, const FullscreenPipeline& pipeline, float initialEV100);

	void Execute(ID3D12GraphicsCommandList* cmdList, const FullscreenPipeline& pipeline, DescriptorRange input, const ExposureSettings& settings, float deltaTime);
	void Reset() { _reset = true; }

	DescriptorRange ExposureSrv() const { return _adaptedSrv.Sub(_current); }

private:
	static constexpr UINT LUM_SIZE = 256;
	static constexpr UINT LUM_MIPS = 9;

	void CreateResources(GraphicsDevice& device);
	void ClearAdapted(ID3D12GraphicsCommandList* cmdList, float ev100);

private:
	ComPtr<ID3D12Resource> _lum;
	DescriptorRange _lumSrv;
	DescriptorRange _lumRtv;

	ComPtr<ID3D12Resource> _adapted[2];
	DescriptorRange _adaptedSrv;
	DescriptorRange _adaptedRtv;

	ComPtr<ID3D12PipelineState> _psoLogLum;
	ComPtr<ID3D12PipelineState> _psoDownsample;
	ComPtr<ID3D12PipelineState> _psoAdapt;

	UINT _current = 0;
	bool _reset = true;
};

#endif // !AUTO_EXPOSURE_HPP

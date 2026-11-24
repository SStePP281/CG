#ifndef BLOOM_HPP
#define BLOOM_HPP

#include "GraphicsDevice.h"
#include "RenderSettings.h"
#include "FullscreenPipeline.h"

class Bloom
{
public:
	Bloom(GraphicsDevice& device, const FullscreenPipeline& pipeline, Resolution display);

	void OnResize(GraphicsDevice& device, Resolution display);

	void Execute(ID3D12GraphicsCommandList* cmdList, const FullscreenPipeline& pipeline, DescriptorRange input, const BloomSettings& settings);

	DescriptorRange Srv() const { return _srv.Sub(0); }

private:
	static constexpr UINT MAX_MIPS = 6;

	void CreateChain(ID3D12Device* device, Resolution display);

private:
	Resolution _display;
	Resolution _mipSize[MAX_MIPS];
	UINT _mipCount = 0;

	ComPtr<ID3D12Resource> _chain;
	DescriptorRange _srv;
	DescriptorRange _rtv;

	ComPtr<ID3D12PipelineState> _psoDownsample;
	ComPtr<ID3D12PipelineState> _psoUpsample;
};

#endif // !BLOOM_HPP

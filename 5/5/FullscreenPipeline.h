#ifndef FULLSCREEN_PIPELINE_HPP
#define FULLSCREEN_PIPELINE_HPP

#include <d3d12.h>
#include <d3dx12.h>
#include <wrl/client.h>
#include <string>
#include <initializer_list>

#include "DescriptorHeapAllocator.h"

using Microsoft::WRL::ComPtr;

class FullscreenPipeline
{
public:
	static constexpr UINT MAX_INPUTS = 3;
	static constexpr UINT MAX_CONSTANTS = 16;

	explicit FullscreenPipeline(ID3D12Device* device);

	ComPtr<ID3D12PipelineState> CreatePSO(ID3D12Device* device, const std::string& shaderPath, const std::string& ps, DXGI_FORMAT format, bool additive = false) const;

	void Draw(ID3D12GraphicsCommandList* cmdList, ID3D12PipelineState* pso, std::initializer_list<DescriptorRange> inputs, const void* constants, UINT constantCount, D3D12_CPU_DESCRIPTOR_HANDLE rtv, UINT width, UINT height) const;

private:
	ComPtr<ID3D12RootSignature> _rootSignature;
};

#endif // !FULLSCREEN_PIPELINE_HPP

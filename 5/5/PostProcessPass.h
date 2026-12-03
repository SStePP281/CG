#ifndef POST_PROCESS_PASS_HPP
#define POST_PROCESS_PASS_HPP

#include <d3d12.h>
#include <d3dx12.h>
#include <wrl/client.h>
#include <string>

#include "GraphicsDevice.h"
#include "RenderSettings.h"

using Microsoft::WRL::ComPtr;

constexpr DXGI_FORMAT HDR_FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT;

struct PostProcessPassDesc
{
	std::string ShaderPath;
	std::string VS = "VS";
	std::string PS = "PS";

	UINT ParamsSize = 0;

	DXGI_FORMAT OutputFormat = HDR_FORMAT;
	Resolution Res;
};

class PostProcessPass
{
public:
	PostProcessPass(GraphicsDevice& device, const PostProcessPassDesc& desc);
	~PostProcessPass();

	PostProcessPass(const PostProcessPass&) = delete;
	PostProcessPass& operator=(const PostProcessPass&) = delete;

	void OnResize(GraphicsDevice& device, Resolution res);

	void Release(GraphicsDevice& device);

	void* Params(UINT frameIndex) const { return _paramsMapped + (size_t)frameIndex * _paramsStride; }

	void Execute(ID3D12GraphicsCommandList* cmdList, DescriptorRange input, DescriptorRange sceneTextures, D3D12_CPU_DESCRIPTOR_HANDLE rtv, UINT frameIndex);

	const PostProcessPassDesc& Desc() const { return _desc; }

	ID3D12Resource* Output() const { return _output.Get(); }
	DescriptorRange OutputSrv() const { return _outputSrv; }
	DescriptorRange OutputRtv() const { return _outputRtv; }

private:
	void CreateOutput(ID3D12Device* device);
	void CreateViews(ID3D12Device* device);
	void CreateParamsBuffer(ID3D12Device* device);
	void BuildRootSignature(ID3D12Device* device);
	void BuildPSO(ID3D12Device* device);

private:
	PostProcessPassDesc _desc;

	ComPtr<ID3D12Resource> _output;
	DescriptorRange _outputSrv;
	DescriptorRange _outputRtv;

	ComPtr<ID3D12Resource> _params;
	uint8_t* _paramsMapped = nullptr;
	UINT _paramsStride = 0;

	ComPtr<ID3D12RootSignature> _rootSignature;
	ComPtr<ID3D12PipelineState> _pso;
};

#endif // !POST_PROCESS_PASS_HPP

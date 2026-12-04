#ifndef BUFFER_VISUALIZER_HPP
#define BUFFER_VISUALIZER_HPP

#include <d3d12.h>
#include <wrl/client.h>

#include "GraphicsDevice.h"
#include "Renderer.h"
#include "RenderView.h"

class BufferVisualizer
{
public:
	explicit BufferVisualizer(GraphicsDevice& device);

	void DrawLabels(DebugBuffer buffer);

	void Draw(Renderer& renderer, DebugBuffer buffer);

private:
	void BuildPipeline();

	static D3D12_VIEWPORT TileViewport(UINT k, UINT count, Resolution screen);

	template<class F> static void ForEachTile(DebugBuffer buffer, F&& f);

	GraphicsDevice* _device;

	Microsoft::WRL::ComPtr<ID3D12RootSignature> _rootSignature;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> _pso;
};

#endif // !BUFFER_VISUALIZER_HPP

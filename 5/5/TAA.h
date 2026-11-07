#ifndef TAA_HPP
#define TAA_HPP

#include <vector>

#include <Windows.h>
#include <wrl/client.h>

#include <d3d12.h>
#include <d3dx12.h>
#include <DirectXMath.h>

using namespace Microsoft::WRL;
using namespace DirectX;

struct TAATexture
{
    ComPtr<ID3D12Resource> Resource = nullptr;

    D3D12_CPU_DESCRIPTOR_HANDLE RTV = {};
    D3D12_CPU_DESCRIPTOR_HANDLE SRV = {};
};

class TAA
{
public:
    static constexpr DXGI_FORMAT VELOCITY_FORMAT = DXGI_FORMAT_R16G16_FLOAT;
    static constexpr DXGI_FORMAT HISTORY_FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT;

    static constexpr UINT JITTER_PHASES = 8;

    static constexpr UINT VELOCITY_COUNT = 2;
    static constexpr UINT HISTORY_COUNT = 2;

    static constexpr UINT SLOT_COUNT = VELOCITY_COUNT + HISTORY_COUNT;

    TAA(ID3D12Device* device, CD3DX12_CPU_DESCRIPTOR_HANDLE srvHandle, UINT srvDescriptorSize, int width, int height);

    void OnResize(ID3D12Device* device, int width, int height);

    void TransitVelocityToWrite(ID3D12GraphicsCommandList* cmdList);
    void TransitVelocityToRead(ID3D12GraphicsCommandList* cmdList);
    void ClearVelocity(ID3D12GraphicsCommandList* cmdList);

    void TransitHistoryToWrite(ID3D12GraphicsCommandList* cmdList);
    void TransitHistoryToRead(ID3D12GraphicsCommandList* cmdList);

    UINT CurrVelocityIndex() const { return _cur; }
    UINT PrevVelocityIndex() const { return _cur ^ 1; }

    UINT HistoryIndex(UINT framesAgo) const { return VELOCITY_COUNT + (_head + HISTORY_COUNT - framesAgo % HISTORY_COUNT) % HISTORY_COUNT; }

    bool IsHistoryValid(UINT framesAgo = 1) const { return framesAgo >= 1 && framesAgo < HISTORY_COUNT && framesAgo <= _resolvedFrames; }

    void GenerateJitter();
    XMFLOAT2 Jitter() const { return _jitter; }
    XMFLOAT4X4 GetJitteredProj(const XMFLOAT4X4& notJitteredProj) const;

    void Swap();

    std::vector<TAATexture> Textures;

    ComPtr<ID3D12DescriptorHeap> RTVHeap;

private:
    void CreateTextures(ID3D12Device* device);
    void CreateRTVandSRV(ID3D12Device* device);

    static float Halton(UINT index, UINT base);

    CD3DX12_CPU_DESCRIPTOR_HANDLE _srvHandle;
    UINT _srvDescriptorSize = 0;

    UINT _width = 0;
    UINT _height = 0;

    UINT _cur = 0;
    UINT _head = 0;
    UINT _resolvedFrames = 0;

    UINT _samplerIndex = 0;
    XMFLOAT2 _jitter = { 0.0f, 0.0f };
};

#endif // !TAA_HPP

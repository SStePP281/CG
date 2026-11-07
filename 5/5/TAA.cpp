#include "TAA.h"
#include "ThrowIfFaild.h"

TAA::TAA(ID3D12Device* device, CD3DX12_CPU_DESCRIPTOR_HANDLE srvHandle, UINT srvDescriptorSize, int width, int height)
    : _srvHandle(srvHandle), _srvDescriptorSize(srvDescriptorSize), _width(width), _height(height)
{
    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc = {};
    rtvDesc.NumDescriptors = SLOT_COUNT;
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    ThrowIfFailed(device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&RTVHeap)));

    Textures.resize(SLOT_COUNT);

    CreateTextures(device);
    CreateRTVandSRV(device);
}

void TAA::CreateTextures(ID3D12Device* device)
{
    CD3DX12_HEAP_PROPERTIES heapProp(D3D12_HEAP_TYPE_DEFAULT);

    D3D12_CLEAR_VALUE clearValue = {};

    for (UINT i = 0; i < SLOT_COUNT; ++i)
    {
        DXGI_FORMAT format = (i < VELOCITY_COUNT) ? VELOCITY_FORMAT : HISTORY_FORMAT;

        D3D12_RESOURCE_DESC resDesc = CD3DX12_RESOURCE_DESC::Tex2D(format, _width, _height, 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);

        clearValue.Format = format;

        ThrowIfFailed(device->CreateCommittedResource(
            &heapProp,
            D3D12_HEAP_FLAG_NONE,
            &resDesc,
            D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,
            &clearValue,
            IID_PPV_ARGS(&Textures[i].Resource)));
    }
}

void TAA::CreateRTVandSRV(ID3D12Device* device)
{
    D3D12_RENDER_TARGET_VIEW_DESC rtvDesc = {};
    rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    rtvDesc.Texture2D.MipSlice = 0;
    rtvDesc.Texture2D.PlaneSlice = 0;

    UINT rtvSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    CD3DX12_CPU_DESCRIPTOR_HANDLE hRtv(RTVHeap->GetCPUDescriptorHandleForHeapStart());

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    CD3DX12_CPU_DESCRIPTOR_HANDLE hSrv = _srvHandle;

    for (UINT i = 0; i < SLOT_COUNT; ++i)
    {
        DXGI_FORMAT format = (i < VELOCITY_COUNT) ? VELOCITY_FORMAT : HISTORY_FORMAT;

        rtvDesc.Format = format;
        Textures[i].RTV = hRtv;
        device->CreateRenderTargetView(Textures[i].Resource.Get(), &rtvDesc, hRtv);
        hRtv.Offset(1, rtvSize);

        srvDesc.Format = format;
        Textures[i].SRV = hSrv;
        device->CreateShaderResourceView(Textures[i].Resource.Get(), &srvDesc, hSrv);
        hSrv.Offset(1, _srvDescriptorSize);
    }
}

void TAA::OnResize(ID3D12Device* device, int width, int height)
{
    _width = width;
    _height = height;

    for (auto& t : Textures) t.Resource.Reset();

    CreateTextures(device);
    CreateRTVandSRV(device);

    _cur = 0;
    _head = 0;
    _resolvedFrames = 0;
}

void TAA::TransitVelocityToWrite(ID3D12GraphicsCommandList* cmdList)
{
    CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(
        Textures[CurrVelocityIndex()].Resource.Get(),
        D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_RENDER_TARGET);

    cmdList->ResourceBarrier(1, &barrier);
}

void TAA::TransitVelocityToRead(ID3D12GraphicsCommandList* cmdList)
{
    CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(
        Textures[CurrVelocityIndex()].Resource.Get(),
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);

    cmdList->ResourceBarrier(1, &barrier);
}

void TAA::ClearVelocity(ID3D12GraphicsCommandList* cmdList)
{
    const float clearColor[] = { 0.0f, 0.0f, 0.0f, 0.0f };

    cmdList->ClearRenderTargetView(Textures[CurrVelocityIndex()].RTV, clearColor, 0, nullptr);
}

void TAA::TransitHistoryToWrite(ID3D12GraphicsCommandList* cmdList)
{
    CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(
        Textures[HistoryIndex(0)].Resource.Get(),
        D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_RENDER_TARGET);

    cmdList->ResourceBarrier(1, &barrier);
}

void TAA::TransitHistoryToRead(ID3D12GraphicsCommandList* cmdList)
{
    CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(
        Textures[HistoryIndex(0)].Resource.Get(),
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);

    cmdList->ResourceBarrier(1, &barrier);
}

float TAA::Halton(UINT index, UINT base)
{
    float result = 0.0f;
    float f = 1.0f;

    while (index > 0)
    {
        f /= (float)base;
        result += f * (float)(index % base);
        index /= base;
    }

    return result;
}

void TAA::GenerateJitter()
{
    _jitter = XMFLOAT2(Halton(_samplerIndex & 1023, 2), Halton(_samplerIndex & 1023, 3));

    _samplerIndex = (_samplerIndex + 1) % JITTER_PHASES;
}

XMFLOAT4X4 TAA::GetJitteredProj(const XMFLOAT4X4& notJitteredProj) const
{
    XMFLOAT4X4 proj = notJitteredProj;

    proj._31 += _jitter.x / (0.5f * (float)_width);
    proj._32 += _jitter.y / (0.5f * (float)_height);

    return proj;
}

void TAA::Swap()
{
    _cur ^= 1;
    _head = (_head + 1) % HISTORY_COUNT;

    if (_resolvedFrames < HISTORY_COUNT) { ++_resolvedFrames; }
}

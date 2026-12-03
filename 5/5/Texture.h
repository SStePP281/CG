#ifndef TEXTURE_HPP
#define TEXTURE_HPP

#include <string>

#include <wrl/client.h>

#include "SlotHandle.h"
#include "DescriptorHeapAllocator.h"

using Microsoft::WRL::ComPtr;

struct Texture;
using TextureHandle = SlotHandle<Texture>;

enum class TextureCompression
{
	Default,
	NormalMap,
	Grayscale,
	Masks,
	HDR
};

struct TextureSettings
{
	TextureCompression Compression = TextureCompression::Default;
	bool SRGB = true;
	bool GenerateMips = true;

	static TextureSettings Preset(TextureCompression compression)
	{
		TextureSettings s;
		s.Compression = compression;
		s.SRGB = (compression == TextureCompression::Default);
		s.GenerateMips = (compression != TextureCompression::HDR);
		return s;
	}
};

struct Texture
{
	std::string Name;
	std::wstring Filename;
	TextureSettings Settings;
	bool IsCube = false;

	ComPtr<ID3D12Resource> Resource = nullptr;
	DescriptorRange SrvRange = {};
};

#endif // !TEXTURE_HPP
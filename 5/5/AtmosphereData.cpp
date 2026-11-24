#include "AtmosphereData.h"
#include "TextureManager.h"
#include "PathManager.h"

AtmosphereData::AtmosphereData(GraphicsDevice& device, TextureManager& textures, const AtmosphereDesc& desc) : _desc(desc)
{
	_srv = device.Srv().Allocate(3);

	LoadTextures(textures);
}

void AtmosphereData::LoadTextures(TextureManager& textures)
{
	const std::wstring folder = L"HDRI/";
	const TextureSettings settings = TextureSettings::Preset(TextureCompression::HDR);

	auto load = [&](const std::wstring& file, TextureHandle& handle, UINT slot)
		{
			handle = textures.Load(PathManager::ToUtf8(folder + file), LOCAL_PATH_W + folder + file, settings);
			textures.WriteSrv(handle, _srv.Cpu(slot));
		};

	load(_desc.IrradianceFileName, _iblIrradiance, 0);
	load(_desc.SpecularFileName, _iblSpecular, 1);
	load(_desc.BrdfFileName, _iblBrdf, 2);
}

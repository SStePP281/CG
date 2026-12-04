#ifndef SHADER_TYPES_HPP
#define SHADER_TYPES_HPP

#include <windows.h>
#include <DirectXMath.h>
#include "MathHelper.h"

using XMFLOAT3 = DirectX::XMFLOAT3;

struct alignas(16) MaterialConstants
{
	DirectX::XMFLOAT4X4 MatTransform = MathHelper::Identity4x4();

	DirectX::XMFLOAT4 DiffuseAlbedo = { 1.0f, 1.0f, 1.0f, 1.0f };

	float Roughness = 0.5f;
	float Metallic = 0.0f;
	float NormalIntencity = 1.0f;
	float Pad0 = 0.0f;

	float MaxTessellationFactor = 1.0f;
	float MaxTessellationDistance = 0.0f;
	float Pad1[2] = { 0.0f, 0.0f };
};

struct alignas(16) LightConstants
{
	XMFLOAT3 Strength = { 0.5f, 0.5f, 0.5f };
	float FalloffStart = 1.0f;

	XMFLOAT3 Direction = { 0.0f, -1.0f, 0.0f };
	float FalloffEnd = 10.0f;

	XMFLOAT3 Position = { 0.0f, 0.0f, 0.0f };
	float SpotPower = 64.0f;

	int LightType = 0;
	float SourcesRadius = 0.0f;
	int Pad[2];
};

struct alignas(16) LightInfoConstants
{
	UINT LightCount = 0;
	UINT ShadowsEnabled = 1;
	UINT RtShadowEnabled = 0;
	UINT RtShadowLight = 0;
};

struct alignas(16) AtmosphereConstant
{
	XMFLOAT3 SunDir = {};
	float SunIntensity = 0.0f;

	XMFLOAT3 SunColor = {};
	float MieG = 0.0f;

	XMFLOAT3 BetaR = {};
	float BetaM = 0.0f;

	float HeightR = 0.0f;
	float HeightM = 0.0f;
	float MetersPerUnit = 0.0f;

	int AtmFlags = 0;
	float IBLIntensity = 1.0f;
	int Pad[2] = { 0,0 };

};

#endif // !SHADER_TYPES_HPP
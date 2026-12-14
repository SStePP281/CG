#ifndef CAMERA_HPP
#define CAMERA_HPP

#include <DirectXMath.h>
#include <DirectXCollision.h>

using DirectX::XMVECTOR;
using DirectX::XMMATRIX;

using DirectX::XMVectorAdd;
using DirectX::XMVectorSubtract;

class Camera
{
public:
    DirectX::XMFLOAT3 Position = { 0.0f, 0.0f, 0.0f };
    float Yaw = 0.0f;
    float Pitch = 0.0f;

    float FovY = 0.25f * DirectX::XM_PI;
    float NearZ = 1.0f;
    float FarZ = 1000.0f;

    XMVECTOR Forward() const;
    XMVECTOR Right() const;
    XMVECTOR Up() const;

    XMMATRIX View() const;
    XMMATRIX Proj(float aspect) const;

    DirectX::BoundingFrustum Frustum(float aspect) const;

    static void ExtractFrustumPlanes(DirectX::FXMMATRIX viewProj, DirectX::XMFLOAT4 out[6])
    {
        DirectX::XMFLOAT4X4 m;
        DirectX::XMStoreFloat4x4(&m, viewProj);

        auto col = [&](int j) { return DirectX::XMVectorSet(m.m[0][j], m.m[1][j], m.m[2][j], m.m[3][j]); };
        const XMVECTOR c0 = col(0), c1 = col(1), c2 = col(2), c3 = col(3);

        const XMVECTOR p[6] =
        {
            XMVectorAdd(c3, c0),
            XMVectorSubtract(c3, c0),

            XMVectorAdd(c3, c1),
            XMVectorSubtract(c3, c1),

            c2,
            XMVectorSubtract(c3, c2)
        };

        for (int i = 0; i < 6; i++) { DirectX::XMStoreFloat4(&out[i], DirectX::XMPlaneNormalize(p[i])); }
    }
};

#endif // !CAMERA_HPP
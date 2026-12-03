#ifndef BLAS_HPP
#define BLAS_HPP

#include <d3d12.h>
#include <wrl/client.h>

#include "SlotHandle.h"

using Microsoft::WRL::ComPtr;

struct Blas
{
	ComPtr<ID3D12Resource> Result;
};
using BlasHandle = SlotHandle<Blas>;

#endif // !BLAS_HPP

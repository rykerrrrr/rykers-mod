/* The method table places, taken from the SDK's own C declarations (never counted by hand). */
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <d3d12.h>
#include <stddef.h>
#define L(n) const int SL_##n = (int)(offsetof(ID3D12GraphicsCommandList7Vtbl, n) / sizeof(void*))
#define D(n) const int SD_##n = (int)(offsetof(ID3D12Device10Vtbl, n) / sizeof(void*))
#define Q(n) const int SQ_##n = (int)(offsetof(ID3D12CommandQueueVtbl, n) / sizeof(void*))
L(Release);L(Close);L(Reset);L(ClearState);L(DrawInstanced);L(DrawIndexedInstanced);L(DispatchMesh);L(ExecuteIndirect);
L(SetPipelineState);L(SetPipelineState1);L(SetDescriptorHeaps);L(SetGraphicsRootSignature);L(SetComputeRootSignature);
L(SetGraphicsRootDescriptorTable);L(SetComputeRootDescriptorTable);L(SetGraphicsRoot32BitConstant);L(SetComputeRoot32BitConstant);
L(SetGraphicsRoot32BitConstants);L(SetComputeRoot32BitConstants);L(SetGraphicsRootConstantBufferView);L(SetComputeRootConstantBufferView);
L(SetGraphicsRootShaderResourceView);L(SetComputeRootShaderResourceView);L(SetGraphicsRootUnorderedAccessView);L(SetComputeRootUnorderedAccessView);
L(IASetPrimitiveTopology);L(IASetIndexBuffer);L(IASetVertexBuffers);L(RSSetViewports);L(RSSetScissorRects);L(OMSetStencilRef);
L(OMSetRenderTargets);L(ResourceBarrier);L(Barrier);L(ClearRenderTargetView);L(ClearDepthStencilView);
L(Dispatch);L(CopyResource);L(CopyBufferRegion);L(CopyTextureRegion);
D(CreatePipelineState);D(CreateCommandQueue);D(CreateGraphicsPipelineState);D(CreateCommandList);D(CreateCommandList1);D(CreateRenderTargetView);D(CreateDepthStencilView);
Q(ExecuteCommandLists);
/* Only looked at on a Vodka that was not tested. The last three came with newer lists; the places of the older ones stay as they are. */
L(BeginRenderPass);L(ExecuteBundle);L(SetProtectedResourceSession);
#define N(n) const int SL_##n = (int)(offsetof(ID3D12GraphicsCommandList9Vtbl, n) / sizeof(void*))
N(OMSetFrontAndBackStencilRef);N(RSSetDepthBias);N(IASetIndexBufferStripCutValue);
const int LIST9_SLOTS = (int)(sizeof(ID3D12GraphicsCommandList9Vtbl) / sizeof(void*));
const int LIST_SLOTS = (int)(sizeof(ID3D12GraphicsCommandList7Vtbl) / sizeof(void*));
const int DEVICE_SLOTS = (int)(sizeof(ID3D12Device10Vtbl) / sizeof(void*));

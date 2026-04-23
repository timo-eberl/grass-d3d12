#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <stdio.h>
#include <math.h>

#include "vs_main.h"
#include "gs_main.h"
#include "ms_main.h"
#include "ps_main.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

#define NUM_BLADES 1000000

struct blade {
	float root[3];
	float tip[3];
};

struct mat4 {
	float m[16];
};

void mat4_identity(mat4& out) {
	for (int i = 0; i < 16; ++i) out.m[i] = 0.0f;
	out.m[0] = out.m[5] = out.m[10] = out.m[15] = 1.0f;
}

void mat4_mul(mat4& out, const mat4& a, const mat4& b) {
	for (int c = 0; c < 4; ++c) {
		for (int r = 0; r < 4; ++r) {
			out.m[c * 4 + r] = 
				a.m[0 * 4 + r] * b.m[c * 4 + 0] +
				a.m[1 * 4 + r] * b.m[c * 4 + 1] +
				a.m[2 * 4 + r] * b.m[c * 4 + 2] +
				a.m[3 * 4 + r] * b.m[c * 4 + 3];
		}
	}
}

void mat4_look_at(mat4& out, const float eye[3], const float center[3], const float up[3]) {
	float f[3] = { center[0] - eye[0], center[1] - eye[1], center[2] - eye[2] };
	float f_len = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
	f[0] /= f_len; f[1] /= f_len; f[2] /= f_len;

	float s[3] = {
		f[1] * up[2] - f[2] * up[1],
		f[2] * up[0] - f[0] * up[2],
		f[0] * up[1] - f[1] * up[0]
	};
	float s_len = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
	s[0] /= s_len; s[1] /= s_len; s[2] /= s_len;

	float u[3] = {
		s[1] * f[2] - s[2] * f[1],
		s[2] * f[0] - s[0] * f[2],
		s[0] * f[1] - s[1] * f[0]
	};

	mat4_identity(out);
	out.m[0] = s[0]; out.m[4] = s[1]; out.m[8] = s[2];
	out.m[1] = u[0]; out.m[5] = u[1]; out.m[9] = u[2];
	out.m[2] = -f[0]; out.m[6] = -f[1]; out.m[10] = -f[2];
	out.m[12] = -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]);
	out.m[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
	out.m[14] = f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2];
}

void mat4_perspective(mat4& out, float fov_y, float aspect, float z_near, float z_far) {
	mat4_identity(out);
	float tan_half_fov = tanf(fov_y / 2.0f);
	out.m[0] = 1.0f / (aspect * tan_half_fov);
	out.m[5] = 1.0f / (tan_half_fov);
	out.m[10] = z_far / (z_near - z_far);
	out.m[11] = -1.0f;
	out.m[14] = -(z_far * z_near) / (z_far - z_near);
	out.m[15] = 0.0f;
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM w_param, LPARAM l_param) {
	if (msg == WM_DESTROY) {
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProc(hwnd, msg, w_param, l_param);
}

int main() {
	WNDCLASSA wc = { 0 };
	wc.lpfnWndProc = window_proc;
	wc.hInstance = GetModuleHandle(NULL);
	wc.lpszClassName = "DX12BenchWindow";
	RegisterClassA(&wc);

	HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "DX12 Grass Benchmark", WS_OVERLAPPEDWINDOW, 
		CW_USEDEFAULT, CW_USEDEFAULT, 1920, 1080, NULL, NULL, wc.hInstance, NULL);
	ShowWindow(hwnd, SW_SHOW);

	ID3D12Device2* device;
	D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device));

	D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7 = {};
	device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &options7, sizeof(options7));
	if (options7.MeshShaderTier == D3D12_MESH_SHADER_TIER_NOT_SUPPORTED) {
		printf("Hardware does not support Mesh Shaders.\n");
		return -1;
	}

	ID3D12CommandQueue* cmd_queue;
	D3D12_COMMAND_QUEUE_DESC queue_desc = { D3D12_COMMAND_LIST_TYPE_DIRECT, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0 };
	device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&cmd_queue));

	IDXGIFactory4* factory;
	CreateDXGIFactory1(IID_PPV_ARGS(&factory));

	IDXGISwapChain3* swapchain;
	DXGI_SWAP_CHAIN_DESC1 sc_desc = {};
	sc_desc.Width = 1920; sc_desc.Height = 1080;
	sc_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sc_desc.SampleDesc.Count = 1;
	sc_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sc_desc.BufferCount = 2;
	sc_desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	factory->CreateSwapChainForHwnd(cmd_queue, hwnd, &sc_desc, NULL, NULL, (IDXGISwapChain1**)&swapchain);

	ID3D12DescriptorHeap* rtv_heap;
	D3D12_DESCRIPTOR_HEAP_DESC rtv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	device->CreateDescriptorHeap(&rtv_desc, IID_PPV_ARGS(&rtv_heap));
	UINT rtv_stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

	ID3D12Resource* render_targets[2];
	D3D12_CPU_DESCRIPTOR_HANDLE rtv_handles[2];
	for (int i = 0; i < 2; ++i) {
		swapchain->GetBuffer(i, IID_PPV_ARGS(&render_targets[i]));
		rtv_handles[i] = rtv_heap->GetCPUDescriptorHandleForHeapStart();
		rtv_handles[i].ptr += i * rtv_stride;
		device->CreateRenderTargetView(render_targets[i], NULL, rtv_handles[i]);
	}

	ID3D12DescriptorHeap* dsv_heap;
	D3D12_DESCRIPTOR_HEAP_DESC dsv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	device->CreateDescriptorHeap(&dsv_desc, IID_PPV_ARGS(&dsv_heap));

	ID3D12Resource* depth_buffer;
	D3D12_HEAP_PROPERTIES heap_props = { D3D12_HEAP_TYPE_DEFAULT };
	D3D12_RESOURCE_DESC res_desc = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 1920, 1080, 1, 1, 
		DXGI_FORMAT_D32_FLOAT, 1, 0, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL };
	D3D12_CLEAR_VALUE clear_val = { DXGI_FORMAT_D32_FLOAT, { 1.0f, 0 } };
	device->CreateCommittedResource(&heap_props, D3D12_HEAP_FLAG_NONE, &res_desc, D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear_val, IID_PPV_ARGS(&depth_buffer));
	
	D3D12_CPU_DESCRIPTOR_HANDLE dsv_handle = dsv_heap->GetCPUDescriptorHandleForHeapStart();
	device->CreateDepthStencilView(depth_buffer, NULL, dsv_handle);

	ID3D12QueryHeap* query_heap;
	D3D12_QUERY_HEAP_DESC qh_desc = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 4, 0, 0 };
	device->CreateQueryHeap(&qh_desc, IID_PPV_ARGS(&query_heap));

	ID3D12Resource* query_buffer;
	D3D12_HEAP_PROPERTIES readback_props = { D3D12_HEAP_TYPE_READBACK };
	D3D12_RESOURCE_DESC qb_desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, sizeof(UINT64) * 4, 1, 1, 1, DXGI_FORMAT_UNKNOWN, 1, 0, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE };
	device->CreateCommittedResource(&readback_props, D3D12_HEAP_FLAG_NONE, &qb_desc, D3D12_RESOURCE_STATE_COPY_DEST, NULL, IID_PPV_ARGS(&query_buffer));

	D3D12_ROOT_PARAMETER root_params[2] = {};
	root_params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	root_params[0].Constants.ShaderRegister = 0;
	root_params[0].Constants.Num32BitValues = 17;
	
	root_params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	root_params[1].Descriptor.ShaderRegister = 0;

	D3D12_ROOT_SIGNATURE_DESC rs_desc = { 2, root_params, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_NONE };
	ID3DBlob* rs_blob;
	D3D12SerializeRootSignature(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1, &rs_blob, NULL);
	
	ID3D12RootSignature* root_sig;
	device->CreateRootSignature(0, rs_blob->GetBufferPointer(), rs_blob->GetBufferSize(), IID_PPV_ARGS(&root_sig));

	D3D12_GRAPHICS_PIPELINE_STATE_DESC gs_pso_desc = {};
	gs_pso_desc.pRootSignature = root_sig;
	gs_pso_desc.VS = { g_vs_main, sizeof(g_vs_main) };
	gs_pso_desc.GS = { g_gs_main, sizeof(g_gs_main) };
	gs_pso_desc.PS = { g_ps_main, sizeof(g_ps_main) };
	gs_pso_desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	gs_pso_desc.SampleMask = UINT_MAX;
	gs_pso_desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	gs_pso_desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	gs_pso_desc.DepthStencilState.DepthEnable = TRUE;
	gs_pso_desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	gs_pso_desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
	gs_pso_desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
	gs_pso_desc.NumRenderTargets = 1;
	gs_pso_desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
	gs_pso_desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
	gs_pso_desc.SampleDesc.Count = 1;

	ID3D12PipelineState* gs_pso;
	device->CreateGraphicsPipelineState(&gs_pso_desc, IID_PPV_ARGS(&gs_pso));

	D3DX12_MESH_SHADER_PIPELINE_STATE_DESC ms_pso_desc = {};
	ms_pso_desc.pRootSignature = root_sig;
	ms_pso_desc.MS = { g_ms_main, sizeof(g_ms_main) };
	ms_pso_desc.PS = { g_ps_main, sizeof(g_ps_main) };
	ms_pso_desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	ms_pso_desc.SampleMask = UINT_MAX;
	ms_pso_desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	ms_pso_desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	ms_pso_desc.DepthStencilState.DepthEnable = TRUE;
	ms_pso_desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	ms_pso_desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
	ms_pso_desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	ms_pso_desc.NumRenderTargets = 1;
	ms_pso_desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
	ms_pso_desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
	ms_pso_desc.SampleDesc.Count = 1;

	// Mesh shader pipelines require use of the subobject stream builder api
	struct ms_stream {
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t0 = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE;
		ID3D12RootSignature* root;
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t1 = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS;
		D3D12_SHADER_BYTECODE ms;
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t2 = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS;
		D3D12_SHADER_BYTECODE ps;
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t3 = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND;
		D3D12_BLEND_DESC blend;
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t4 = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER;
		D3D12_RASTERIZER_DESC rast;
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t5 = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL;
		D3D12_DEPTH_STENCIL_DESC depth;
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t6 = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS;
		D3D12_RT_FORMAT_ARRAY rt_formats;
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t7 = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT;
		DXGI_FORMAT ds_format;
	} stream_desc = {
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE, root_sig,
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS, ms_pso_desc.MS,
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS, ms_pso_desc.PS,
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND, ms_pso_desc.BlendState,
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER, ms_pso_desc.RasterizerState,
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL, ms_pso_desc.DepthStencilState,
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS, { { DXGI_FORMAT_R8G8B8A8_UNORM }, 1 },
		D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT, DXGI_FORMAT_D32_FLOAT
	};

	D3D12_PIPELINE_STATE_STREAM_DESC stream_info = { sizeof(stream_desc), &stream_desc };
	ID3D12PipelineState* ms_pso;
	device->CreatePipelineState(&stream_info, IID_PPV_ARGS(&ms_pso));

	size_t grass_data_size = NUM_BLADES * sizeof(blade);
	blade* grass_sys_mem = (blade*)malloc(grass_data_size);
	for (int i = 0; i < NUM_BLADES; ++i) {
		float x = ((float)rand() / RAND_MAX) * 100.0f - 50.0f;
		float z = ((float)rand() / RAND_MAX) * 100.0f - 50.0f;
		float height = ((float)rand() / RAND_MAX) * 0.4f + 0.8f;
		float sway_x = ((float)rand() / RAND_MAX) * 0.6f - 0.3f;
		float sway_z = ((float)rand() / RAND_MAX) * 0.6f - 0.3f;
		grass_sys_mem[i].root[0] = x; grass_sys_mem[i].root[1] = 0.0f; grass_sys_mem[i].root[2] = z;
		grass_sys_mem[i].tip[0] = x + sway_x; grass_sys_mem[i].tip[1] = height; grass_sys_mem[i].tip[2] = z + sway_z;
	}

	D3D12_HEAP_PROPERTIES upload_props = { D3D12_HEAP_TYPE_UPLOAD };
	D3D12_RESOURCE_DESC buffer_desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, grass_data_size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, 1, 0, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE };
	
	ID3D12Resource* grass_buffer;
	device->CreateCommittedResource(&upload_props, D3D12_HEAP_FLAG_NONE, &buffer_desc, D3D12_RESOURCE_STATE_GENERIC_READ, NULL, IID_PPV_ARGS(&grass_buffer));
	
	void* mapped_data;
	grass_buffer->Map(0, NULL, &mapped_data);
	memcpy(mapped_data, grass_sys_mem, grass_data_size);
	grass_buffer->Unmap(0, NULL);
	free(grass_sys_mem);

	ID3D12CommandAllocator* cmd_alloc;
	device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&cmd_alloc));
	
	ID3D12GraphicsCommandList6* cmd_list;
	device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, cmd_alloc, NULL, IID_PPV_ARGS(&cmd_list));
	cmd_list->Close();

	ID3D12Fence* fence;
	device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
	UINT64 fence_val = 1;
	HANDLE fence_event = CreateEvent(NULL, FALSE, FALSE, NULL);

	UINT64 gpu_frequency;
	cmd_queue->GetTimestampFrequency(&gpu_frequency);

	double accum_gs_ms = 0.0;
	double accum_ms_ms = 0.0;
	int frame_count = 0;

	MSG msg = {};
	while (msg.message != WM_QUIT) {
		if (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		} else {
			cmd_alloc->Reset();
			cmd_list->Reset(cmd_alloc, NULL);

			UINT frame_idx = swapchain->GetCurrentBackBufferIndex();
			D3D12_RESOURCE_BARRIER barrier = { D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, D3D12_RESOURCE_BARRIER_FLAG_NONE };
			barrier.Transition.pResource = render_targets[frame_idx];
			barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
			barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
			barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
			cmd_list->ResourceBarrier(1, &barrier);

			cmd_list->OMSetRenderTargets(1, &rtv_handles[frame_idx], FALSE, &dsv_handle);
			
			float clear_color[] = { 0.5f, 0.7f, 0.9f, 1.0f };
			cmd_list->ClearRenderTargetView(rtv_handles[frame_idx], clear_color, 0, NULL);
			cmd_list->ClearDepthStencilView(dsv_handle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, NULL);

			D3D12_VIEWPORT vp = { 0.0f, 0.0f, 1920.0f, 1080.0f, 0.0f, 1.0f };
			D3D12_RECT scissor = { 0, 0, 1920, 1080 };
			cmd_list->RSSetViewports(1, &vp);
			cmd_list->RSSetScissorRects(1, &scissor);

			float eye[3] = { 0.0f, 15.0f, 60.0f };
			float center[3] = { 0.0f, 0.0f, 0.0f };
			float up[3] = { 0.0f, 1.0f, 0.0f };
			
			mat4 view, proj, vp_mat;
			mat4_look_at(view, eye, center, up);
			mat4_perspective(proj, 45.0f * (3.14159f / 180.0f), 1920.0f / 1080.0f, 0.1f, 200.0f);
			mat4_mul(vp_mat, proj, view);

			struct {
				mat4 vp;
				UINT total_blades;
			} cb_data;
			cb_data.vp = vp_mat;
			cb_data.total_blades = NUM_BLADES;

			cmd_list->SetGraphicsRootSignature(root_sig);
			cmd_list->SetGraphicsRoot32BitConstants(0, 17, &cb_data, 0);
			cmd_list->SetGraphicsRootShaderResourceView(1, grass_buffer->GetGPUVirtualAddress());

			// Evaluate Geometry Shader execution time
			cmd_list->SetPipelineState(gs_pso);
			cmd_list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_POINTLIST);
			cmd_list->EndQuery(query_heap, D3D12_QUERY_TYPE_TIMESTAMP, 0);
			cmd_list->DrawInstanced(NUM_BLADES, 1, 0, 0);
			cmd_list->EndQuery(query_heap, D3D12_QUERY_TYPE_TIMESTAMP, 1);

			// Clear depth to draw identically overlapping MS output for accurate present representation
			cmd_list->ClearDepthStencilView(dsv_handle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, NULL);

			// Evaluate Mesh Shader execution time
			cmd_list->SetPipelineState(ms_pso);
			cmd_list->EndQuery(query_heap, D3D12_QUERY_TYPE_TIMESTAMP, 2);
			UINT group_count = (NUM_BLADES + 15) / 16;
			cmd_list->DispatchMesh(group_count, 1, 1);
			cmd_list->EndQuery(query_heap, D3D12_QUERY_TYPE_TIMESTAMP, 3);

			cmd_list->ResolveQueryData(query_heap, D3D12_QUERY_TYPE_TIMESTAMP, 0, 4, query_buffer, 0);

			barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
			barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
			cmd_list->ResourceBarrier(1, &barrier);
			
			cmd_list->Close();
			ID3D12CommandList* lists[] = { cmd_list };
			cmd_queue->ExecuteCommandLists(1, lists);
			
			swapchain->Present(0, 0);

			const UINT64 cur_fence = fence_val;
			cmd_queue->Signal(fence, cur_fence);
			fence_val++;

			if (fence->GetCompletedValue() < cur_fence) {
				fence->SetEventOnCompletion(cur_fence, fence_event);
				WaitForSingleObject(fence_event, INFINITE);
			}

			// Retrieve the timestamp data for timing readback
			if (frame_count > 0) {
				UINT64* query_data;
				query_buffer->Map(0, NULL, (void**)&query_data);
				UINT64 gs_dt = query_data[1] - query_data[0];
				UINT64 ms_dt = query_data[3] - query_data[2];
				query_buffer->Unmap(0, NULL);

				accum_gs_ms += ((double)gs_dt / (double)gpu_frequency) * 1000.0;
				accum_ms_ms += ((double)ms_dt / (double)gpu_frequency) * 1000.0;

				if (frame_count % 60 == 0) {
					printf("Avg Draw Time (last 60 frames) -> GS: %.3f ms | MS: %.3f ms\n", 
						accum_gs_ms / 60.0, accum_ms_ms / 60.0);
					accum_gs_ms = 0.0;
					accum_ms_ms = 0.0;
				}
			}
			frame_count++;
		}
	}
	return 0;
}

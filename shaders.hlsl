struct blade {
	float3 root;
	float3 tip;
};

StructuredBuffer<blade> grass_data : register(t0);

cbuffer cb_pass : register(b0) {
	float4x4 vp_matrix;
	uint total_blades;
};

struct ps_input {
	float4 position : SV_Position;
	float t : TEXCOORD0;
};

float random(float2 st) {
	return frac(sin(dot(st.xy, float2(12.9898, 78.233))) * 43758.5453123);
}

bool is_visible(float3 root) {
	// A 70.71 x 70.71 box covers exactly 50% of the 100x100 generation area
	return abs(root.x) <= 35.35 && abs(root.z) <= 35.35;
}

// -------------------------------------------------------------------------------------------------
// Geometry Shader Pipeline
// -------------------------------------------------------------------------------------------------

struct vs_output {
	uint blade_id : BLADE_ID;
};

vs_output vs_main(uint vertex_id : SV_VertexID) {
	vs_output output;
	output.blade_id = vertex_id;
	return output;
}

[maxvertexcount(12)]
void gs_main(point vs_output input[1], inout TriangleStream<ps_input> tri_stream) {
	blade b = grass_data[input[0].blade_id];

    if (!is_visible(b.root)) {
		return;
	}

	float3 p0 = b.root;
	float3 p2 = b.tip;
	float3 p1 = float3(p0.x, (p0.y + p2.y) * 0.5, p0.z);

	float angle = random(p0.xz) * 6.2831853;
	float3 right = float3(cos(angle), 0.0, sin(angle));

	int segments = 5;
	for (int i = 0; i <= segments; ++i) {
		float t = float(i) / float(segments);
		float u = 1.0 - t;
		
		float3 pos = u * u * p0 + 2.0 * u * t * p1 + t * t * p2;
		float width = 0.05 * (1.0 - t);
		
		ps_input out_vert;
		out_vert.t = t;
		
		out_vert.position = mul(vp_matrix, float4(pos + right * width, 1.0));
		tri_stream.Append(out_vert);
		
		out_vert.position = mul(vp_matrix, float4(pos - right * width, 1.0));
		tri_stream.Append(out_vert);
	}
	tri_stream.RestartStrip();
}

// -------------------------------------------------------------------------------------------------
// Mesh Shader Pipeline
// -------------------------------------------------------------------------------------------------

struct shared_blade {
	float3 p0;
	float3 p1;
	float3 p2;
	float3 right;
};

// Atomic counter for how many blades survived culling in this group
groupshared uint s_visible_count;
// Compacted array of only the visible blades
groupshared shared_blade s_blades[16];

[NumThreads(128, 1, 1)]
[OutputTopology("triangle")]
void ms_main(
	uint gtid : SV_GroupThreadID,
	uint gid : SV_GroupID,
	out indices uint3 tris[160],
	out vertices ps_input verts[192]
) {
	// Initialize the shared counter
	if (gtid == 0) {
		s_visible_count = 0;
	}
	GroupMemoryBarrierWithGroupSync();

	uint blades_in_group = min(16, total_blades - gid * 16);

	// Phase 1: Up to 16 threads check visibility and compact the data
	if (gtid < blades_in_group) {
		uint global_blade_id = gid * 16 + gtid;
		blade b = grass_data[global_blade_id];
		
		if (is_visible(b.root)) {
			// Atomically claim a slot in the compacted array
			uint slot;
			InterlockedAdd(s_visible_count, 1, slot);
			
			s_blades[slot].p0 = b.root;
			s_blades[slot].p2 = b.tip;
			s_blades[slot].p1 = float3(b.root.x, (b.root.y + b.tip.y) * 0.5, b.root.z);
			
			float angle = random(b.root.xz) * 6.2831853;
			s_blades[slot].right = float3(cos(angle), 0.0, sin(angle));
		}
	}

	// Wait for all visibility checks and math to finish
	GroupMemoryBarrierWithGroupSync();

	uint visible_blades = s_visible_count;
	
	// THIS is the superpower of Mesh Shaders: 
	// We dynamically shrink the payload so the rasterizer does ZERO wasted work!
	SetMeshOutputCounts(visible_blades * 12, visible_blades * 10);

	// Phase 2: Vertex generation (only looping over the compacted, visible blades)
	uint vertex_count = visible_blades * 12;
	for (uint i = 0; i < 2; ++i) {
		uint vert_id = gtid + 128 * i;
		if (vert_id >= vertex_count) break;

		uint blade_idx = vert_id / 12;
		uint vert_local = vert_id % 12;
		uint segment = vert_local / 2;
		
		float t = float(segment) / 5.0;
		float u = 1.0 - t;

		float3 p0 = s_blades[blade_idx].p0;
		float3 p1 = s_blades[blade_idx].p1;
		float3 p2 = s_blades[blade_idx].p2;
		float3 right = s_blades[blade_idx].right;

		float3 pos = u * u * p0 + 2.0 * u * t * p1 + t * t * p2;
		float width = 0.05 * (1.0 - t);
		
		float sign = (vert_local % 2 == 0) ? 1.0 : -1.0;
		float3 final_pos = pos + right * (width * sign);

		ps_input out_vert;
		out_vert.t = t;
		out_vert.position = mul(vp_matrix, float4(final_pos, 1.0));
		verts[vert_id] = out_vert;
	}

	// Phase 3: Index generation (only looping over the compacted, visible blades)
	uint triangle_count = visible_blades * 10;
	for (uint j = 0; j < 2; ++j) {
		uint tri_id = gtid + 128 * j;
		if (tri_id >= triangle_count) break;

		uint blade_idx = tri_id / 10;
		uint tri_local = tri_id % 10;
		uint segment = tri_local / 2;
		uint base_v = blade_idx * 12 + segment * 2;

		if (tri_local % 2 == 0) {
			tris[tri_id] = uint3(base_v, base_v + 1, base_v + 2);
		} else {
			tris[tri_id] = uint3(base_v + 2, base_v + 1, base_v + 3);
		}
	}
}

// -------------------------------------------------------------------------------------------------
// Pixel Shader Shared
// -------------------------------------------------------------------------------------------------

float4 ps_main(ps_input input) : SV_Target {
	float3 root_color = float3(0.05, 0.2, 0.02);
	float3 tip_color = float3(0.3, 0.7, 0.1);
	return float4(lerp(root_color, tip_color, input.t), 1.0);
}

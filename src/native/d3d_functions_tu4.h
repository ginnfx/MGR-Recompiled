// TU4 (0.0.4.4) symbols for the XDK D3D entry points named in d3d_functions.h.
// Included from d3d_functions.h; same mapping method as mgr_game_addresses_tu4.h.
#pragma once

#define D3DDevice_DrawIndexedVertices sub_826D9BC0  // v4 826BCD40
#define D3DDevice_DrawVertices sub_826D97A8  // v4 826BC928
#define D3DDevice_SetRenderTarget sub_826D5D58  // v4 826B8ED8
#define D3DDevice_SetRenderTarget_Thunk sub_826D63C0  // v4 826B9540, neighbour anchor 24/24
#define D3DDevice_SetDepthStencilSurface sub_826D60E8  // v4 826B9268
#define D3DDevice_GetRenderTarget sub_826D56A0  // v4 826B8820
#define D3DDevice_Resolve sub_826D7F50  // v4 826BB0D0
#define D3D_ResolveBody sub_826D6DF8  // v4 826B9F78
#define D3DDevice_Clear sub_826D9218  // v4 826BC398
#define D3DDevice_SetViewport sub_826D5C28  // v4 826B8DA8
#define D3DDevice_SetScissorRect sub_826D53F8  // v4 826B8578
#define D3DDevice_SetVertexShader sub_826C9498  // v4 826AC618
#define D3DDevice_SetPixelShader sub_826C9290  // v4 826AC410
#define D3DDevice_CreatePixelShader sub_826C9A90  // v4 826ACC10
#define D3DDevice_CreateVertexShader sub_826C9C78  // v4 826ACDF8
#define D3DDevice_SetVertexShaderConstantF sub_826C8F38  // v4 826AC0B8, neighbour anchor 24/24
#define D3DDevice_SetPixelShaderConstantF sub_826C9010  // v4 826AC190, neighbour anchor 24/24
#define D3DDevice_SetVertexDeclaration sub_826C96B0  // v4 826AC830, neighbour anchor 24/24
#define D3DDevice_CreateVertexDeclaration sub_826C97B8  // v4 826AC938
#define D3DDevice_SetStreamSource sub_826D54F0  // v4 826B8670
#define D3DDevice_SetIndices sub_826D5610  // v4 826B8790
#define D3DDevice_SetTexture sub_826CBE50  // v4 826AEFD0
#define D3DDevice_CreateTexture sub_826CBAD0  // v4 826AEC50
#define D3DDevice_CreateSurface sub_826CBBF0  // v4 826AED70
#define D3D_SetTextureHeader sub_826CB308  // v4 826AE488
#define D3DResource_Destroy sub_826C7E00   // v4 826AAF80 (v4_to_tu4.json)
#define D3DBaseTexture_GetLevelCount sub_826CB870  // v4 826AE9F0: same 4 instructions, called from the mapped callers
#define D3DDevice_Swap sub_826D0390  // v4 826B3510
#define D3D_RestoreDefaultState sub_826CEF60  // v4 826B20E0
#define D3DDevice_PollGpuIdle sub_826CFE40  // v4 826B2FC0, neighbour anchor 24/24
#define D3D_FlushRegisterBlock sub_826E72D0  // v4 826CA450
#define D3D_FlushAluConstants sub_826E7668  // v4 826CA7E8
#define D3D_FlushFetchConstants sub_826E7510  // v4 826CA690
#define D3D_FlushShaders sub_826E8400  // v4 826CB580

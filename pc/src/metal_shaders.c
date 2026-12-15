// MGR's shaders, prebuilt: the table `make shaders` writes for the D3D9-on-Metal runtime (d3d9_metal.cpp
// load_prebuilt_shaders), with build/shaders/shaders.metallib in the app's Resources. Built only when
// build/shaders/sm3_shaders.inc exists (see the Makefile: `make game-shaders`).
#include <stddef.h>
#include <stdint.h>
#include "sm3msl.h"

const Sm3ShaderInfo rt_d3d9_shader_table[] = {
#include "sm3_shaders.inc"
};
const int rt_d3d9_shader_count = (int)(sizeof rt_d3d9_shader_table / sizeof rt_d3d9_shader_table[0]);

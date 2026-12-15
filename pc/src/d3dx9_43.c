// d3dx9_43.dll imports of MGR that the framework's runtime doesn't have (its D3DX shims are d3dx9_38_*, for Fallout:
// New Vegas). Math follows D3DX: row-major matrices, row vectors (v * M), quaternions {x, y, z, w}; every math
// function returns its output pointer. Functions the runtime already has for d3dx9_38 forward to those shims.
#include "rt32.h"
#include <math.h>
#include <string.h>

#define D3DERR_INVALIDCALL 0x8876086Cu
#define IDIRECT3DDEVICE9_CREATETEXTURE 23
#define MATRIX_FLOATS 16
#define QUAT_FLOATS 4
#define SLERP_LINEAR_EPSILON 0.001f

// the same arguments for another stdcall shim (it pops them; esp is restored here)
static uint32_t forward(CPU *c, void (*shim)(CPU *), int count, const uint32_t *args) {
    uint32_t saved_esp = c->esp;
    c->esp = saved_esp - 4u * (uint32_t)(count + 1);
    wr32(c->esp, rd32(saved_esp));
    for (int i = 0; i < count; i++)
        wr32(c->esp + 4 + 4u * (uint32_t)i, args[i]);
    shim(c);
    c->esp = saved_esp;
    return c->eax;
}
#define FORWARD(name, n)                                                                                               \
    void I_d3dx9_38_##name(CPU *c);                                                                                    \
    SHIM(d3dx9_43_##name, n) {                                                                                         \
        uint32_t args[n];                                                                                              \
        for (int i = 0; i < (n); i++)                                                                                  \
            args[i] = ARG(i);                                                                                          \
        return forward(c, I_d3dx9_38_##name, n, args);                                                                 \
    }
FORWARD(D3DXMatrixMultiply, 3)
FORWARD(D3DXMatrixTranspose, 2)
FORWARD(D3DXVec3TransformNormal, 3)
FORWARD(D3DXVec3TransformCoord, 3)
FORWARD(D3DXVec4Transform, 3)
FORWARD(D3DXVec3Normalize, 2)

static void read_floats(uint32_t at, float *out, int count) {
    for (int i = 0; i < count; i++)
        out[i] = rdf(at + 4u * (uint32_t)i);
}
static uint32_t write_floats(uint32_t at, const float *values, int count) {
    for (int i = 0; i < count; i++)
        wrf(at + 4u * (uint32_t)i, values[i]);
    return at;
}
static void identity(float *m) {
    memset(m, 0, sizeof(float) * MATRIX_FLOATS);
    m[0] = m[5] = m[10] = m[15] = 1;
}
static void normalized_axis(uint32_t at, float *axis) {
    read_floats(at, axis, 3);
    float length = sqrtf(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    if (length > 0)
        for (int i = 0; i < 3; i++)
            axis[i] /= length;
}

// ---- matrices ----
SHIM(d3dx9_43_D3DXMatrixRotationX, 2) {
    float m[MATRIX_FLOATS], s = sinf(ARGF(1)), co = cosf(ARGF(1));
    identity(m);
    m[5] = co, m[6] = s, m[9] = -s, m[10] = co;
    return write_floats(ARG(0), m, MATRIX_FLOATS);
}
SHIM(d3dx9_43_D3DXMatrixRotationY, 2) {
    float m[MATRIX_FLOATS], s = sinf(ARGF(1)), co = cosf(ARGF(1));
    identity(m);
    m[0] = co, m[2] = -s, m[8] = s, m[10] = co;
    return write_floats(ARG(0), m, MATRIX_FLOATS);
}
SHIM(d3dx9_43_D3DXMatrixRotationZ, 2) {
    float m[MATRIX_FLOATS], s = sinf(ARGF(1)), co = cosf(ARGF(1));
    identity(m);
    m[0] = co, m[1] = s, m[4] = -s, m[5] = co;
    return write_floats(ARG(0), m, MATRIX_FLOATS);
}
SHIM(d3dx9_43_D3DXMatrixRotationAxis, 3) {   // (out, const D3DXVECTOR3 *axis, angle)
    float v[3], m[MATRIX_FLOATS], s = sinf(ARGF(2)), co = cosf(ARGF(2)), t = 1 - co;
    normalized_axis(ARG(1), v);
    identity(m);
    m[0] = t * v[0] * v[0] + co, m[4] = t * v[0] * v[1] - s * v[2], m[8] = t * v[0] * v[2] + s * v[1];
    m[1] = t * v[1] * v[0] + s * v[2], m[5] = t * v[1] * v[1] + co, m[9] = t * v[1] * v[2] - s * v[0];
    m[2] = t * v[2] * v[0] - s * v[1], m[6] = t * v[2] * v[1] + s * v[0], m[10] = t * v[2] * v[2] + co;
    return write_floats(ARG(0), m, MATRIX_FLOATS);
}
SHIM(d3dx9_43_D3DXMatrixTranslation, 4) {
    float m[MATRIX_FLOATS];
    identity(m);
    m[12] = ARGF(1), m[13] = ARGF(2), m[14] = ARGF(3);
    return write_floats(ARG(0), m, MATRIX_FLOATS);
}
SHIM(d3dx9_43_D3DXMatrixScaling, 4) {
    float m[MATRIX_FLOATS];
    identity(m);
    m[0] = ARGF(1), m[5] = ARGF(2), m[10] = ARGF(3);
    return write_floats(ARG(0), m, MATRIX_FLOATS);
}
SHIM(d3dx9_43_D3DXMatrixRotationQuaternion, 2) {
    float q[QUAT_FLOATS], m[MATRIX_FLOATS];
    read_floats(ARG(1), q, QUAT_FLOATS);
    float x = q[0], y = q[1], z = q[2], w = q[3];
    identity(m);
    m[0] = 1 - 2 * (y * y + z * z), m[1] = 2 * (x * y + z * w), m[2] = 2 * (x * z - y * w);
    m[4] = 2 * (x * y - z * w), m[5] = 1 - 2 * (x * x + z * z), m[6] = 2 * (y * z + x * w);
    m[8] = 2 * (x * z + y * w), m[9] = 2 * (y * z - x * w), m[10] = 1 - 2 * (x * x + y * y);
    return write_floats(ARG(0), m, MATRIX_FLOATS);
}

// ---- quaternions ----
SHIM(d3dx9_43_D3DXQuaternionRotationAxis, 3) {
    float v[3], half = ARGF(2) / 2, s = sinf(half);
    normalized_axis(ARG(1), v);
    float q[QUAT_FLOATS] = { v[0] * s, v[1] * s, v[2] * s, cosf(half) };
    return write_floats(ARG(0), q, QUAT_FLOATS);
}
SHIM(d3dx9_43_D3DXQuaternionMultiply, 3) {   // q1 then q2: q2 * q1
    float a[QUAT_FLOATS], b[QUAT_FLOATS];
    read_floats(ARG(1), a, QUAT_FLOATS);
    read_floats(ARG(2), b, QUAT_FLOATS);
    float q[QUAT_FLOATS] = {
        b[3] * a[0] + b[0] * a[3] + b[1] * a[2] - b[2] * a[1],
        b[3] * a[1] - b[0] * a[2] + b[1] * a[3] + b[2] * a[0],
        b[3] * a[2] + b[0] * a[1] - b[1] * a[0] + b[2] * a[3],
        b[3] * a[3] - b[0] * a[0] - b[1] * a[1] - b[2] * a[2],
    };
    return write_floats(ARG(0), q, QUAT_FLOATS);
}
SHIM(d3dx9_43_D3DXQuaternionInverse, 2) {
    float a[QUAT_FLOATS];
    read_floats(ARG(1), a, QUAT_FLOATS);
    float norm = a[0] * a[0] + a[1] * a[1] + a[2] * a[2] + a[3] * a[3];
    if (norm == 0)
        norm = 1;
    float q[QUAT_FLOATS] = { -a[0] / norm, -a[1] / norm, -a[2] / norm, a[3] / norm };
    return write_floats(ARG(0), q, QUAT_FLOATS);
}
SHIM(d3dx9_43_D3DXQuaternionSlerp, 4) {
    float a[QUAT_FLOATS], b[QUAT_FLOATS], t = ARGF(3);
    read_floats(ARG(1), a, QUAT_FLOATS);
    read_floats(ARG(2), b, QUAT_FLOATS);
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    float weight_a = 1 - t, weight_b = t;
    if (dot < 0) {
        weight_b = -weight_b;
        dot = -dot;
    }
    if (1 - dot > SLERP_LINEAR_EPSILON) {
        float theta = acosf(dot), sin_theta = sinf(theta);
        weight_a = sinf(theta * weight_a) / sin_theta;
        weight_b = sinf(theta * weight_b) / sin_theta;
    }
    float q[QUAT_FLOATS];
    for (int i = 0; i < QUAT_FLOATS; i++)
        q[i] = weight_a * a[i] + weight_b * b[i];
    return write_floats(ARG(0), q, QUAT_FLOATS);
}
SHIM(d3dx9_43_D3DXQuaternionRotationMatrix, 2) {
    float m[MATRIX_FLOATS], q[QUAT_FLOATS];
    read_floats(ARG(1), m, MATRIX_FLOATS);
    float trace = m[0] + m[5] + m[10] + 1;
    if (trace > 1) {
        float s = 2 * sqrtf(trace);
        q[0] = (m[6] - m[9]) / s, q[1] = (m[8] - m[2]) / s, q[2] = (m[1] - m[4]) / s, q[3] = 0.25f * s;
    } else if (m[0] > m[5] && m[0] > m[10]) {
        float s = 2 * sqrtf(1 + m[0] - m[5] - m[10]);
        q[0] = 0.25f * s, q[1] = (m[1] + m[4]) / s, q[2] = (m[2] + m[8]) / s, q[3] = (m[6] - m[9]) / s;
    } else if (m[5] > m[10]) {
        float s = 2 * sqrtf(1 + m[5] - m[0] - m[10]);
        q[0] = (m[1] + m[4]) / s, q[1] = 0.25f * s, q[2] = (m[6] + m[9]) / s, q[3] = (m[8] - m[2]) / s;
    } else {
        float s = 2 * sqrtf(1 + m[10] - m[0] - m[5]);
        q[0] = (m[2] + m[8]) / s, q[1] = (m[6] + m[9]) / s, q[2] = 0.25f * s, q[3] = (m[1] - m[4]) / s;
    }
    return write_floats(ARG(0), q, QUAT_FLOATS);
}

// ---- textures ----
void I_d3dx9_38_D3DXCreateTextureFromFileInMemory(CPU *c);
void I_d3dx9_38_D3DXCreateCubeTextureFromFileInMemory(CPU *c);
void I_d3dx9_38_D3DXGetImageInfoFromFileInMemory(CPU *c);
// the Ex loaders keep the file's own size, levels and format (MGR passes D3DX_DEFAULT for them); the source info is
// filled when asked for
static uint32_t load_ex(CPU *c, void (*loader)(CPU *), uint32_t device, uint32_t data, uint32_t size, uint32_t info,
                        uint32_t out) {
    if (info) {
        uint32_t info_args[3] = { data, size, info };
        forward(c, I_d3dx9_38_D3DXGetImageInfoFromFileInMemory, 3, info_args);
    }
    uint32_t args[4] = { device, data, size, out };
    return forward(c, loader, 4, args);
}
// (device, data, size, width, height, levels, usage, format, pool, filter, mip filter, color key, info, palette, out)
SHIM(d3dx9_43_D3DXCreateTextureFromFileInMemoryEx, 15) {
    return load_ex(c, I_d3dx9_38_D3DXCreateTextureFromFileInMemory, ARG(0), ARG(1), ARG(2), ARG(12), ARG(14));
}
// (device, data, size, edge, levels, usage, format, pool, filter, mip filter, color key, info, palette, out)
SHIM(d3dx9_43_D3DXCreateCubeTextureFromFileInMemoryEx, 14) {
    return load_ex(c, I_d3dx9_38_D3DXCreateCubeTextureFromFileInMemory, ARG(0), ARG(1), ARG(2), ARG(11), ARG(13));
}
// (device, width, height, levels, usage, format, pool, out): IDirect3DDevice9::CreateTexture, no shared handle
SHIM(d3dx9_43_D3DXCreateTexture, 8) {
    uint32_t device = ARG(0);
    if (!device || !ARG(7))
        return D3DERR_INVALIDCALL;
    uint32_t args[9] = { device, ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), 0 };
    return guest_call(c, rd32(rd32(device) + 4u * IDIRECT3DDEVICE9_CREATETEXTURE), 9, args);
}
// D3DXGetShaderConstantTable: d3dx9_constant_table.c

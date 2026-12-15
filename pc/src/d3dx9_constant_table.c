// ID3DXConstantTable for D3DXGetShaderConstantTable: the constant table a shader carries in its CTAB comment block,
// read the way D3DX 9 reads it. MGR asks for it after creating each shader and fails the shader without one.
// Handles are top-level constants and their array elements; struct members are not split out (MGR's shaders have
// none in the cases seen). The Set* methods are left to the runtime's logging default until a game needs them.
#include "com32.h"
#include <stdlib.h>
#include <string.h>

#define S_OK 0
#define D3DERR_INVALIDCALL 0x8876086Cu
#define E_NOINTERFACE 0x80004002u
#define FOURCC_CTAB 0x42415443u   // "CTAB"
#define COMMENT_TOKEN 0xFFFEu
#define END_TOKEN 0x0000FFFFu
#define TOKEN_LIMIT (1u << 20)   // tokens scanned for the comment block
// D3DXSHADER_CONSTANTTABLE {Size, Creator, Version, Constants, ConstantInfo, Flags, Target}
#define CT_CREATOR 4
#define CT_VERSION 8
#define CT_CONSTANTS 12
#define CT_CONSTANT_INFO 16
#define CT_HEADER_SIZE 28
// D3DXSHADER_CONSTANTINFO {Name, RegisterSet(16), RegisterIndex(16), RegisterCount(16), Reserved, TypeInfo, Default}
#define CI_SIZE 20
// D3DXSHADER_TYPEINFO {Class, Type, Rows, Columns, Elements, StructMembers (16 each), StructMemberInfo}
#define TI_SIZE 16
// D3DXCONSTANT_DESC: 12 32-bit fields
#define DESC_SIZE 48
// handles: never a guest pointer (the guest's strings are in the image and the heap, below 0xF0000000)
#define HANDLE_BASE 0xF0000000u
#define HANDLE_ELEMENT_SHIFT 14
#define HANDLE_INDEX_MASK 0x3FFFu
#define REGISTER_SET_SAMPLER 3

typedef struct {
    uint32_t name;   // guest pointer into the table's copy
    uint16_t register_set, register_index, register_count;
    uint16_t class_, type, rows, columns, elements, struct_members;
    uint32_t default_value;   // guest pointer or 0
} Constant;
typedef struct {
    ComObj base;
    uint32_t data;   // guest copy of the CTAB data (after the fourcc)
    uint32_t size;
    uint32_t creator, version;
    uint32_t count;
    Constant *constants;
} ConstantTable;
#define T ((ConstantTable *)self)

static void table_destroy(ComObj *self) {
    gfree(T->data);
    free(T->constants);
    free(T);
}

static uint32_t handle_by_name(ConstantTable *table, const char *name);

// the handle's constant (and element, -1 for the whole constant); 0: not a handle of this table, or a name
static Constant *resolve(ConstantTable *table, uint32_t handle, int *element) {
    *element = -1;
    if (!handle)
        return NULL;
    if (handle >= HANDLE_BASE) {
        uint32_t index = (handle & HANDLE_INDEX_MASK) - 1;
        uint32_t element_plus_one = (handle - HANDLE_BASE) >> HANDLE_ELEMENT_SHIFT;
        if (index >= table->count)
            return NULL;
        *element = (int)element_plus_one - 1;
        return &table->constants[index];
    }
    uint32_t named = handle_by_name(table, (const char *)gp(handle));   // D3DX accepts a name where a handle goes
    return named ? resolve(table, named, element) : NULL;
}
static uint32_t handle_of(ConstantTable *table, const Constant *constant, int element) {
    return HANDLE_BASE + ((uint32_t)(element + 1) << HANDLE_ELEMENT_SHIFT) + (uint32_t)(constant - table->constants) +
           1;
}

static uint32_t ct_QueryInterface(CPU *c, ComObj *self, const ComMethod *m) {
    com_addref(self);
    if (M(2))
        wr32(M(2), self->guest);
    return S_OK;
}
static uint32_t ct_GetBufferPointer(CPU *c, ComObj *self, const ComMethod *m) {
    return T->data;
}
static uint32_t ct_GetBufferSize(CPU *c, ComObj *self, const ComMethod *m) {
    return T->size;
}
static uint32_t ct_GetDesc(CPU *c, ComObj *self, const ComMethod *m) {   // D3DXCONSTANTTABLE_DESC {Creator, Version, n}
    if (!M(1))
        return D3DERR_INVALIDCALL;
    wr32(M(1), T->creator);
    wr32(M(1) + 4, T->version);
    wr32(M(1) + 8, T->count);
    return S_OK;
}
// GetConstantDesc(handle, D3DXCONSTANT_DESC *, UINT *count)
static uint32_t ct_GetConstantDesc(CPU *c, ComObj *self, const ComMethod *m) {
    int element;
    Constant *k = resolve(T, M(1), &element);
    if (!k)
        return D3DERR_INVALIDCALL;
    if (M(3))
        wr32(M(3), 1);
    uint32_t desc = M(2);
    if (!desc)
        return S_OK;
    uint32_t elements = k->elements ? k->elements : 1;
    uint32_t registers = k->register_count, index = k->register_index;
    if (element >= 0) {
        uint32_t per_element = elements ? (k->register_count + elements - 1) / elements : k->register_count;
        index += (uint32_t)element * per_element;
        registers = per_element;
        elements = 1;
    }
    uint32_t fields[DESC_SIZE / 4] = { k->name,
                                       k->register_set,
                                       index,
                                       registers,
                                       k->class_,
                                       k->type,
                                       k->rows,
                                       k->columns,
                                       elements,
                                       k->struct_members,
                                       4u * k->rows * k->columns * elements,
                                       element < 0 ? k->default_value : 0 };
    for (int i = 0; i < DESC_SIZE / 4; i++)
        wr32(desc + 4u * (uint32_t)i, fields[i]);
    return S_OK;
}
static uint32_t ct_GetSamplerIndex(CPU *c, ComObj *self, const ComMethod *m) {
    int element;
    Constant *k = resolve(T, M(1), &element);
    if (!k || k->register_set != REGISTER_SET_SAMPLER)
        return 0xFFFFFFFFu;
    return k->register_index + (element > 0 ? (uint32_t)element : 0);
}
// GetConstant(parent, index): top-level constants only (a parent's members are not split out)
static uint32_t ct_GetConstant(CPU *c, ComObj *self, const ComMethod *m) {
    if (M(1) || M(2) >= T->count)
        return 0;
    return handle_of(T, &T->constants[M(2)], -1);
}
// a name, or an array element by name ("g_Sampler[0]"), as D3DX accepts it
static uint32_t handle_by_name(ConstantTable *table, const char *name) {
    const char *bracket = strchr(name, '[');
    size_t length = bracket ? (size_t)(bracket - name) : strlen(name);
    int element = -1;
    if (bracket) {
        char *end;
        long index = strtol(bracket + 1, &end, 10);
        if (end == bracket + 1 || *end != ']' || index < 0)
            return 0;
        element = (int)index;
    }
    for (uint32_t i = 0; i < table->count; i++) {
        const Constant *k = &table->constants[i];
        const char *candidate = (const char *)gp(k->name);
        if (strlen(candidate) != length || strncmp(candidate, name, length))
            continue;
        if (element >= (int)(k->elements ? k->elements : 1))
            return 0;
        return handle_of(table, k, element);
    }
    return 0;
}
static uint32_t ct_GetConstantByName(CPU *c, ComObj *self, const ComMethod *m) {
    if (M(1) || !M(2))
        return 0;
    return handle_by_name(T, (const char *)gp(M(2)));
}
static uint32_t ct_GetConstantElement(CPU *c, ComObj *self, const ComMethod *m) {
    int element;
    Constant *k = resolve(T, M(1), &element);
    if (!k || element >= 0 || M(2) >= (k->elements ? k->elements : 1u))
        return 0;
    return handle_of(T, k, (int)M(2));
}
static uint32_t ct_SetDefaults(CPU *c, ComObj *self, const ComMethod *m) {
    return S_OK;   // MGR's shaders carry no defaults the game relies on (logged by the methods below if set)
}

static const ComMethod table_m[] = {
    { "QueryInterface", 3, ct_QueryInterface, 0, 0, 0 },
    { "AddRef", 1, com_AddRef, 0, 0, 0 },
    { "Release", 1, com_Release, 0, 0, 0 },
    { "GetBufferPointer", 1, ct_GetBufferPointer, 0, 0, 0 },
    { "GetBufferSize", 1, ct_GetBufferSize, 0, 0, 0 },
    { "GetDesc", 2, ct_GetDesc, 0, 0, 0 },
    { "GetConstantDesc", 4, ct_GetConstantDesc, 0, 0, 0 },
    { "GetSamplerIndex", 2, ct_GetSamplerIndex, 0, 0, 0 },
    { "GetConstant", 3, ct_GetConstant, 0, 0, 0 },
    { "GetConstantByName", 3, ct_GetConstantByName, 0, 0, 0 },
    { "GetConstantElement", 3, ct_GetConstantElement, 0, 0, 0 },
    { "SetDefaults", 2, ct_SetDefaults, 0, 0, 0 },
    { "SetValue", 5, NULL, S_OK, 0, 0 },
    { "SetBool", 4, NULL, S_OK, 0, 0 },
    { "SetBoolArray", 5, NULL, S_OK, 0, 0 },
    { "SetInt", 4, NULL, S_OK, 0, 0 },
    { "SetIntArray", 5, NULL, S_OK, 0, 0 },
    { "SetFloat", 4, NULL, S_OK, 0, 0 },
    { "SetFloatArray", 5, NULL, S_OK, 0, 0 },
    { "SetVector", 4, NULL, S_OK, 0, 0 },
    { "SetVectorArray", 5, NULL, S_OK, 0, 0 },
    { "SetMatrix", 4, NULL, S_OK, 0, 0 },
    { "SetMatrixArray", 5, NULL, S_OK, 0, 0 },
    { "SetMatrixPointerArray", 5, NULL, S_OK, 0, 0 },
    { "SetMatrixTranspose", 4, NULL, S_OK, 0, 0 },
    { "SetMatrixTransposeArray", 5, NULL, S_OK, 0, 0 },
    { "SetMatrixTransposePointerArray", 5, NULL, S_OK, 0, 0 },
};
static ComClass table_cls = { "ID3DXConstantTable", sizeof table_m / sizeof *table_m, table_m, 0, table_destroy };

// the CTAB comment's data (after the fourcc) and its size in bytes; 0 if the shader has none
static uint32_t find_ctab(uint32_t function, uint32_t *size) {
    uint32_t token_at = function + 4;   // past the version token
    for (uint32_t n = 0; n < TOKEN_LIMIT; n++) {
        uint32_t token = rd32(token_at);
        if (token == END_TOKEN)
            return 0;
        if ((token & 0xFFFFu) == COMMENT_TOKEN) {
            uint32_t length = (token >> 16) & 0x7FFFu;   // in tokens
            if (length >= 1 && rd32(token_at + 4) == FOURCC_CTAB) {
                *size = (length - 1) * 4;
                return token_at + 8;
            }
            token_at += 4 * (length + 1);
            continue;
        }
        token_at += 4;
    }
    return 0;
}

static int parse_table(ConstantTable *table, uint32_t source, uint32_t size) {
    if (size < CT_HEADER_SIZE)
        return 0;
    table->data = gmalloc(size);
    table->size = size;
    memcpy(G2H(table->data), G2H(source), size);
    uint32_t base = table->data;
    table->creator = rd32(base + CT_CREATOR) ? base + rd32(base + CT_CREATOR) : 0;
    table->version = rd32(base + CT_VERSION);
    table->count = rd32(base + CT_CONSTANTS);
    uint32_t info = rd32(base + CT_CONSTANT_INFO);
    if (info + (uint64_t)table->count * CI_SIZE > size)
        return 0;
    table->constants = calloc(table->count ? table->count : 1, sizeof(Constant));
    for (uint32_t i = 0; i < table->count; i++) {
        uint32_t at = base + info + i * CI_SIZE;
        Constant *k = &table->constants[i];
        k->name = base + rd32(at);
        k->register_set = rd16(at + 4);
        k->register_index = rd16(at + 6);
        k->register_count = rd16(at + 8);
        uint32_t type_info = rd32(at + 12);
        k->default_value = rd32(at + 16) ? base + rd32(at + 16) : 0;
        if (type_info && type_info + TI_SIZE <= size) {
            uint32_t ti = base + type_info;
            k->class_ = rd16(ti);
            k->type = rd16(ti + 2);
            k->rows = rd16(ti + 4);
            k->columns = rd16(ti + 6);
            k->elements = rd16(ti + 8);
            k->struct_members = rd16(ti + 10);
        }
    }
    return 1;
}

// D3DXGetShaderConstantTable(const DWORD *function, ID3DXConstantTable **table)
SHIM(d3dx9_43_D3DXGetShaderConstantTable, 2) {
    if (!ARG(0) || !ARG(1))
        return D3DERR_INVALIDCALL;
    wr32(ARG(1), 0);
    uint32_t size = 0;
    uint32_t ctab = find_ctab(ARG(0), &size);
    if (!ctab) {
        rt_log("[d3dx] D3DXGetShaderConstantTable: no CTAB in the shader at 0x%x", ARG(0));
        return D3DERR_INVALIDCALL;
    }
    ConstantTable *table = calloc(1, sizeof *table);
    if (!parse_table(table, ctab, size)) {
        rt_log("[d3dx] D3DXGetShaderConstantTable: bad CTAB (%u bytes) in the shader at 0x%x", size, ARG(0));
        table_destroy(&table->base);
        return D3DERR_INVALIDCALL;
    }
    wr32(ARG(1), com_wrap(&table->base, &table_cls));
    return S_OK;
}

#include "gfx3d/bag3d.h"
#include "ui/gfx.h"
#include "bag_shbin.h"

static DVLB_s* s_dvlb;
static shaderProgram_s s_prog;
static int u_proj, u_mv, u_light, u_lightclr, u_ambient, u_rim;
static C3D_AttrInfo s_attr;
static C3D_BufInfo s_buf;
static C3D_Tex s_tex;
static void* s_vbo;
static u32 s_count;
static bool s_ok;

typedef struct {
    float pos[3];
    float uv[2];
    float nrm[3];
} Vertex;

bool bag3d_init(void) {
    FILE* f = fopen("romfs:/gfx3d/bag.bin", "rb");
    if (!f) return false;
    char magic[4];
    u32 count = 0;
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "SBMD", 4) || fread(&count, 4, 1, f) != 1 || count == 0 || count > 20000) {
        fclose(f);
        return false;
    }
    s_vbo = linearAlloc(count * sizeof(Vertex));
    if (!s_vbo || fread(s_vbo, sizeof(Vertex), count, f) != count) {
        fclose(f);
        if (s_vbo) linearFree(s_vbo);
        s_vbo = NULL;
        return false;
    }
    fclose(f);
    s_count = count;
    GSPGPU_FlushDataCache(s_vbo, count * sizeof(Vertex));

    f = fopen("romfs:/gfx/bagtex.t3x", "rb");
    if (!f) return false;
    Tex3DS_Texture t3x = Tex3DS_TextureImportStdio(f, &s_tex, NULL, false);
    fclose(f);
    if (!t3x) return false;
    Tex3DS_TextureFree(t3x);
    C3D_TexSetFilter(&s_tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&s_tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    s_dvlb = DVLB_ParseFile((u32*)bag_shbin, bag_shbin_size);
    shaderProgramInit(&s_prog);
    shaderProgramSetVsh(&s_prog, &s_dvlb->DVLE[0]);
    u_proj = shaderInstanceGetUniformLocation(s_prog.vertexShader, "projection");
    u_mv = shaderInstanceGetUniformLocation(s_prog.vertexShader, "modelView");
    u_light = shaderInstanceGetUniformLocation(s_prog.vertexShader, "lightDir");
    u_lightclr = shaderInstanceGetUniformLocation(s_prog.vertexShader, "lightClr");
    u_ambient = shaderInstanceGetUniformLocation(s_prog.vertexShader, "ambient");
    u_rim = shaderInstanceGetUniformLocation(s_prog.vertexShader, "rimClr");

    AttrInfo_Init(&s_attr);
    AttrInfo_AddLoader(&s_attr, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(&s_attr, 1, GPU_FLOAT, 2);
    AttrInfo_AddLoader(&s_attr, 2, GPU_FLOAT, 3);
    BufInfo_Init(&s_buf);
    BufInfo_Add(&s_buf, s_vbo, sizeof(Vertex), 3, 0x210);
    s_ok = true;
    return true;
}

void bag3d_exit(void) {
    if (!s_ok) return;
    shaderProgramFree(&s_prog);
    DVLB_Free(s_dvlb);
    C3D_TexDelete(&s_tex);
    linearFree(s_vbo);
    s_ok = false;
}

void bag3d_draw(float cx, float cy, float height, float yaw, float bob, float depth) {
    if (!s_ok) return;
    C2D_Flush();

    // Camera: 40 degree FOV, bag placed at z = -3 => 1 unit ~ 110 px on the top screen.
    const float dist = 3.0f;
    const float px_per_unit = SCR_H / (2.0f * dist * tanf(C3D_AngleFromDegrees(40.0f) * 0.5f));
    float iod = g_eye * g_slider * 0.2f;
    C3D_Mtx proj;
    Mtx_PerspStereoTilt(&proj, C3D_AngleFromDegrees(40.0f), C3D_AspectRatioTop, 0.1f, 50.0f, iod, dist + depth, false);

    float x = (cx - TOP_W * 0.5f) / px_per_unit;
    float y = (SCR_H * 0.5f - cy) / px_per_unit;
    float scale = (height / px_per_unit) / 1.25f;

    C3D_Mtx mv;
    Mtx_Identity(&mv);
    Mtx_Translate(&mv, x, y + bob, -dist, true);
    Mtx_RotateX(&mv, C3D_AngleFromDegrees(12.0f), true);
    Mtx_RotateY(&mv, yaw, true);
    Mtx_Scale(&mv, scale, scale, scale);

    C3D_BindProgram(&s_prog);
    C3D_SetAttrInfo(&s_attr);
    C3D_SetBufInfo(&s_buf);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, u_proj, &proj);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, u_mv, &mv);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, u_light, 0.42f, 0.55f, 0.72f, 0.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, u_lightclr, 0.75f, 0.72f, 0.68f, 1.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, u_ambient, 0.42f, 0.40f, 0.44f, 1.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, u_rim, 0.25f, 0.22f, 0.18f, 0.0f);

    C3D_TexBind(0, &s_tex);
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
    C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
    for (int i = 1; i < 6; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));

    C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
    C3D_CullFace(GPU_CULL_BACK_CCW);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);

    C3D_DrawArrays(GPU_TRIANGLES, 0, s_count);

    // hand the GPU back to citro2d, without depth so later 2D always draws on top
    C2D_Prepare();
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
}

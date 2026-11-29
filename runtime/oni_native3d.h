// Onimusha's models drawn natively (runtime/oni_native3d.cpp, docs/NATIVE_3D.md): the VU1 programs' maths in C++.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace oni::native3d
{
    // How a program places a vertex: "std" weights up to three matrices (w / 248), "100" takes the first alone, "1mat" one
    // matrix for the whole part (the first vertex's), "wld" none (the positions are the world's).
    enum class Skin
    {
        Weighted,
        PerVertex,
        Object,
        World,
    };
    // A model program's maths: its matrices, whether it clips (_cl: ADC outside the clip matrix's volume), whether it
    // keeps p.y at 0 or above (the "z" programs), whether its STQ is an environment map (texmap).
    struct Program
    {
        Skin skin;
        bool clipping;
        bool clampY = false;
        bool envMap = false;
    };
    // The program a Vu1mc image's name stands for (std_cl, 100_nc, ...); nullptr for one not native yet.
    const Program *program(const char *name);

    struct V4
    {
        float x, y, z, w;
    };
    struct M4 // four columns
    {
        V4 c[4];
    };
    // A part's constants: the clip and screen matrices (Gm.Wc, Gm.Ws), the light colours and directions (pLc, pLv),
    // the colour scale (Rgbf.xyz) and XYZF2's upper half (Rgbf.w), the joints' matrices (pWnmat: jointCount of 16
    // floats; a vertex names one by its VU1 address, four a joint).
    struct Constants
    {
        M4 clip, screen, lightColour, lightDir;
        V4 scale;
        uint32_t fog = 0;
        const float *joints = nullptr;
        uint32_t jointCount = 0;
    };
    // A batch of a group's vertices as the model keeps them (@anon33's arrays from its first vertex): positions (V4-32),
    // normals (V3-32), UVs (V2-16), matrices (V4-8: status and three VU1 addresses), weights (V4-5: three weights, the
    // strip flag).
    struct Batch
    {
        uint32_t count = 0;
        const uint8_t *positions = nullptr, *normals = nullptr, *uvs = nullptr, *mats = nullptr, *weights = nullptr;
    };
    // The batch drawn: STQ, RGBA, XYZF2 (12 words) a vertex into `out`, as the program's GIF packet carries them; clip:
    // the clip flags of the vertices so far (the program's: kept from batch to batch).
    void drawBatch(const Program &program, const Constants &k, const Batch &b, uint32_t &clip, uint32_t *out);

    // The same from VU1's memory as VIF1 left it before the program's MSCNT (top: the batch's buffer): the comparison with
    // the translated programs (ONI_NATIVE3D_COMPARE=1). The packet with its tag into `out`, its qword address into `at`.
    void modelBatch(const Program &program, const uint8_t *mem, uint32_t top, uint32_t clip, std::vector<uint32_t> &out,
                    uint32_t &at);
} // namespace oni::native3d

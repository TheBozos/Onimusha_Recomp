# Native 3D

Onimusha's models drawn natively from the game's own data: no VIF1 interpretation, no VU1 microcode and no GIF packets
between the game and BozoEngine's renderer for them. Before this, every model part went through `runtime/oni_vu1.cpp`:
Md_tag_trans's DMA chain was walked, VIF1's commands run on a 16 KB VU1 memory, the translated microprograms
(`tools/oni_vu1_gen.py`) built GIF packets in it, and those packets were parsed into draws.

## How the game draws a model

`Md_draw_entry_clip(pCw)` 0x1316e0 (md_trans.c) queues a model each frame. Its model work (`@anon34`, OCW+0x40):

| OCW + | Field | What it is |
| --- | --- | --- |
| 0x90 | Obj_num | objects |
| 0x91 | Jnt_num | joints |
| 0x98 | pObj | `@anon3`, 0x80 an object: +4 its head tag, +8 / +0xc the links before / after it, +0x14 its environment (TEST), +0x1c its groups' environments (a pointer each: TEX0, MIPTBP1, PRIM), +0x20 Rgbf (colour scale, XYZF2's upper half), +0x3f Mime_flag, +0x40 / +0x60 the morph's or cloth's output positions / normals per group |
| 0x9c | pMod | the model: +8 `Obj_tbl[i]` (groups, Vu_type, pGroup); a group (`@anon33`, 0x1c): Num, Tex_no, pVert (V4-32), pNorm (V3-32), pTex (V2-16), pMat (V4-8: status, three VU1 addresses), pMat_w (V4-5: three weights, the strip flag), pMime |
| 0xa0 | pMod_tag | the model's chain |
| 0xa4 | pFenv | the frame environment: TEXFLUSH, TEX1, FOGCOL, CLAMP, RGBAQ (A+D) |
| 0xb4, 0xb8 | pLv, pLc | the light directions and colours (4 x 4) |
| 0xcc | pWnmat | the joints' world matrices, as VU1 gets them (43 slots) |

The frame's matrices are `Gm` (0x27dc00): `Wc` world to clip, `Ws` world to screen (then `Lc`, `Lv`, `Wv`, `Vs`).
Md_draw_entry_clip links the objects it draws (each link's address the next drawn object's head tag) and points each
object's head at its program (`Vu_move_type[Vu_type | clip]` 0x1f3c80; entry 20 when the program is already loaded).
Each group is sent 48 vertices a batch straight from its arrays (`Md_tag_group_set_sub` 0x131a50); a morphing object
(Mime_flag bit 1) or a cloth (bit 0) has its positions in the morph's or the simulation's output.

## The programs

VU1 memory at a batch: 0-171 the joints, 176-179 `Wc`, 180-183 `Ws`, 184-187 `Lc`, 188-191 `Lv`, 1022 Rgbf. Per vertex
(`std`): M = (w0 M1 + w1 M2) + w2 M3 (weights / 248) or M1; p = M (x, y, z, 1), n = M (x, y, z, 0); light = max(Lv n +
Lv3, 0); colour = min(Lc' light + Lc'3, 255), Lc' = Lc x (scale, 128), A 128; s = Ws p, q = 1 / s.w, XYZ = s q (12.4);
STQ = (u / 16 / 255, v / 16 / 255, 1) q; ADC when the vertex starts a strip or (clipping) any of the last three is outside
`Wc`'s volume. Every sum in the VU's order (MULA, MADDA, MADDA, MADD), so the results are its own.

| Program | Differs from std | Native | In the story |
| --- | --- | --- | --- |
| std_cl / std_nc | | yes | everywhere |
| 100_cl / 100_nc | one matrix a vertex | yes | everywhere |
| 100_clz / 100_ncz | p.y clamped at 0 | yes | stage 5 (clz) |
| 1mat_cl / 1mat_nc | one matrix for the part, folded into Wc, Ws, Lv (no Lv offset) | yes | everywhere |
| wld_cl / wld_nc | no matrix (world positions) | yes | stage 5 (cl), cloth |
| texmap | STQ from p + 20 n through Ws, with p's 1/w | yes | stage 4 (k400c) |
| bc_cl | std, back faces culled: the screen winding of (P-2, P-1, P) (VU1 1020, 1021 keep the last two) against the vertex's status (the strip's parity) | yes (checked by forcing a Vu_type) | not seen |
| wld_bcl | wld, back faces culled, its history and parity read at other pipeline offsets | no: the program runs | not seen |
| spe | specular lighting | no: the program runs | not seen |
| shadow | the shadows' volumes (below) | yes | everywhere |

## The shadows

shadow.c draws them through two chains Md_draw_entry queues: `SHADOW_VIF1DMA_TAG` (0x20e700: the GS's setup, the
program and its 17 constants) and `Pd` (0x28fd00: the GS's setup, then a part a batch as `draw_parts` writes it, then
`stencil_draw`'s packet). Natively both are read as the game writes them (their GIF packets applied, the constants kept,
each part's qwords) and the program's maths done in C++ (`shadowPart`):

- constants: 0-3 the screen matrix S, 4-7 the clip matrix K, 8-11 clip space to the screen, 12 / 13 the ALPHA (A+D) of
  a front / back face (adding to / taking from the stencil target), 15 RGBAQ, 16 the clipped triangles' tag (a fan);
- a part: a strip tag and its world positions, four a quad (five quads: a volume's sides);
- each vertex: P = S p / w in 12.4, its clip flags against K p; each quad's ALPHA from its first triangle's screen winding
  (the cross product's z below 0: a front face); vertices 0 and 1 of a quad carry ADC, 2 and 3 end a triangle each;
- a triangle with a vertex outside K's volume: none drawn (ADC) when all three are outside the same plane, else clipped
  (Sutherland-Hodgman against -z, +z, -x, +x, -y, +y in clip space, an edge keeping its start when inside and adding the
  crossing) and kicked as a fan of its own (clip space to the screen), before the part's strip, which then skips it.

A part keeps its program's path when its chain holds anything else (the setup's stream is then run first, for the program).

## Checking

- `ONI_NATIVE3D_COMPARE=1`: every batch of a native program also computed from the same VU1 memory and compared with
  what the program wrote (STQ, RGBA, XYZF2, ADC); the frame's totals and each program's runs printed.
- `ONI_NATIVE3D=compare`: each model and shadow chain drawn by its program as before, its kicks recorded, and read
  natively beside it: the two streams compared kick by kick (count, XYZ, ADC, RGBA, STQ); the shadows' clipped fans
  counted.
- `ONI_NATIVE3D=0`: the models by their programs (the old path); the default draws them natively.
- `ONI_CHAIN_DUMP=1`: every chain's tags. `ONI_SHADOW_DUMP=1`: the first shadow batches, their constants, inputs and kicks.

A vertex in no drawn triangle (ADC on it and the next two: far outside the guard band, where 1/w magnifies rounding) is
compared by its ADC alone.

## VU0: POLYCALC

The game's one VU0 microprogram (poly_calc.c: pCalcPolygon's VCALLMS 0, for the polygon effects: the sword trails,
the polyline strips, Md_draw_square_3D) is written natively in `runtime/oni_polycalc.cpp`: a vertex lit (the light's
directions clamped at 0, its colours clamped at 1, a colour scale), projected (Gm.Ws, 1 / w, 12.4), clipped (Gm.Wc,
the last three vertices) and tested for facing (its screen winding against the strip's parity), with the VU0's own
arithmetic in the program's order: no pairs, pipelines or microcode. `ONI_POLYCALC_COMPARE=1` runs the translated
program beside it on every call and compares the whole VU0 state (registers, ACC, Q, I, status, MAC, clip):
identical on every call of every story state. `ONI_POLYCALC=0` keeps the translated program.

## The game's own GIF packets

Besides the models, the game builds GS packets itself and sends them to the GIF (sceDmaSend, sceDmaSendN, and
Md_draw_semi's own channel 2 chain). Each is now read natively at its send, from the structures the game drew it from,
in `runtime/oni_gsnative.cpp`: a list of register writes in the packet's order, which `runtime/oni_vu1.cpp` applies to
the same GS state (no GIF tags parsed, no PACKED or REGLIST unpacking). By the send's return address:

| Send | Read from |
| --- | --- |
| Spr_draw (the ordering table's sprites) | Spr_queue: each sprite's attribute, colour, UVs, corners and TEX0 |
| Screen_blur_draw | the blur state (G+0x48ac) and the display buffer drawn into |
| Gifreg_set_dma (main's and Game_reset's set-up) | its caller's table of (value, register) |
| scroll_disp (the cuts' rain and mist layers) | the cut's scr_set_w entry and the layers' positions: six bent strips a layer, as scroll_disp_sub01 makes them |
| oniGsMoveImage (Sprite_sp's moving pictures) | its 13 arguments: BITBLTBUF, TRXPOS, TRXREG, TRXDIR 2 |
| Esp_sp_draw (the effects: add_scr_efc's dust and drops, esp_sp00's sparks and blood) | the effect's sprite array (Get_esp_sp_prims): six register writes, then each sprite's UV and XYZF2 pairs |
| StencilMapPolygon (stage 3's pond: the background movie through the cut's polygons) | TRANS_DATA: its nine register writes, the strip's PRIM, each point's STQ or UV, colour and position |
| Md_draw_semi / Md_draw_semi_l (the models' semi-transparent parts: hair...) | its list of register writes (each point's RGBAQ, ST and XYZ2 or XYZ3 from pCalcPolygon), walked by its own links |

A send whose structures are not as expected (an effect array of another layout, a scroll entry with the other builder)
is drawn from its packet as before. The background's own sends (Bg_disp) are drawn by the native background.

- `ONI_NATIVE_GIF=compare`: each send read natively on a copy of the GS state (nothing drawn, its kicks recorded), then
  drawn from its packet: the two compared kick by kick (position, fog, ADC, colour, STQ, UV, PRIM, TEX0, ALPHA, TEST,
  ZBUF, FRAME) and the registers each leaves (`registers differ after`).
- `ONI_NATIVE_GIF=0`: every send from its packet. `ONI_DMA_TRACE=1`: every send, its channel, tag and caller.

Every send of the 188 story states compared so: 126,821 sends, 19.5 million kicks, all identical.

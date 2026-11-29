// The GS work the game sends itself, read natively at the send (runtime/oni_gsnative.cpp).
#pragma once
#include "oni_native3d.h"

#include <cstdint>
#include <vector>

namespace oni::gsnative
{
    // Spr_draw's send: its queued sprites as register writes. False when the queue is not as expected (the packet then
    // drawn as before).
    bool sprites(const uint8_t *ram, std::vector<oni::native3d::GsOp> &ops);
    // Gifreg_set_dma's table: length A+D writes (value, register) from table.
    bool registers(const uint8_t *ram, uint32_t table, uint32_t length, std::vector<oni::native3d::GsOp> &ops);
    // Screen_blur_draw's send: the frame drawn again over itself through the blur state.
    bool blur(const uint8_t *ram, std::vector<oni::native3d::GsOp> &ops);
    // scroll_disp's send: the cut's scrolling layers from its scr_set_w entry and the layers' positions.
    bool scroll(const uint8_t *ram, std::vector<oni::native3d::GsOp> &ops);
    // Esp_sp_draw's send of an effect's sprite array (add_scr_efc's, esp_sp00's): its register writes and sprites.
    bool espSprites(const uint8_t *ram, uint32_t packet, std::vector<oni::native3d::GsOp> &ops);
    // Md_draw_semi's chain: its segments' A+D writes, walked by their links.
    bool registerChain(const uint8_t *ram, uint32_t tag, std::vector<oni::native3d::GsOp> &ops);
    // oniGsMoveImage's send: a local-to-local copy from its 13 arguments.
    void moveImage(const int16_t args[13], std::vector<oni::native3d::GsOp> &ops);
    // StencilMapPolygon's sceDmaSendN: TRANS_DATA's register table and vertices.
    bool stencil(const uint8_t *ram, uint32_t address, uint32_t qwc, std::vector<oni::native3d::GsOp> &ops);
} // namespace oni::gsnative

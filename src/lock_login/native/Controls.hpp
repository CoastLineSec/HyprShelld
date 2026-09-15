#pragma once
#include "src/defines.hpp"
#include "src/renderer/widgets/IWidget.hpp"
#include <xkbcommon/xkbcommon.h>
class COutput;
namespace HsdControls {
bool draw(const SP<COutput>& output, const IWidget::SRenderData& data);
bool key(xkb_keysym_t sym, bool shift);
void release(xkb_keysym_t sym);
bool click(const SP<COutput>& output, uint32_t button, bool down, const Vector2D& position);
void remove(OUTPUTID output);
void clear();
}

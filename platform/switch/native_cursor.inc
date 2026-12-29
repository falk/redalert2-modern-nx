// SPDX-License-Identifier: GPL-3.0-or-later
// Appended to both games' mouse units. The games pick the cursor's shape, frame
// and hotspot as always, but their Raw_Draw_Mouse draws nothing here
// (fixups.json): the renderer shows this picture instead.
#include "native_cursor.hpp"
#include "convert.h"
#ifdef SWITCH_YR_CURSOR
#include "filesystem.h"
#else
#include "mixfile.h"
#endif

namespace {
template <class Tag, typename Tag::type M> struct SwCursorAccess {
    friend typename Tag::type sw_cursor_member(Tag) { return M; }
};
#ifdef SWITCH_YR_CURSOR
using SwCursorImage = SHPStruct *;
#define SW_CURSOR_IMAGE Image
#define SW_CURSOR_FILE (SHPStruct *)FileSystem::LoadFile("MOUSE.SHA", false)
#define SW_CURSOR_FRAME ImageFrameIndex
#else
using SwCursorImage = ShapeSet const *;
#define SW_CURSOR_IMAGE MouseShape
#define SW_CURSOR_FILE (ShapeSet const *)MixFileClass::Retrieve("MOUSE.SHP")
#define SW_CURSOR_FRAME ShapeNumber
#endif
struct SwImage { using type = SwCursorImage WWMouseClass::*; friend type sw_cursor_member(SwImage); };
struct SwFrame { using type = int WWMouseClass::*; friend type sw_cursor_member(SwFrame); };
struct SwHotX { using type = int WWMouseClass::*; friend type sw_cursor_member(SwHotX); };
struct SwHotY { using type = int WWMouseClass::*; friend type sw_cursor_member(SwHotY); };
template struct SwCursorAccess<SwImage, &WWMouseClass::SW_CURSOR_IMAGE>;
template struct SwCursorAccess<SwFrame, &WWMouseClass::SW_CURSOR_FRAME>;
template struct SwCursorAccess<SwHotX, &WWMouseClass::MouseXHot>;
template struct SwCursorAccess<SwHotY, &WWMouseClass::MouseYHot>;
#undef SW_CURSOR_IMAGE
#undef SW_CURSOR_FRAME
} // namespace

extern "C" bool ra2_switch_cursor(ra2switch::NativeCursor *out, bool arrow, bool system_shown)
{
    constexpr int size = ra2switch::NativeCursor::size;
    if (MouseCursor == NULL || MouseDrawer == NULL)
        return false;
    const bool captured = MouseCursor->Is_Captured();
    if (captured ? MouseCursor->Is_Hidden() : !system_shown)
        return false;
    arrow |= !captured;
    // WinMain creates the only cursor object, and it is of this class.
    WWMouseClass &mouse = *static_cast<WWMouseClass *>(MouseCursor);
    SwCursorImage image = mouse.*sw_cursor_member(SwImage{});
    if (image == NULL) {
        // The first menus: the games ask for their cursor before the archive
        // with it is open, and Windows draws its own arrow until a mission.
        static SwCursorImage arrows = NULL;
        if (arrows == NULL)
            arrows = SW_CURSOR_FILE;
        if ((image = arrows) == NULL)
            return false;
        arrow = true;
    }
#undef SW_CURSOR_FILE
    const int frame = arrow ? 0 : mouse.*sw_cursor_member(SwFrame{});
    const int hot_x = arrow ? 0 : mouse.*sw_cursor_member(SwHotX{});
    const int hot_y = arrow ? 0 : mouse.*sw_cursor_member(SwHotY{});
    static SwCursorImage last_image = NULL;
    static int last_frame = -1, last_x = 0, last_y = 0;
    if (out->serial && image == last_image && frame == last_frame && hot_x == last_x && hot_y == last_y)
        return true;
    last_image = image;
    last_frame = frame;
    last_x = hot_x;
    last_y = hot_y;
#ifdef SWITCH_YR_CURSOR
    Rect rect = image->GetFrameBounds(frame);
    unsigned char const *data = image->GetPixels(frame);
#else
    Rect rect = image->Get_Rect(frame);
    unsigned char const *data = (unsigned char const *)image->Get_Data(frame);
#endif
    if (data == NULL || rect.Width <= 0 || rect.Height <= 0 || rect.Width > size - 2 || rect.Height > size - 2)
        return true; // Keep showing the previous picture
    // One clear texel on every side carries the outline.
    uint32_t *pixels = out->pixels;
    for (int i = 0; i < size * size; ++i)
        pixels[i] = 0;
    for (int y = 0; y < rect.Height; ++y)
        for (int x = 0; x < rect.Width; ++x) {
            int index = data[y * rect.Width + x];
            if (!index)
                continue;
            unsigned rgb = MouseDrawer->Convert_Pixel(index);
            unsigned r = rgb >> 11 & 31, g = rgb >> 5 & 63, b = rgb & 31;
            pixels[(y + 1) * size + x + 1] = 0xFF000000u | (b << 3 | b >> 2) << 16 | (g << 2 | g >> 4) << 8 | (r << 3 | r >> 2);
        }
    // The art is made for a monitor at arm's length: thin green marks vanish
    // on grass. A dark rim separates it from any terrain.
    constexpr uint32_t rim = 0xD0000000u;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            if (pixels[y * size + x])
                continue;
            bool beside = false;
            for (int j = y - 1; j <= y + 1 && !beside; ++j)
                for (int i = x - 1; i <= x + 1 && !beside; ++i)
                    beside = i >= 0 && j >= 0 && i < size && j < size && pixels[j * size + i] >> 24 == 0xFF;
            if (beside)
                pixels[y * size + x] = rim;
        }
    out->hot_x = hot_x - rect.X + 1;
    out->hot_y = hot_y - rect.Y + 1;
    if (!++out->serial)
        out->serial = 1;
    return true;
}

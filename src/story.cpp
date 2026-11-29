// =====================================================================
//  NEON PALMS - story.cpp
//  Story mode: the two leads, their missions and the story tab.
// =====================================================================

static void story_tab_draw(float x0, float y0, float w, float h) {
    float s = g_ui.scale;
    ui_rect(x0, y0, w, h, CA(10, 10, 22, 160));
    ui_text(x0 + 60 * s, y0 + 90 * s, 40 * s, "STORY", CA(255, 255, 255, 255), ALIGN_LEFT, 0, 0.1f);
}

#ifndef BOOK_UI_THEME_H
#define BOOK_UI_THEME_H

#include "imgui.h"

namespace book_ui {
inline ImVec4 color(unsigned rgb) {
	return ImVec4((rgb >> 16) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, 1.f);
}

inline const ImVec4 canvas = color(0x17151F), panel = color(0x211E2B), field = color(0x30283E),
	outline = color(0x9788AD), divider = color(0x4F465F), ink = color(0xFAF6FF), muted = color(0xBFB5CE),
	accent = color(0xBD9AF4), accent_hover = color(0xD1B4FF), accent_pressed = color(0xAC85EB),
	accent_ink = color(0x1B1228), focus = color(0xE8D8FF);

inline void apply_controls(float scale) {
	ImGuiStyle &style = ImGui::GetStyle();
	style.FrameBorderSize = scale;
	style.GrabMinSize = 18.f * scale;
	style.DisabledAlpha = 0.50f;
	ImVec4 *c = style.Colors;
	c[ImGuiCol_Text] = ink;
	c[ImGuiCol_TextDisabled] = muted;
	c[ImGuiCol_TextLink] = accent_hover;
	c[ImGuiCol_WindowBg] = canvas;
	c[ImGuiCol_PopupBg] = panel;
	c[ImGuiCol_Border] = outline;
	c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
	c[ImGuiCol_FrameBg] = field;
	c[ImGuiCol_FrameBgHovered] = color(0x423451);
	c[ImGuiCol_FrameBgActive] = color(0x514066);
	c[ImGuiCol_Button] = color(0x433953);
	c[ImGuiCol_ButtonHovered] = color(0x59486E);
	c[ImGuiCol_ButtonActive] = color(0x695387);
	c[ImGuiCol_Header] = color(0x493B60);
	c[ImGuiCol_HeaderHovered] = color(0x604B80);
	c[ImGuiCol_HeaderActive] = color(0x705492);
	c[ImGuiCol_CheckboxSelectedBg] = color(0x513A73);
	c[ImGuiCol_CheckMark] = accent_hover;
	c[ImGuiCol_SliderGrab] = color(0x7F61AF);
	c[ImGuiCol_SliderGrabActive] = color(0x8869BC);
	c[ImGuiCol_NavCursor] = focus;
	c[ImGuiCol_InputTextCursor] = focus;
	c[ImGuiCol_TextSelectedBg] = ImVec4(accent.x, accent.y, accent.z, 0.40f);
	c[ImGuiCol_Separator] = c[ImGuiCol_TableBorderLight] = c[ImGuiCol_TableBorderStrong] = divider;
	c[ImGuiCol_SeparatorHovered] = outline;
	c[ImGuiCol_SeparatorActive] = accent;
	c[ImGuiCol_ScrollbarBg] = canvas;
	c[ImGuiCol_ScrollbarGrab] = color(0x665973);
	c[ImGuiCol_ScrollbarGrabHovered] = outline;
	c[ImGuiCol_ScrollbarGrabActive] = accent;
	c[ImGuiCol_PlotHistogram] = accent;
	c[ImGuiCol_ResizeGrip] = c[ImGuiCol_Button];
	c[ImGuiCol_ResizeGripHovered] = outline;
	c[ImGuiCol_ResizeGripActive] = accent;
}
}

#endif

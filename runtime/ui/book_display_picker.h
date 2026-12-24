#ifndef BOOK_DISPLAY_PICKER_H
#define BOOK_DISPLAY_PICKER_H

#include "book_launch_display.h"
#include "imgui.h"

inline bool book_display_picker(int &mode) {
	bool native = mode == BOOK_DISPLAY_NATIVE;
	bool changed = ImGui::Checkbox("Match native display", &native);
	if (changed) mode = native ? BOOK_DISPLAY_NATIVE : BOOK_DISPLAY_FIRST_CUSTOM;

	ImGui::BeginDisabled(native);
	ImGui::SetNextItemWidth(-1);
	const char *label = native ? "Custom resolution" : book_displays[mode].label;
	if (ImGui::BeginCombo("##output_resolution", label)) {
		for (int i = BOOK_DISPLAY_FIRST_CUSTOM; i < BOOK_DISPLAY_COUNT; i++) {
			const bool selected = mode == i;
			if (ImGui::Selectable(book_displays[i].label, selected) && !selected) {
				mode = i;
				changed = true;
			}
			if (selected) ImGui::SetItemDefaultFocus();
		}
		ImGui::EndCombo();
	}
	ImGui::EndDisabled();
	return changed;
}

#endif

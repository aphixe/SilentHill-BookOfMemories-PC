        begin_card("archives");
        heading("2.  Private game archives");
        path_row("##archives", g_firmware, sizeof g_firmware, 1, bw);
        ImGui::SameLine();
        if (ImGui::Button("Browse...##archives", ImVec2(bw, 0))) {
            auto path = plat::pick_folder("Choose the folder containing the Mac private ZIPs");
            if (!path.empty()) snprintf(g_firmware,sizeof g_firmware,"%s",path.c_str());
        }
        dim("Keep the ZIPs intact. Each game archive includes the required firmware modules.");
        end_card();
    }
    begin_card("region");
    heading("3.  Game region");
    if (ImGui::RadioButton("US  PCSE00011", !mac_eu)) mac_eu = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Europe  PCSB00115", mac_eu)) mac_eu = true;
    end_card();
    begin_card("extras");
    heading("4.  Update and Expansion Pack");
    ImGui::Checkbox("Use update 1.01", &mac_patch);
    if (!mac_patch) mac_expansion = false;
    ImGui::BeginDisabled(!mac_patch);
    ImGui::Checkbox("Expansion Pack (requires 1.01)", &mac_expansion);
    ImGui::EndDisabled();
    bool archives_ok = true;
    for (int i=0; i <= int(mac_expansion); ++i) {
        auto file = mac_archive(P(g_firmware),mac_eu,mac_patch,i!=0);
        std::error_code ec;
        bool found = g_firmware[0] && fs::is_regular_file(file,ec);
        dot_text(found ? GOOD : BAD, (found ? "Found " : "Missing ") + S(file.filename()));
        archives_ok &= found;
    }
    end_card();
    Extras extras{mac_patch ? "101" : "", mac_expansion ? "yes" : "", "", ""};
    snprintf(g_game_path,sizeof g_game_path,"%s",mac_eu ? "EU" : "US");

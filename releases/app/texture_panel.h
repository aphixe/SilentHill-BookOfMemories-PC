#include <future>
static bool begin_card(const char *);
static void end_card();
static void dim(const char *);
static void heading(const char *);
static std::future<int> texture_job;
static std::mutex texture_lock;
static std::string texture_message;
static bool texture_busy() { return texture_job.valid(); }
static void texture_report(const std::string &s) {
    std::lock_guard<std::mutex> lock(texture_lock);
    texture_message = s;
}
static void texture_download_button() {
    if (ImGui::Button("Full HD v3 (4.50 GB)"))
        plat::open_url("https://drive.google.com/file/d/1wR-VYGb5KDVeU9MXKT8hyoW8MmasvIbW/view?usp=sharing");
    if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize("Full HD v3 (4.50 GB)Update Pack 1 (23.4 MB)").x + 4 * ImGui::GetStyle().FramePadding.x + ImGui::GetStyle().ItemSpacing.x)
        ImGui::SameLine();
    if (ImGui::Button("Update Pack 1 (23.4 MB)"))
        plat::open_url("https://drive.google.com/file/d/12aN_K0zroBCRJzBc0-QFr0jzjO_5VxFx/view?usp=sharing");
    dim("Choose Full for a new install or Update Pack 1 for an earlier HD pack.");
}
static void texture_panel() {
    const fs::path root = g_root, home = root / "Textures", flag = home / "enabled";
    begin_card("texture_packs");
    heading("Artwork");
    std::error_code ec;
    if (texture_busy() && texture_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            if (!texture_job.get() && !std::ofstream(flag)) texture_report("Installed. Could not enable HD artwork.");
        } catch (...) { texture_report("Import failed. Check the ZIP and available disk space."); }
    }
    bool ready = fs::exists(home / "Current" / "ready",ec);
    bool enabled = ready && fs::exists(flag,ec);
    ImGui::BeginDisabled(!ready || texture_busy());
    if (ImGui::Checkbox("High-resolution textures", &enabled)) {
        if (enabled) { if (!std::ofstream(flag)) texture_report("Could not save artwork preference."); }
        else { fs::remove(flag,ec); if(ec) texture_report("Could not save artwork preference."); }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    dim(enabled ? "HD on next launch" : "Original artwork");
    if (ImGui::Button(ready ? "Add texture ZIP..." : "Import texture ZIP...")) {
        auto file = plat::pick_file("Import texture pack","Texture pack (*.zip)","*.zip");
        if (!file.empty()) {
            texture_report("Opening texture pack...");
            texture_job = std::async(std::launch::async,[root,home,file] {
                auto tools = plat::tool_paths(S(home));
                plat::Env env = {{"PATH",tools.path},{"PYTHONHOME",""},{"PYTHONPATH",""},{"PYTHONUTF8","1"}};
                texture_report("Checking pack...");
                int rc = plat::run_tool({tools.python,"-E","-s","-B","-X","utf8",S(home/"textures.py"),S(root),file},
                    S(home),env,texture_report);
                if (rc<0) texture_report("Run the HD setup to install texture support.");
                return rc;
            });
        }
    }
    texture_download_button();
    dim("Compact storage. Add more ZIPs anytime. New packs replace matching textures only.");
    { std::lock_guard<std::mutex> lock(texture_lock);
      if (!texture_message.empty()) ImGui::TextWrapped("%s",texture_message.c_str()); }
    end_card();
}

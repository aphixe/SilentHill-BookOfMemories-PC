// The shared setup window supplies the destination, display and progress UI.
static bool mac_eu = false, mac_patch = true, mac_expansion = false;
static fs::path mac_archive(const fs::path &dir, bool eu, bool patch, bool expansion) {
    return dir / (std::string("Mac-") + (eu ? "EU-" : "US-") +
        (expansion ? "Expansion-101" : patch ? "101" : "100") + "-private.zip");
}
static void mac_install(Job &j) {
    auto app = P(plat::exe_path());
    auto script = app / "Contents/Resources/source/releases/mac/install.py";
    auto tools = plat::tool_paths("");
    int compiled = 0;
    int rc = plat::run_tool({tools.python, "-B", "-u", S(script), j.firmware, S(j.target),
        j.game, j.extras.patch.empty() ? "100" : "101", j.extras.dlc.empty() ? "0" : "1", S(app)},
        S(j.target), {{"PATH",tools.path},{"PYTHONPATH",""},{"PYTHONHOME",""}},
        [&](const std::string &line) {
            if (line.size()==6 && line.substr(0,5)=="STEP " && line[5]>='0' && line[5]<='5') {
                j.step = line[5]-'0';
                j.part = -1;
            } else if (j.step == S_COMPILE && line.find("clang ")!=std::string::npos)
                j.part = std::min(0.95f, float(++compiled)/COMPILE_JOBS);
            j.say(line);
        });
    if (j.cancelled) return;
    if (rc) { j.fail("Build failed. Check setup.log, Python 3.11+ and Apple Command Line Tools."); return; }
    if (j.display >= 0 && !save_display(j.target,j.display)) { j.fail("Could not save display preference."); return; }
    j.say("Portable installation ready.");
    j.done = true;
}

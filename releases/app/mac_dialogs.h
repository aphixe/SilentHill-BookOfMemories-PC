// Included by the POSIX SDL backend when built as Objective-C++.
std::string exe_path() { return NSBundle.mainBundle.bundlePath.fileSystemRepresentation; }
static std::string choose(const char *title, bool folder) {
    @autoreleasepool {
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.title = [NSString stringWithUTF8String:title];
        panel.canChooseFiles = !folder;
        panel.canChooseDirectories = folder;
        panel.canCreateDirectories = folder;
        if ([panel runModal] == NSModalResponseOK) return panel.URL.fileSystemRepresentation;
        return {};
    }
}
std::string pick_file(const char *title, const char *, const char *) { return choose(title,false); }
std::string pick_folder(const char *title) { return choose(title,true); }
std::string pick_save(const char *title, const char *name, const char *, const char *) {
    @autoreleasepool {
        NSSavePanel *panel = [NSSavePanel savePanel];
        panel.title = [NSString stringWithUTF8String:title];
        panel.nameFieldStringValue = [NSString stringWithUTF8String:name];
        if ([panel runModal] == NSModalResponseOK) return panel.URL.fileSystemRepresentation;
        return {};
    }
}
bool has_file_dialogs() { return true; }
void open_folder(const std::string &path) {
    [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]]];
}
void open_url(const char *url) {
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:[NSString stringWithUTF8String:url]]];
}

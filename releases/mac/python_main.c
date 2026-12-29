// All setup subprocesses use the interpreter and module paths inside this app.
#include <Python.h>
#include <mach-o/dyld.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static void check(PyStatus status) {
    if (PyStatus_Exception(status)) Py_ExitStatusException(status);
}

int main(int argc, char **argv) {
    char raw[PATH_MAX], exe[PATH_MAX], root[PATH_MAX], path[PATH_MAX];
    uint32_t size = sizeof raw;
    if (_NSGetExecutablePath(raw, &size) || !realpath(raw, exe)) return 2;
    strcpy(root, exe);
    *strrchr(root, '/') = 0;
    *strrchr(root, '/') = 0;
    PyConfig config;
    PyConfig_InitIsolatedConfig(&config);
    config.parse_argv = 1;
    config.write_bytecode = 0;
    config.site_import = 0;
    config.buffered_stdio = 0;
    check(PyConfig_SetBytesString(&config, &config.executable, exe));
    check(PyConfig_SetBytesString(&config, &config.home, root));
    check(PyConfig_SetBytesArgv(&config, argc, argv));
    config.module_search_paths_set = 1;
    const char *dirs[] = {"python.zip", "extensions", "source/vendor",
                          "source/releases", "source/pipeline", "source/recompiler", NULL};
    for (int i = 0; dirs[i]; ++i) {
        if (snprintf(path, sizeof path, "%s/Resources/%s", root, dirs[i]) >= sizeof path) return 2;
        wchar_t *wide = Py_DecodeLocale(path, NULL);
        if (!wide) return 2;
        check(PyWideStringList_Append(&config.module_search_paths, wide));
        PyMem_RawFree(wide);
    }
    check(Py_InitializeFromConfig(&config));
    PyConfig_Clear(&config);
    return Py_RunMain();
}

// Silent Hill: Book of Memories for PC: the setup program and launcher, in one exe.
//
// The exe a player downloads carries the build tools and this port's source as a payload after the program (see releases/build_app.py).
// Setup unpacks them, builds the game from the player's own firmware and game files, and leaves a portable folder:
//     <folder>/Silent Hill Book of Memories.exe     this same program without the payload
//     <folder>/Game                                 the built game
//     <folder>/Saves                                saves only, so this folder alone can be synced
//     <folder>/Save Backups                         what Import replaced
// Nothing here is Windows-specific but platform_win32.cpp.
#include <algorithm>
#include <cfloat>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include <vector>
#include <zlib.h>
#include "imgui.h"
#include "region_check.h"
#include "platform.h"
#include "../../runtime/ui/book_display_picker.h"
#include "../../runtime/ui/book_ui_theme.h"

namespace fs = std::filesystem;
#include "rooms.h"
static std::unique_ptr<rooms::Room> room;
static bool host_lan=true;
static bool begin_room(int count,const std::string &code,std::string &error){
    try{
        auto next=std::make_unique<rooms::Room>();
        next->start(count,code,host_lan);
        room=std::move(next);
        return true;
    }catch(const std::exception &e){error=e.what();return false;}
}
extern const char *const APP_TITLE = "Silent Hill: Book of Memories";
#ifndef APP_VERSION
#define APP_VERSION "dev"
#endif
static const char *const US_ID = "PCSE00011", *const EU_ID = "PCSB00115";
#ifdef _WIN32
static const char *const LAUNCHER_NAME = "Silent Hill Book of Memories.exe";
#else
static const char *const LAUNCHER_NAME = "Silent Hill Book of Memories";
#endif
static const char *const DEFAULT_FOLDER = "Silent Hill Book of Memories";
static const char *const REPO_URL = "https://github.com/aphixe/SilentHill-BookOfMemories-PC";
static const uint64_t NEEDED_BYTES = 5ull << 30;
static const uint64_t PATCH_BYTES = 3ull << 30; // allow room for a merged copy on drives without hard links

static fs::path P(const std::string &s) { return fs::u8path(s); }
static std::string S(const fs::path &p) { return p.u8string(); }

// ---- payload: [program][deflated files][deflated index][footer]
struct Footer { char magic[8]; uint64_t data_off, index_off, index_csize, index_usize; };
struct Entry { std::string path; uint64_t off, csize, usize; uint8_t mode; };   // mode: 0 a file, 1 a program, 2 a symbolic link, whose target is its content
static const char PAYLOAD_MAGIC[8] = {'S', 'H', 'B', 'M', 'P', 'A', 'K', '1'};

static bool inflate_raw(const void *in, size_t in_n, void *out, size_t out_n) {
	z_stream z = {};
	if (inflateInit2(&z, -15) != Z_OK) return false;
	z.next_in = (Bytef *)in; z.avail_in = (uInt)in_n;
	z.next_out = (Bytef *)out; z.avail_out = (uInt)out_n;
	int r = inflate(&z, Z_FINISH);
	bool ok = r == Z_STREAM_END && z.total_out == out_n;
	inflateEnd(&z);
	return ok;
}
static bool read_footer(const std::string &exe, Footer *f) {
	std::ifstream in(P(exe), std::ios::binary);
	in.seekg(-(std::streamoff)sizeof *f, std::ios::end);
	in.read((char *)f, sizeof *f);
	return in && !memcmp(f->magic, PAYLOAD_MAGIC, 8);
}
static bool read_index(const std::string &exe, const Footer &f, std::vector<Entry> *out) {
	std::ifstream in(P(exe), std::ios::binary);
	std::vector<char> c(f.index_csize), u(f.index_usize);
	in.seekg((std::streamoff)f.index_off);
	in.read(c.data(), c.size());
	if (!in || !inflate_raw(c.data(), c.size(), u.data(), u.size())) return false;
	for (size_t i = 0; i + 2 <= u.size();) {
		uint16_t n; memcpy(&n, &u[i], 2); i += 2;
		Entry e;
		e.path.assign(&u[i], n); i += n;
		memcpy(&e.off, &u[i], 8); memcpy(&e.csize, &u[i + 8], 8); memcpy(&e.usize, &u[i + 16], 8); e.mode = (uint8_t)u[i + 24]; i += 25;
		out->push_back(std::move(e));
	}
	return true;
}

// ---- zip, for saves
static bool read_all(const fs::path &p, std::vector<unsigned char> *out) {
	std::ifstream in(p, std::ios::binary);
	if (!in) return false;
	out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	return true;
}
static void put16(std::vector<unsigned char> &v, unsigned x) { v.push_back(x & 255); v.push_back(x >> 8 & 255); }
static void put32(std::vector<unsigned char> &v, uint32_t x) { put16(v, x & 0xffff); put16(v, x >> 16); }
static uint32_t get16(const unsigned char *p) { return p[0] | p[1] << 8; }
static uint32_t get32(const unsigned char *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

static bool is_sync_or_note(const std::string &name) {   // what is the sync tool's or ours, never part of a save
	return name.rfind(".st", 0) == 0 || name.rfind(".syncthing.", 0) == 0 || name.find(".sync-conflict-") != std::string::npos || name == "ABOUT SAVES.txt";
}
static std::vector<fs::path> save_files(const fs::path &dir) {
	std::vector<fs::path> out;
	std::error_code ec;
	for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
		std::string name = S(it->path().filename());
		if (is_sync_or_note(name)) { if (it->is_directory(ec)) it.disable_recursion_pending(); continue; }
		if (it->is_regular_file(ec)) out.push_back(it->path());
	}
	return out;
}
static bool zip_folder(const fs::path &dir, const fs::path &zip_path, std::string *err) {
	std::vector<unsigned char> body, central;
	unsigned count = 0;
	for (auto &file : save_files(dir)) {
		std::vector<unsigned char> raw;
		if (!read_all(file, &raw)) { *err = "Could not read " + S(file); return false; }
		std::string name = S(fs::relative(file, dir));
		std::replace(name.begin(), name.end(), '\\', '/');
		uLong crc = crc32(0, raw.data(), (uInt)raw.size());
		std::vector<unsigned char> c(compressBound((uLong)raw.size()) + 64);
		z_stream z = {};
		deflateInit2(&z, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
		z.next_in = raw.data(); z.avail_in = (uInt)raw.size();
		z.next_out = c.data(); z.avail_out = (uInt)c.size();
		deflate(&z, Z_FINISH);
		uint32_t csize = (uint32_t)z.total_out;
		deflateEnd(&z);
		uint32_t off = (uint32_t)body.size();
		std::error_code ec;
		time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
		tm *lt = localtime(&t);
		unsigned dtime = lt->tm_hour << 11 | lt->tm_min << 5 | lt->tm_sec / 2, ddate = (lt->tm_year - 80) << 9 | (lt->tm_mon + 1) << 5 | lt->tm_mday;
		auto common = [&](std::vector<unsigned char> &v) {
			put16(v, 20); put16(v, 0x0800); put16(v, 8); put16(v, dtime); put16(v, ddate);
			put32(v, (uint32_t)crc); put32(v, csize); put32(v, (uint32_t)raw.size()); put16(v, (unsigned)name.size()); put16(v, 0);
		};
		put32(body, 0x04034b50); common(body);
		body.insert(body.end(), name.begin(), name.end());
		body.insert(body.end(), c.begin(), c.begin() + csize);
		put32(central, 0x02014b50); put16(central, 20); common(central);
		put16(central, 0); put16(central, 0); put16(central, 0); put32(central, 0); put32(central, off);
		central.insert(central.end(), name.begin(), name.end());
		count++;
	}
	if (!count) { *err = "There are no saves to export yet."; return false; }
	std::vector<unsigned char> end;
	put32(end, 0x06054b50); put16(end, 0); put16(end, 0); put16(end, count); put16(end, count);
	put32(end, (uint32_t)central.size()); put32(end, (uint32_t)body.size()); put16(end, 0);
	std::ofstream out(zip_path, std::ios::binary);
	out.write((char *)body.data(), body.size());
	out.write((char *)central.data(), central.size());
	out.write((char *)end.data(), end.size());
	if (!out) { *err = "Could not write " + S(zip_path); return false; }
	return true;
}
// a name from a zip, only if it stays inside the folder
static bool safe_name(const std::string &n) {
	if (n.empty() || n[0] == '/' || n[0] == '\\' || n.find(':') != std::string::npos) return false;
	std::string part;
	for (size_t i = 0; i <= n.size(); i++) {
		if (i == n.size() || n[i] == '/' || n[i] == '\\') { if (part == "..") return false; part.clear(); }
		else part += n[i];
	}
	return true;
}
static bool unzip_to(const fs::path &zip_path, const fs::path &dir, std::string *err) {
	std::vector<unsigned char> z;
	if (!read_all(zip_path, &z) || z.size() < 22) { *err = "That file could not be read as a zip."; return false; }
	size_t e = z.size() - 22;
	while (e > 0 && get32(&z[e]) != 0x06054b50) e--;
	if (get32(&z[e]) != 0x06054b50) { *err = "That file could not be read as a zip."; return false; }
	unsigned count = get16(&z[e + 10]);
	size_t p = get32(&z[e + 16]);
	for (unsigned i = 0; i < count; i++) {
		if (p + 46 > z.size() || get32(&z[p]) != 0x02014b50) { *err = "That zip is damaged."; return false; }
		unsigned method = get16(&z[p + 10]), nlen = get16(&z[p + 28]), xlen = get16(&z[p + 30]), clen = get16(&z[p + 32]);
		uint32_t csize = get32(&z[p + 20]), usize = get32(&z[p + 24]), crc = get32(&z[p + 16]), lo = get32(&z[p + 42]);
		if (p + 46 + nlen > z.size()) { *err = "That zip is damaged."; return false; }
		std::string name((char *)&z[p + 46], nlen);
		p += 46 + nlen + xlen + clen;
		if (!name.empty() && (name.back() == '/' || name.back() == '\\')) continue;
		if (!safe_name(name)) { *err = "That zip holds an unsafe file name, so nothing was imported."; return false; }
		if (usize > (64u << 20) || lo + 30 > z.size()) { *err = "That zip is too large to be a save."; return false; }
		size_t data = (size_t)lo + 30 + get16(&z[lo + 26]) + get16(&z[lo + 28]);
		if (data + csize > z.size() || (method != 0 && method != 8)) { *err = "That zip is damaged or uses an unknown format."; return false; }
		std::vector<unsigned char> out(usize);
		if (method == 0) { if (csize != usize) { *err = "That zip is damaged."; return false; } if (usize) memcpy(out.data(), &z[data], usize); }
		else if (usize && !inflate_raw(&z[data], csize, out.data(), usize)) { *err = "That zip is damaged."; return false; }
		if (crc32(0, out.data(), (uInt)usize) != crc) { *err = "That zip is damaged."; return false; }
		fs::path target = dir / P(name);
		std::error_code ec;
		fs::create_directories(target.parent_path(), ec);
		std::ofstream f(target, std::ios::binary);
		f.write((char *)out.data(), out.size());
		if (!f) { *err = "Could not write " + S(target); return false; }
	}
	return true;
}
static std::string stamp(const char *fmt) {
	time_t t = time(0);
	char b[64];
	strftime(b, sizeof b, fmt, localtime(&t));
	return b;
}
// is there a save in here? data0000.bin and .slot0 are what the game writes
static bool looks_like_saves(const fs::path &dir) {
	for (auto &f : save_files(dir)) {
		std::string n = S(f.filename());
		if (n.rfind("data", 0) == 0 || n.rfind(".slot", 0) == 0) return true;
	}
	return false;
}
// saves: <root>/Saves. source: a zip or a folder. The old saves go to Save Backups first, and the sync tool's own files stay.
static bool import_saves(const fs::path &root, const fs::path &source, std::string *msg) {
	std::error_code ec;
	fs::path saves = root / "Saves", tmp = root / "Saves.import";
	fs::remove_all(tmp, ec);
	fs::create_directories(tmp, ec);
	bool ok = true;
	if (fs::is_directory(source, ec)) {
		// (a folder may be a Saves folder, or an older install's savedata0 under fs: take either)
		fs::path from = source;
		if (!looks_like_saves(from) && fs::is_directory(from / "savedata0", ec)) from = from / "savedata0";
		for (auto &f : save_files(from)) {
			fs::path to = tmp / fs::relative(f, from);
			fs::create_directories(to.parent_path(), ec);
			fs::copy_file(f, to, fs::copy_options::overwrite_existing, ec);
			if (ec) { *msg = "Could not copy " + S(f); ok = false; break; }
		}
	} else ok = unzip_to(source, tmp, msg);
	if (ok && !looks_like_saves(tmp)) { *msg = "No saves were found there, so nothing changed."; ok = false; }
	if (!ok) { fs::remove_all(tmp, ec); return false; }

	auto old = save_files(saves);
	if (!old.empty()) {
		fs::path backup = root / "Save Backups" / stamp("%Y-%m-%d %H-%M-%S");
		for (auto &f : old) {
			fs::path to = backup / fs::relative(f, saves);
			fs::create_directories(to.parent_path(), ec);
			fs::copy_file(f, to, fs::copy_options::overwrite_existing, ec);
			if (ec) { *msg = "Could not back up your current saves, so nothing changed."; fs::remove_all(tmp, ec); return false; }
		}
		for (auto &f : old) fs::remove(f, ec);
	}
	fs::create_directories(saves, ec);
	for (auto &f : save_files(tmp)) {
		fs::path to = saves / fs::relative(f, tmp);
		fs::create_directories(to.parent_path(), ec);
		fs::copy_file(f, to, fs::copy_options::overwrite_existing, ec);
		if (ec) { *msg = "Could not write " + S(to) + ". Your old saves are in Save Backups."; fs::remove_all(tmp, ec); return false; }
	}
	fs::remove_all(tmp, ec);
	*msg = old.empty() ? "Saves imported." : "Saves imported. The old ones are in Save Backups.";
	return true;
}

// ---- what the player points at
struct Check { bool ok; std::string text; };
#ifdef __APPLE__
static Check check_base_license(const std::string &path, const std::string &title) {
    std::error_code ec;
    if (path.empty() || !fs::is_regular_file(P(path), ec))
        return {false, "Choose your own base game license file (.rif or work.bin)."};
    const auto size = fs::file_size(P(path), ec);
    if (ec || (size != 512 && size != 1024))
        return {false, "Choose a Vita base game license file (.rif or work.bin)."};
    if (!title.empty()) {
        std::ifstream input(P(path), std::ios::binary);
        char content_id[48];
        input.seekg(16);
        if (!input.read(content_id, sizeof content_id))
            return {false, "Could not read the selected base game license."};
        std::string expected = (title == EU_ID ? "EP0101-" : "UP0101-") + title + "_00-SILENTHILLBOOKOM";
        expected.resize(sizeof content_id, '\0');
        if (memcmp(content_id, expected.data(), sizeof content_id) != 0)
            return {false, "The base game license does not match the selected game region."};
    }
    return {true, "Base game license selected"};
}
#endif

static Check check_firmware(const std::string &s) {
#ifdef __APPLE__
    std::error_code ec;
    const auto folder = P(s);
    if (s.empty() || !fs::is_directory(folder, ec))
        return {false, "Choose an extracted Vita firmware folder containing os0 and vs0."};
    for (const char *name : {"os0/us/libgpu_es4.suprx", "os0/us/libgxm_es4.suprx", "vs0/sys/external/libscemp4.suprx"}) {
        const auto module = folder / name;
        auto elf = module;
        elf += ".elf";
        bool valid = false;
        for (const auto &file : {elf, module}) {
            if (!fs::is_regular_file(file, ec)) continue;
            std::ifstream input(file, std::ios::binary);
            char header[52];
            if (input.read(header, sizeof header) && memcmp(header, "\x7f" "ELF\x01\x01\x01", 7) == 0
                && header[18] == 40 && header[19] == 0) {
                valid = true;
                break;
            }
        }
        if (!valid) return {false, std::string("Firmware folder needs ") + name + " as a 32-bit ARM ELF module."};
    }
    return {true, "Firmware found. Setup will prepare the required modules."};
#else
	if (s.empty()) return {false, "Choose Sony's firmware update file, or a Vita3K folder with the firmware installed."};
	std::error_code ec;
	fs::path p = P(s);
	if (fs::is_regular_file(p, ec)) {
		std::ifstream in(p, std::ios::binary);
		char magic[5] = {};
		in.read(magic, 5);
		if (memcmp(magic, "SCEUF", 5)) return {false, "That file is not a Vita firmware update file (PUP)."};
		return {true, "Sony firmware update file"};
	}
	if (fs::is_directory(p / "os0" / "us", ec) && fs::is_directory(p / "vs0" / "sys" / "external", ec)) return {true, "Vita3K folder with firmware"};
	return {false, "That folder has no os0 and vs0 folders. In Vita3K, install the firmware first, then choose the folder holding them."};
#endif
}

#ifdef __APPLE__
static fs::path project_nativ_library() {
    const char *home = std::getenv("HOME");
    if (!home || !P(home).is_absolute()) return {};
    return P(home) / "Library/Application Support/ProjectNativ/Nativ/library";
}

static std::string find_nativ_firmware() {
    const auto root = project_nativ_library();
    if (root.empty()) return {};
    const auto library = root / "firmware";
    if (check_firmware(S(library)).ok) return S(library);

    std::string latest;
    std::pair<unsigned, unsigned> latest_version{};
    std::error_code ec;
    for (fs::directory_iterator it(library, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = S(it->path().filename());
        std::pair<unsigned, unsigned> version;
        char extra;
        if (sscanf(name.c_str(), "%u.%u%c", &version.first, &version.second, &extra) != 2)
            continue;
        if ((!latest.empty() && version <= latest_version) || !check_firmware(S(it->path())).ok)
            continue;
        latest = S(it->path());
        latest_version = version;
    }
    return latest;
}
#endif

static bool game_executable(const fs::path &p, std::error_code &ec) {
#ifdef __APPLE__
    if (fs::is_regular_file(p / "eboot.bin.elf",ec)) return true;
#endif
    return fs::is_regular_file(p / "eboot.bin",ec);
}
static std::string game_root(const std::string &s) {
	if (s.empty()) return {};
	std::error_code ec;
	fs::path p = P(s);
	if (game_executable(p, ec)) return s;
	std::string found;
	for (auto id : {US_ID, EU_ID}) for (auto dir : {p / id, p / id / "app0"}) {
		if (!game_executable(dir, ec)) continue;
		if (!found.empty()) return {};
		found = S(dir);
	}
	if (found.empty() && game_executable(p / "app0", ec)) return S(p / "app0");
	return found;
}
static std::string base_title(const std::string &s) {
	auto r = game_root(s);
	if (r.empty()) return {};
	region::Header h(P(r) / "sce_sys" / "param.sfo", 65536);
	auto id = h.field("TITLE_ID"), ver = h.field("APP_VER");
	if ((id != US_ID && id != EU_ID) || h.field("CATEGORY") != "gd" ||
	    (ver != "01.00" && ver != "1.00") ||
	    h.field("CONTENT_ID") != std::string(id == US_ID ? "UP0101-" : "EP0101-") + id + "_00-SILENTHILLBOOKOM") return {};
	return id;
}
static Check check_game(const std::string &s) {
	auto id = base_title(s);
#ifdef __APPLE__
    if (id.empty())
        return {false, "Choose a prepared US or European v1.00 base game backup."};
#else
	if (id.empty()) return {false, "Choose one v1.00 base folder containing eboot.bin and sce_sys: US PCSE00011 or Europe PCSB00115."};
#endif
	std::error_code ec;
#ifdef __APPLE__
    if (!fs::is_regular_file(P(game_root(s))/"eboot.bin.elf",ec))
        return {false,"Choose a prepared base game folder containing eboot.bin.elf."};
#else
    if (id == EU_ID && fs::file_size(P(game_root(s)) / "eboot.bin", ec) != 3807536)
		return {false, "Unexpected EU executable size. Choose the original PCSB00115 v1.00 folder."};
#endif
	return {true, id == EU_ID ? "Europe PCSB00115 v1.00" : "US PCSE00011 v1.00"};
}
static bool installed_at(const fs::path &root) { std::error_code ec; return fs::is_regular_file(root / "Game" / "launch.cfg", ec); }

static int read_display(const fs::path &root) {
	std::ifstream in(root / "Game" / BOOK_DISPLAY_FILE);
	std::string name;
	in >> name;
	return book_display_index(name.c_str());
}

static bool save_display(const fs::path &root, int display) {
	const fs::path path = root / "Game" / BOOK_DISPLAY_FILE;
	fs::path temp = path;
	temp += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
	std::ofstream out(temp, std::ios::trunc);
	out << book_displays[display].name << '\n';
	out.close();
	std::error_code ec;
	if (out) {
		fs::rename(temp, path, ec);
		if (!ec) return true;
	}
	fs::remove(temp, ec);
	return false;
}

struct Extras {
	std::string patch, dlc, license, base_license;
	Check check(bool eu) const {
		std::error_code ec;
		if (!dlc.empty() && patch.empty()) return {false, "The Expansion Pack requires the matching v1.01 update. Choose a patch or clear the DLC field."};
		if (!license.empty() && dlc.empty()) return {false, "Choose the Expansion Pack folder or clear the license field."};
		if (!patch.empty()) {
			auto root = game_root(patch);
			if (root.empty()) return {false, "Select the v1.01 update folder containing eboot.bin."};
		#ifdef __APPLE__
            if (!fs::is_regular_file(P(root)/"eboot.bin.elf",ec))
                return {false,"Choose a prepared update folder containing eboot.bin.elf."};
#endif
            region::Header h(P(root) / "sce_sys/param.sfo", 65536);
			if (h.field("TITLE_ID") != (eu ? EU_ID : US_ID) || h.field("CATEGORY") != "gp" ||
			    (h.field("APP_VER") != "01.01" && h.field("APP_VER") != "1.01"))
				return {false, eu ? "Select the European PCSB00115 v1.01 update." : "Select the US PCSE00011 v1.01 update."};
		}
		if (!dlc.empty()) {
			const auto id = eu ? EU_ID : US_ID;
			const std::string content = std::string(eu ? "EP0101-" : "UP0101-") + id + "_00-SILENTHILLBOOKD1";
			bool found = false;
			auto base = P(dlc);
			for (auto dir : {base, base / "SILENTHILLBOOKD1", base / id / "SILENTHILLBOOKD1",
			                 base / "dlc" / id / "SILENTHILLBOOKD1", base / "addcont" / id / "SILENTHILLBOOKD1",
			                 base / "ux0/addcont" / id / "SILENTHILLBOOKD1"}) {
				if (!fs::is_regular_file(dir / "data.dat", ec)) continue;
#ifdef __APPLE__
                if (fs::file_size(dir/"data.dat",ec)!=13) continue;
                if (dir.filename()=="SILENTHILLBOOKD1" && !fs::exists(dir/"sce_sys/param.sfo",ec)
                    && dir.parent_path().filename()!=(eu ? US_ID : EU_ID)) { found=true; break; }
#endif
				region::Header h(dir / "sce_sys/param.sfo", 65536);
				if (h.field("TITLE_ID") == id && h.field("CATEGORY") == "ac" && h.field("CONTENT_ID") == content) {
					found = true;
					break;
				}
			}
			if (!found) return {false, eu ? "Choose the European PCSB00115 Expansion Pack folder." : "Choose the US PCSE00011 Expansion Pack folder."};
		}
		if (!license.empty() && !fs::is_regular_file(P(license), ec)) return {false, "Choose a DLC license file or clear the field for automatic detection."};
		if (eu) return {true, patch.empty() ? "Europe v1.00 base game" : dlc.empty() ? "Europe v1.01 without DLC" : "Europe v1.01 with the Expansion Pack"};
		return {true, patch.empty() ? "US v1.00 base game" : dlc.empty() ? "US v1.01 without DLC" : "US v1.01 with the Expansion Pack"};
	}
};

#ifdef __APPLE__
struct NativBackup {
    std::string title, game;
    Extras extras;
};

static std::vector<NativBackup> find_nativ_backups() {
    const auto library = project_nativ_library();
    if (library.empty()) return {};
    const auto decrypted = library / "decrypted";
    std::vector<NativBackup> backups;
    for (const char *title : {US_ID, EU_ID}) {
        const auto folder = decrypted / title;
        const auto base = folder / "app0";
        NativBackup backup{title, S(base), {}};
        if (base_title(backup.game) != backup.title || !check_game(backup.game).ok) continue;
        const bool eu = backup.title == EU_ID;
        const auto license_name = std::string(eu ? "EP0101-" : "UP0101-") + title + "_00-SILENTHILLBOOKOM.rif";
        for (const auto &file : {folder / "license.rif", library / "licenses" / license_name,
                                 base / "sce_sys/package/work.bin"}) {
            if (!check_base_license(S(file), title).ok) continue;
            backup.extras.base_license = S(file);
            break;
        }
        backup.extras.patch = S(folder / "patch0");
        if (!backup.extras.check(eu).ok) backup.extras.patch.clear();
        if (!backup.extras.patch.empty()) {
            constexpr auto addon = "SILENTHILLBOOKD1";
            for (const auto &dlc : {folder / "addcont" / addon, folder / "dlc" / addon,
                                    decrypted / "addcont" / title / addon, decrypted / "dlc" / title / addon,
                                    base / "addcont0" / addon}) {
                backup.extras.dlc = S(dlc);
                if (backup.extras.check(eu).ok) break;
                backup.extras.dlc.clear();
            }
        }
        backups.push_back(std::move(backup));
    }
    return backups;
}
#endif

// ---- setup, on its own thread
enum Step { S_UNPACK, S_FIRMWARE, S_DECRYPT, S_RECOMPILE, S_COMPILE, S_FINISH, S_COUNT };
static const char *const STEP_NAME[S_COUNT] = {
#ifdef __APPLE__
    "Checking the build tools", "Preparing your firmware and game files", "Checking the regional build",
#else
    "Unpacking the build tools", "Reading the firmware", "Decrypting your game",
#endif
    "Recompiling the game's code", "Compiling the game", "Making the portable folder"
};
static const float STEP_WEIGHT[S_COUNT] = {0.03f, 0.01f, 0.03f, 0.38f, 0.53f, 0.02f};   // of the whole, as measured
#ifndef __APPLE__
static const int COMPILE_JOBS = 55;
#endif

struct Job {
	std::thread thread;
	std::atomic<int> step{0};
	std::atomic<float> part{-1};   // of this step; below 0: not known
#ifdef __APPLE__
    std::atomic<long long> estimated_total_seconds{0};
#endif
	std::atomic<bool> done{false}, failed{false}, cancelled{false};
	std::mutex m;
	std::vector<std::string> log;
	std::string error;
	std::chrono::steady_clock::time_point started;
	fs::path target;
	std::string firmware, game;
	Extras extras;
	int display = -1;
	bool shortcut = true;
    bool linked = false;
	void say(const std::string &line) {
		std::lock_guard<std::mutex> g(m);
		log.push_back(line);
		if (log.size() > 4000) log.erase(log.begin(), log.begin() + 1000);
		std::ofstream(target / "setup.log", std::ios::app) << line << "\n";
	}
	void fail(const std::string &text) {
		{ std::lock_guard<std::mutex> g(m); error = text; }
		say(text);
		failed = true;
	}
};
static Job *g_job;

#ifdef __APPLE__
// Never write into the signed bundle. Discard staging on failure or cancellation.
struct MacStage {
    fs::path path;
    ~MacStage() {
        std::error_code ec;
        if (!path.empty()) fs::remove_all(path, ec);
    }
};
#endif
static bool unpack(Job &j, const std::string &exe, const Footer &f, const fs::path &dir) {
	std::vector<Entry> entries;
	if (!read_index(exe, f, &entries)) { j.fail("The setup program is damaged. Download it again."); return false; }
	std::error_code ec;
	std::string version = std::to_string(f.index_off);   // (a different setup program: unpack again)
	std::vector<unsigned char> mark;
	if (read_all(dir / ".unpacked", &mark) && std::string(mark.begin(), mark.end()) == version) { j.part = 1; return true; }
	fs::remove_all(dir, ec);
	fs::create_directories(dir, ec);
	if (ec) { j.fail("Could not create " + S(dir) + ": " + ec.message()); return false; }
	{	// folders first, so the threads don't race to make them
		std::vector<fs::path> dirs;
		for (auto &e : entries) dirs.push_back(P(e.path).parent_path());
		std::sort(dirs.begin(), dirs.end());
		dirs.erase(std::unique(dirs.begin(), dirs.end()), dirs.end());
		for (auto &d : dirs) fs::create_directories(dir / d, ec);
	}
	std::atomic<size_t> next{0};
	std::atomic<bool> bad{false};
	std::string bad_file;
	std::mutex bad_m;
	unsigned n = std::max(2u, std::min(8u, std::thread::hardware_concurrency()));
	std::vector<std::thread> workers;
	for (unsigned w = 0; w < n; w++) workers.emplace_back([&] {
		std::ifstream in(P(exe), std::ios::binary);
		std::vector<char> c, u;
		for (size_t i; (i = next++) < entries.size() && !bad && !j.cancelled;) {
			const Entry &e = entries[i];
			c.resize(e.csize); u.resize(e.usize);
			in.seekg((std::streamoff)e.off);
			in.read(c.data(), c.size());
			bool ok = (bool)in && (e.usize == 0 || inflate_raw(c.data(), c.size(), u.data(), u.size()));
			if (ok && e.mode == 2) {
				std::error_code lec;
				fs::create_symlink(fs::path(std::string(u.begin(), u.end())), dir / P(e.path), lec);
				ok = !lec;
			} else if (ok) {
				{
					std::ofstream o(dir / P(e.path), std::ios::binary);
					o.write(u.data(), u.size());
					ok = (bool)o;
				}
				if (e.mode) plat::finish_file(S(dir / P(e.path)), e.mode);
			}
			if (!ok) { std::lock_guard<std::mutex> g(bad_m); bad_file = e.path; bad = true; }
			if (i % 64 == 0) j.part = (float)i / entries.size();
		}
	});
	for (auto &t : workers) t.join();
	if (j.cancelled) return false;
	if (bad) { j.fail("Could not unpack " + bad_file + ". Is the drive full, or is antivirus blocking the folder?"); return false; }
	std::ofstream(dir / ".unpacked") << version;
	j.say("Unpacked " + std::to_string(entries.size()) + " files.");
	return true;
}
static void install_thread(Job *jp, Footer f) {
	Job &j = *jp;
	std::error_code ec;
	fs::create_directories(j.target, ec);
	if (ec) { j.fail("Could not create " + S(j.target) + ": " + ec.message()); return; }
	std::string exe = plat::exe_path();
    j.step = S_UNPACK;
#ifdef __APPLE__
    std::string pattern = S(j.target / ".mac-build-XXXXXX");
    if (!mkdtemp(pattern.data())) { j.fail("Could not create a temporary build folder."); return; }
    MacStage stage{P(pattern)};
    const auto work = stage.path;
    const auto source = P(exe) / "Contents/Resources/source";
    const auto destination = work;
#else
    const auto work = j.target / "_setup";
    const auto source = work;
    const auto destination = j.target;
    if (!unpack(j, exe, f, work)) return;
#endif
    fs::create_directories(work / "dump", ec);
    if (ec) { j.fail("Could not create the build library."); return; }

	// (nothing of this PC's own Python or compilers can get in the way)
	plat::ToolPaths tools = plat::tool_paths(S(work));
	plat::Env env = {{"PATH", tools.path}, {"PYTHONHOME", ""}, {"PYTHONPATH", ""}, {"PYTHONUNBUFFERED", "1"}, {"PYTHONUTF8", "1"}, {"PYTHONDONTWRITEBYTECODE", "1"},
	                 {"ATIV_DUMP", S(work / "dump")}, {"RECOMP_CPU", tools.cpu}};
#ifdef __APPLE__
    env.emplace_back("ATIV_SETUP_PROGRESS", "1");
#endif
	std::string py = tools.python, driver = S(source / "pipeline" / "vitarecomp.py");
    const auto scripts = source / "releases";
#ifdef __linux__
    env.emplace_back("BOOK_INCREMENTAL", "1");
#endif
    const auto title = j.game.empty() ? std::string() : base_title(j.game);
#ifndef __APPLE__
	int compiled = 0;
#endif
	auto tool = [&](std::vector<std::string> argv, const char *what) {
		if (j.cancelled) return false;
		int rc = plat::run_tool(argv, S(work), env, [&](const std::string &l) {
#ifdef __APPLE__
            int compile_progress;
            if (j.step == S_COMPILE && sscanf(l.c_str(), "Setup compile progress: %d", &compile_progress) == 1) {
                const float part = std::clamp(compile_progress / 1000.0f, 0.0f, 1.0f);
                j.part = part;
                const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - j.started).count();
                if (part >= 0.10f && elapsed >= 15.0) {
                    float whole = part * STEP_WEIGHT[S_COMPILE];
                    for (int i = 0; i < S_COMPILE; ++i) whole += STEP_WEIGHT[i];
                    j.estimated_total_seconds = static_cast<long long>(elapsed / whole);
                }
                return;
            }
			j.say(l);
#else
			j.say(l);
			if (j.step == S_COMPILE && l.find("clang") != std::string::npos) j.part = std::min(1.0f, (float)++compiled / COMPILE_JOBS);
#endif
		});
		if (j.cancelled) return false;
		if (rc != 0) { j.fail(std::string(what) + " failed" + (rc == -1 ? ": the tool could not start." : " (exit code " + std::to_string(rc) + "). The log below says why.")); return false; }
		return true;
	};
	auto step = [&](Step s) { j.step = s; j.part = -1; };

#ifdef __linux__
    if (j.game.empty()) {
        step(S_COMPILE);
        if (!tool({py, S(scripts / "linux_update.py"), S(j.target)}, "Quick update")) return;
        step(S_FINISH);
    } else {
#endif
    step(S_FIRMWARE);
#ifdef __APPLE__
    auto adapter = S(scripts / "mac/install.py");
    const char *storage = j.linked ? "linked" : "portable";
    if (!tool({py, adapter, "prepare", S(j.target), j.firmware, title, game_root(j.game),
               game_root(j.extras.patch), j.extras.dlc, j.extras.base_license, storage}, "Preparing your folders")) return;
    step(S_DECRYPT);
    if (!tool({py, driver, "import", title}, "Importing your game")) return;
#else
	if (fs::is_regular_file(P(j.firmware), ec)) { if (!tool({py, driver, "firmware", j.firmware}, "Reading the firmware")) return; }
	else if (!tool({py, S(work / "releases" / "vita3k_firmware.py"), j.firmware, S(work / "dump")}, "Reading the firmware")) return;

	step(S_DECRYPT);
	std::vector<std::string> content{py, S(work / "releases" / "game_content.py"), game_root(j.game)};
	if (!j.extras.base_license.empty()) content.insert(content.end(), {"--base-license", j.extras.base_license});
	if (!j.extras.patch.empty()) content.insert(content.end(), {"--patch", j.extras.patch});
	if (!j.extras.dlc.empty()) content.insert(content.end(), {"--dlc", j.extras.dlc});
	if (!j.extras.license.empty()) content.insert(content.end(), {"--dlc-license", j.extras.license});
	if (!tool(content, "Importing your game and selected content")) return;
#endif
	step(S_RECOMPILE);
	if (!tool({py, driver, "analyze", title}, "Analyzing the game's code")) return;
	if (!tool({py, driver, "recompile", title}, "Recompiling the game's code")) return;
	step(S_COMPILE);
	j.part = 0;
	if (!tool({py, driver, "build", title}, "Compiling the game")) return;
	step(S_FINISH);
	if (!tool({py, S(scripts / "make_portable.py"), S(destination), title}, "Making the installation folder")) return;
#ifdef __linux__
    }
#endif

#ifdef __APPLE__
    if (!tool({py, adapter, "publish", S(j.target), exe, storage}, "Installing the app bundle")) return;
#else
    // the launcher: this program without the payload, with the icon from the player's own copy
	fs::path launcher = j.target / P(LAUNCHER_NAME);
	if (!plat::install_launcher(S(launcher), f.data_off)) { j.fail("Could not write " + S(launcher)); return; }
	fs::path icon = j.target / "Game" / "fs" / "app0" / "sce_sys" / "icon0.png";
	if (!plat::set_exe_icon(S(launcher), S(icon))) j.say("(the launcher keeps the plain icon)");
	if (j.shortcut && !plat::desktop_shortcut_make(S(launcher))) j.say("(could not make the desktop shortcut)");
#endif
	if (j.display >= 0 && !save_display(j.target, j.display)) { j.fail("Could not save the display resolution."); return; }
    try {
        auto home = j.target / "Textures";
        fs::create_directories(home);
        for(auto file : {"textures.py","hd_delta.py"})
            fs::copy_file(scripts/file,home/file,fs::copy_options::overwrite_existing);
#ifdef _WIN32
        for(auto &e : fs::recursive_directory_iterator(work/"python")) {
            auto rel=e.path().lexically_relative(work);
            auto path=rel.generic_u8string();
            if (!e.is_regular_file() || path.find("site-packages")!=std::string::npos ||
                path.find("__pycache__")!=std::string::npos || e.path().extension()==".pdb") continue;
            if(path.find("python/Lib/")!=0 && path.find("python/DLLs/")!=0 && rel.parent_path()!="python")continue;
            fs::create_directories((home/rel).parent_path());
            fs::copy_file(e.path(), home/rel,fs::copy_options::overwrite_existing);
        }
#elif !defined(__APPLE__)
        // Keep the bundled interpreter and its relative library layout for offline imports.
        fs::create_directories(home/"python");
        fs::copy(work/"python", home/"python", fs::copy_options::recursive | fs::copy_options::overwrite_existing);
#endif
    } catch (...) { j.fail("Could not install texture tools. Check disk space."); return; }
#ifndef __APPLE__
    fs::remove_all(work, ec);
	if (ec) j.say("(could not remove " + S(work) + ": delete it by hand)");
#endif
	j.say("Setup finished.");
	j.done = true;
}
static void start_install(const fs::path &target, const std::string &firmware, const std::string &game, const Extras &extras, bool shortcut, const Footer &f, int display = -1, bool linked = false) {
	std::error_code ec;
	g_job = new Job;
	g_job->target = target; g_job->firmware = firmware; g_job->game = game; g_job->shortcut = shortcut;
	g_job->extras = extras;
	g_job->display = display;
    g_job->linked = linked;
	g_job->started = std::chrono::steady_clock::now();
	fs::create_directories(target, ec);
	fs::remove(target / "setup.log", ec);
	g_job->thread = std::thread(install_thread, g_job, f);
}

// ---- launching
static plat::Game *g_game;
#ifdef __APPLE__
static bool uses_library_files(const fs::path &root) {
    std::error_code ec;
    return fs::is_regular_file(root / "Game/library-linked", ec);
}

static bool library_files_available(const fs::path &root) {
    if (!uses_library_files(root)) return true;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root / "Game/fs", ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_symlink(ec) && !it->is_regular_file(ec)) return false;
    }
    return !ec;
}
#endif

static std::string read_launch(const fs::path &root, std::vector<std::string> &args, plat::Env &env, bool prebuild) {
	std::ifstream in(root / "Game" / "launch.cfg");
	std::string line, exe;
	while (std::getline(in, line)) {
		if (line.rfind("exe=", 0) == 0) exe = line.substr(4);
		else if (line.rfind("arg=", 0) == 0) args.push_back(line.substr(4));
		else if (line.rfind("env=", 0) == 0) {
			size_t eq = line.find('=', 4);
			if (eq != std::string::npos) env.push_back({line.substr(4, eq - 4), line.substr(eq + 1)});
		}
	}
	std::error_code texture_ec;
    if (fs::exists(root/"Textures"/"enabled",texture_ec) && fs::exists(root/"Textures"/"Current"/"ready",texture_ec))
        env.push_back({"BOM_TEXTURES","../Textures/Current"});
    if (prebuild) {
        // Applied last by apply_env, overriding the pack default only for this launch.
        env.emplace_back("RECOMP_SHADER_PREDICT", "1");
        env.emplace_back("RECOMP_SHADER_PREP", "2");
        env.emplace_back("RECOMP_SHADER_LOADER", "1");
#ifdef __APPLE__
        env.emplace_back("RECOMP_PIPE_PREDICT", "0");
#else
        // Vulkan compiles when creating pipelines. Use the most frequent recorded state.
        env.emplace_back("RECOMP_PIPE_PREDICT", "1");
        env.emplace_back("RECOMP_PIPE_PREDICT_N", "1");
#endif
    }
#ifdef __APPLE__
    if (uses_library_files(root)) env.emplace_back("RECOMP_LINKED_CONTENT", "1");
    const auto icon = P(plat::exe_path()) / "Contents/Resources/AppIcon.png";
    std::error_code icon_ec;
    if (fs::is_regular_file(icon, icon_ec)) env.emplace_back("RECOMP_ICON", S(icon));
#endif
    return exe;
}
static bool g_god_mode, g_durability, g_lock_karma, g_custom_karma;
static bool g_third_person, g_zones, g_no_keys, g_ammo, g_modify_stats;
static bool g_teleport;
static bool g_reward[4], g_instant, g_money, g_free_shop;
static int g_destination = 1;
static int g_stats[6];
static const char *const stat_keys[] = {"SH_STRENGTH", "SH_DEXTERITY", "SH_VITALITY",
                                       "SH_AGILITY", "SH_MIND", "SH_INTELLIGENCE"};
static int g_karma_level = 50;
static bool play(const fs::path &root, std::string *err, rooms::Room *session=nullptr, bool prebuild=false) {
#ifdef __APPLE__
    if (!library_files_available(root)) {
        *err = "Linked game files are missing. Restore the source folders or run setup again.";
        return false;
    }
#endif
	std::vector<std::string> args;
	plat::Env env;
	std::string exe = read_launch(root, args, env, prebuild);
	if (exe.empty()) { *err = "The Game folder is incomplete. Run setup again."; return false; }
	std::error_code ec;
	fs::create_directories(root / "Saves", ec);
	fs::path game = root / "Game";
	std::error_code e2;
	if(session){
        try{ rooms::prepare(game,env); }
        catch(const std::exception &e){*err=e.what();return false;}
        env.insert(env.end(),session->env.begin(),session->env.end());
    }
    if (fs::exists(game / "session.log", e2)) fs::rename(game / "session.log", game / "session.prev.log", e2);
	if (g_god_mode) env.push_back({"SH_GOD_MODE", "1"});
	if (g_third_person) env.push_back({"SH_THIRD_PERSON", "1"});
	if (g_teleport && (!session || !session->invite.empty()))
		env.push_back({"SH_TELEPORT_ZONE", std::to_string(g_destination)});
	else if (g_zones) env.push_back({"SH_UNLOCK_ZONES", "1"});
	if (g_instant) {
		env.push_back({"SH_INSTANT_REWARDS", "1"});
		if (fs::is_regular_file(game / "fs/addcont0/SILENTHILLBOOKD1/data.dat", ec))
			env.push_back({"SH_REWARD_EXPANSION", "1"});
	}
	if (g_money) env.push_back({"SH_UNLIMITED_MONEY", "1"});
	if (g_free_shop) env.push_back({"SH_FREE_SHOP", "1"});
	unsigned rewards = g_instant ? 15 : 0;
	for (int i = 0; i < 4; ++i) if (g_reward[i]) rewards |= 1u << i;
	env.push_back({"SH_EARLY_REWARDS", std::to_string(rewards)});
	env.push_back({"SH_KEYLESS_DOORS", g_no_keys ? "1" : "0"});
	if (g_ammo) env.push_back({"SH_UNLIMITED_AMMO", "1"});
	if (g_modify_stats) {
		for (int i = 0; i < 6; ++i)
			if (g_stats[i]) env.push_back({stat_keys[i], std::to_string(g_stats[i])});
	}
	if (g_durability) env.push_back({"SH_INFINITE_DURABILITY", "1"});
	if (g_lock_karma) env.push_back({"SH_LOCK_KARMA", g_custom_karma ? std::to_string(g_karma_level) : "current"});
	g_game = plat::start_game(S(game / exe), args, S(game), env, S(game / "session.log"), err);
	if (g_game) {
		g_god_mode = g_durability = g_lock_karma = g_custom_karma = false;
		g_zones = g_no_keys = g_ammo = g_modify_stats = false;
		g_instant = g_money = g_free_shop = false;
		g_teleport = false;
		for (bool &option : g_reward) option = false;
		g_destination = 1;
		for (int &stat : g_stats) stat = 0;
		g_karma_level = 50;
	}
	return g_game != 0;
}

// ---- no window: for scripts
static std::string g_pre_target, g_pre_firmware, g_pre_game;   // (without --install: the fields filled in)
static Extras g_pre_extras;
static bool g_link_library;
static bool g_auto_prebuild;
static bool g_auto_play;   // --play: straight into the game, for a shortcut or a Steam entry
int app_command_line(int argc, char **argv) {
	if (argc >= 2 && std::string(argv[1]) == "--check-compatibility") {
		if (argc != 3) return 2;
		auto result = region::inspect(P(argv[2]));
		fprintf(stdout, "%s\nInstaller base selection: %s\n", result.report.c_str(),
		        check_game(argv[2]).ok ? "accepted" : "unavailable");
		return result.identified ? 0 : 2;
	}
#ifdef BOM_ROOM_QA
    if(argc==5 && std::string(argv[1])=="--room-test"){
        const auto root=P(argv[2]);
        const auto ticket=P(argv[3]);
        int count=atoi(argv[4]);
        std::string code,error;
        if(!count) std::ifstream(ticket)>>code;
        auto fail=[&](){std::ofstream(root/"error.txt")<<error;return 2;};
        if(!begin_room(count,code,error))return fail();
        if(count)std::ofstream(ticket)<<room->invite;
        while(!room->done) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if(!room->error.empty()){error=room->error;return fail();}
        if(!play(root,&error,room.get()))return fail();
        int exit_code;
        while(!plat::game_finished(g_game,&exit_code))std::this_thread::sleep_for(std::chrono::milliseconds(100));
        return exit_code;
    }
#endif
	std::string root, target, firmware, game, export_to, import_from;
	Extras extras;
	g_auto_play = false;
	bool install = false, shortcut = true;
	for (int i = 1; i < argc; i++) {
		std::string a = argv[i];
		auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
		if (a == "--root") root = next();
		else if (a == "--install") install = true;
        else if (a == "--prebuild-shaders") g_auto_play = g_auto_prebuild = true;
#ifdef __APPLE__
        else if (a == "--link-library") g_link_library = true;
#endif
		else if (a == "--play") g_auto_play = true;
		else if (a == "--target") target = next();
		else if (a == "--firmware") firmware = next();
		else if (a == "--game") game = next();
		else if (a == "--patch" || a == "--dlc" || a == "--dlc-license" || a == "--base-license") {
			std::string value = next();
			if (value.empty() || value.rfind("--", 0) == 0) return 2;
			(a == "--patch" ? extras.patch : a == "--dlc" ? extras.dlc : a == "--base-license" ? extras.base_license : extras.license) = value;
		}
		else if (a == "--no-shortcut") shortcut = false;
		else if (a == "--export") export_to = next();
		else if (a == "--import") import_from = next();
	}
	std::string exe = plat::exe_path();
	if (root.empty()) root = S(P(exe).parent_path());
	std::string msg;
	if (!export_to.empty()) return zip_folder(P(root) / "Saves", P(export_to), &msg) ? 0 : 1;
	if (!import_from.empty()) return import_saves(P(root), P(import_from), &msg) ? 0 : 1;
	if (g_auto_play && installed_at(P(root))) {
#ifdef __APPLE__
        if (!library_files_available(P(root))) {
            fprintf(stderr, "Linked game files are missing. Restore the source folders or run setup again.\n");
            return 1;
        }
#endif
		// (where the platform can, straight into the game with no window of ours: what a Steam entry wants)
		std::vector<std::string> args;
		plat::Env env;
		std::string exe = read_launch(P(root), args, env, g_auto_prebuild);
		fs::path game = P(root) / "Game";
		std::error_code ec;
		fs::create_directories(P(root) / "Saves", ec);
		if (!exe.empty()) plat::replace_with_game(S(game / exe), args, S(game), env);
	}
	if (install) {
		Footer f{};
#ifdef __APPLE__
        if (!P(target).is_absolute()) return 2;
        if (game.empty()) {
            const auto backups = find_nativ_backups();
            if (backups.size() != 1) {
                fprintf(stderr, "Choose a Project Nativ backup in the installer, or supply --game.\n");
                return 2;
            }
            const auto &backup = backups.front();
            game = backup.game;
            if (extras.base_license.empty()) extras.base_license = backup.extras.base_license;
            if (extras.patch.empty()) extras.patch = backup.extras.patch;
            if (extras.dlc.empty()) extras.dlc = backup.extras.dlc;
            fprintf(stderr, "Using Project Nativ backup for %s v%s%s.\n", backup.title.c_str(),
                    extras.patch.empty() ? "1.00" : "1.01",
                    extras.dlc.empty() ? "" : " with Expansion Pack");
        }
        Check required_license = check_base_license(extras.base_license, base_title(game));
        if (!required_license.ok) {
            fprintf(stderr, "%s\n", required_license.text.c_str());
            return 2;
        }
        if (firmware.empty()) {
            firmware = find_nativ_firmware();
            if (!firmware.empty()) fprintf(stderr, "Using firmware from %s\n", firmware.c_str());
        }
#else
        if (!read_footer(exe,&f)) return 2;
#ifdef __linux__
        if (game.empty() && !target.empty() && installed_at(P(target)) && firmware.empty() && extras.patch.empty() && extras.dlc.empty()) {
            start_install(P(target), "", "", {}, false, f);
            g_job->thread.join();
            return g_job->done ? 0 : 1;
        }
#endif
#endif
        Check required_firmware = check_firmware(firmware);
        if (!required_firmware.ok) {
            fprintf(stderr, "%s\n", required_firmware.text.c_str());
            return 2;
        }
        if (!check_game(game).ok || target.empty()) return 2;
        Check c = extras.check(base_title(game) == EU_ID);
        if (!c.ok) { fprintf(stderr,"%s\n",c.text.c_str()); return 2; }
		start_install(P(target), firmware, game, extras, shortcut, f, -1, g_link_library);
		g_job->thread.join();
		return g_job->done ? 0 : 1;
	}
	g_pre_target = target; g_pre_firmware = firmware; g_pre_game = game;
	g_pre_extras = extras;
	return -1;
}

// ---- the window
static ImFont *g_font_big, *g_font_bold;
static float g_scale = 1;
static const ImVec4 GOOD = book_ui::color(0x94DEC0), BAD = book_ui::color(0xFFA4AE);
enum Page { P_SETUP, P_PROGRESS, P_PLAY, P_BROKEN };
static Page g_page;
static fs::path g_root;
static Footer g_footer;
static bool g_has_payload;
static char g_target[1024], g_firmware[1024], g_game_path[1024];
static char g_patch[1024], g_dlc[1024], g_license[1024], g_base_license[1024];
static bool g_shortcut = true;
static std::string g_status;
static bool g_status_bad;
static void *g_art;
static int g_art_w, g_art_h;
static bool g_art_tried;
static std::string g_saves_info;
static double g_saves_checked = -100;
static bool g_finished_banner;
static bool g_play_focused;
static int g_play_display;
static fs::path g_setup_display_target;
static std::string g_game_build;
#ifdef __APPLE__
static std::string g_nativ_firmware;
static std::vector<NativBackup> g_nativ_backups;

static void use_nativ_backup(const NativBackup &backup) {
    snprintf(g_game_path, sizeof g_game_path, "%s", backup.game.c_str());
    snprintf(g_base_license, sizeof g_base_license, "%s", backup.extras.base_license.c_str());
    snprintf(g_patch, sizeof g_patch, "%s", backup.extras.patch.c_str());
    snprintf(g_dlc, sizeof g_dlc, "%s", backup.extras.dlc.c_str());
    g_license[0] = 0;
}
#endif

static void set_status(const std::string &s, bool bad = false) { g_status = s; g_status_bad = bad; }
static void show_play(const fs::path &root) {
	g_root = root;
	g_play_display = read_display(root);
	g_game_build.clear();
	std::ifstream(root / "Game" / "build-version.txt") >> g_game_build;
	g_page = P_PLAY;
}
static void show_setup() {
	std::snprintf(g_target, sizeof g_target, "%s", S(g_root).c_str());
	g_setup_display_target.clear();
#ifdef __APPLE__
    g_link_library = uses_library_files(g_root);
#endif
	g_page = P_SETUP;
}

void app_set_scale(float s) {
#ifdef __APPLE__
    // Keep UI sizing in points. ImGui applies the Retina framebuffer scale separately.
    s = 1.12f;
#endif
	g_scale = s;
	ImGuiStyle &st = ImGui::GetStyle();
	st = ImGuiStyle();
	ImGui::StyleColorsDark(&st);
	st.WindowRounding = 0; st.WindowBorderSize = 0;
	st.ChildRounding = 8; st.FrameRounding = 6; st.GrabRounding = 6; st.ScrollbarRounding = 6; st.PopupRounding = 8;
	st.ChildBorderSize = 1; st.PopupBorderSize = 1;
	st.WindowPadding = ImVec2(22, 18); st.FramePadding = ImVec2(10, 7); st.ItemSpacing = ImVec2(10, 9);
	st.Colors[ImGuiCol_ChildBg] = book_ui::panel;
	st.ScaleAllSizes(s);
	st.FontScaleDpi = s;
	book_ui::apply_controls(s);
}
void app_init() {
	ImGuiIO &io = ImGui::GetIO();
	std::error_code ec;
	ImFontConfig cfg;
	auto fonts = plat::font_paths();
	bool loaded = false;
	for (size_t i = 0; i + 1 < fonts.size() && !loaded; i += 2) {
		if (!fs::exists(fonts[i], ec)) continue;
		loaded = io.Fonts->AddFontFromFileTTF(fonts[i].c_str(), 17, &cfg) != 0;
		if (loaded && fs::exists(fonts[i + 1], ec)) g_font_bold = io.Fonts->AddFontFromFileTTF(fonts[i + 1].c_str(), 17, &cfg);
	}
	if (!loaded) io.Fonts->AddFontDefault();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard;   // (a Steam Deck in Gaming Mode has only its controls)
	ImGui::GetStyle().FontSizeBase = 17;
	g_font_big = g_font_bold;

	std::string exe = plat::exe_path();
	fs::path dir = P(exe).parent_path();
#ifdef __APPLE__
	g_has_payload = true;
#else
	g_has_payload = read_footer(exe, &g_footer);
#endif
	fs::path def = dir / P(DEFAULT_FOLDER);
	snprintf(g_target, sizeof g_target, "%s", S(installed_at(dir) ? dir : def).c_str());
	if (installed_at(dir)) show_play(dir);
	else if (g_has_payload && installed_at(def)) show_play(def);
	else g_page = g_has_payload ? P_SETUP : P_BROKEN;
	if (!g_pre_target.empty()) snprintf(g_target, sizeof g_target, "%s", g_pre_target.c_str());
#ifdef __APPLE__
    if (g_pre_firmware.empty()) {
        g_nativ_firmware = find_nativ_firmware();
        g_pre_firmware = g_nativ_firmware;
    }
#endif
	snprintf(g_firmware, sizeof g_firmware, "%s", g_pre_firmware.c_str());
	snprintf(g_game_path, sizeof g_game_path, "%s", g_pre_game.c_str());
	snprintf(g_base_license, sizeof g_base_license, "%s", g_pre_extras.base_license.c_str());
	snprintf(g_patch, sizeof g_patch, "%s", g_pre_extras.patch.c_str());
	snprintf(g_dlc, sizeof g_dlc, "%s", g_pre_extras.dlc.c_str());
	snprintf(g_license, sizeof g_license, "%s", g_pre_extras.license.c_str());
#ifdef __APPLE__
    g_nativ_backups = find_nativ_backups();
    if (g_nativ_backups.size() == 1 && g_pre_game.empty() && g_pre_extras.base_license.empty()
        && g_pre_extras.patch.empty() && g_pre_extras.dlc.empty() && g_pre_extras.license.empty())
        use_nativ_backup(g_nativ_backups.front());
#endif
	if (g_page == P_PLAY) plat::desktop_shortcut_refresh(S(g_root / P(LAUNCHER_NAME)));
}
#include "texture_panel.h"
bool app_animating() { return texture_busy() || g_page == P_PROGRESS && g_job && !g_job->failed; }
bool app_can_close() {
    if(texture_busy()) return false;
	if (g_job && !g_job->done && !g_job->failed && g_page == P_PROGRESS) {
		if (!plat::ask_yes_no(APP_TITLE, "Setup is still running. Stop it and close?")) return false;
		g_job->cancelled = true;
		plat::kill_tools();
		g_job->thread.join();
	}
	return true;
}

// ---- pieces
static float px(float v) { return v * g_scale; }
static bool accent_button(const char *label, ImVec2 size, bool enabled = true) {
	ImGui::PushStyleColor(ImGuiCol_Button, enabled ? book_ui::accent : book_ui::field);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, book_ui::accent_hover);
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, book_ui::accent_pressed);
	ImGui::PushStyleColor(ImGuiCol_Text, enabled ? book_ui::accent_ink : book_ui::muted);
	if (g_font_bold) ImGui::PushFont(g_font_bold, 0);
	ImGui::BeginDisabled(!enabled);
	bool hit = ImGui::Button(label, size);
	ImGui::EndDisabled();
	if (g_font_bold) ImGui::PopFont();
	ImGui::PopStyleColor(4);
	return hit;
}
static void heading(const char *text) {
	if (g_font_bold) ImGui::PushFont(g_font_bold, 0);
	ImGui::TextUnformatted(text);
	if (g_font_bold) ImGui::PopFont();
}
static void dim(const char *text) {
	ImGui::PushStyleColor(ImGuiCol_Text, book_ui::muted);
	ImGui::TextWrapped("%s", text);
	ImGui::PopStyleColor();
}
static void dot_text(ImVec4 color, const std::string &text) {
	ImVec2 p = ImGui::GetCursorScreenPos();
	float h = ImGui::GetTextLineHeight();
	ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + px(5), p.y + h / 2), px(4), ImGui::ColorConvertFloat4ToU32(color));
	ImGui::SetCursorScreenPos(ImVec2(p.x + px(17), p.y));
	ImGui::PushStyleColor(ImGuiCol_Text, color);
	ImGui::TextWrapped("%s", text.c_str());
	ImGui::PopStyleColor();
}
static bool begin_card(const char *id) {
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(16), px(13)));
	ImGui::PushStyleColor(ImGuiCol_Border, book_ui::divider);
	bool visible = ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
	ImGui::PopStyleColor();
	return visible;
}
static void end_card() {
	ImGui::EndChild();
	ImGui::PopStyleVar();
}
static void header() {
	ImDrawList *d = ImGui::GetWindowDrawList();
	ImVec2 o = ImGui::GetWindowPos();
	float w = ImGui::GetWindowWidth(), h = g_art ? std::min(w * 0.24f, px(240)) : px(96);
#ifdef __APPLE__
    if (g_art) h = std::min(w * 0.22f, px(150));
#endif
	if (g_art) {
		// (the picture filling the band, centred, fading into the page)
		float scale = std::max(w / g_art_w, h / g_art_h), iw = g_art_w * scale, ih = g_art_h * scale;
		float u = (iw - w) / 2 / iw, v = (ih - h) / 2 / ih;
		d->AddImage((ImTextureID)(intptr_t)g_art, o, ImVec2(o.x + w, o.y + h), ImVec2(u, v), ImVec2(1 - u, 1 - v));
		d->AddRectFilledMultiColor(o, ImVec2(o.x + w, o.y + h), IM_COL32(18, 18, 20, 0), IM_COL32(18, 18, 20, 0), IM_COL32(18, 18, 20, 170), IM_COL32(18, 18, 20, 170));
	}
	d->AddRectFilled(ImVec2(o.x, o.y + h - px(2)), ImVec2(o.x + w, o.y + h), ImGui::ColorConvertFloat4ToU32(book_ui::accent));
	ImFont *f = g_font_big ? g_font_big : ImGui::GetFont();
	float size = px(30), line = px(18);
#ifdef __APPLE__
    const char *sub = g_page == P_PLAY ? "Apple Silicon  |  " APP_VERSION : "Portable installer for Apple Silicon  |  " APP_VERSION;
#else
	const char *sub = "Unofficial PC port  |  " APP_VERSION;
	if (g_art) {   // (the picture says the title)
		ImVec2 t = ImGui::GetFont()->CalcTextSizeA(px(15), FLT_MAX, 0, sub);
		d->AddText(ImGui::GetFont(), px(15), ImVec2(o.x + w - t.x - px(14), o.y + h - t.y - px(10)), ImGui::ColorConvertFloat4ToU32(book_ui::muted), sub);
	} else
#endif
    {
		float top = o.y + h - px(66);
		d->AddText(f, size, ImVec2(o.x + px(22), top), IM_COL32(255, 255, 255, 255), APP_TITLE);
		d->AddText(ImGui::GetFont(), line, ImVec2(o.x + px(23), top + px(35)), ImGui::ColorConvertFloat4ToU32(book_ui::muted), sub);
	}

	ImGui::SetCursorScreenPos(ImVec2(o.x + px(22), o.y + h + px(16)));
}
static void path_row(const char *id, char *buf, size_t n, int buttons, float button_w) {
	float w = ImGui::GetContentRegionAvail().x - buttons * (button_w + ImGui::GetStyle().ItemSpacing.x);
	ImGui::SetNextItemWidth(w);
	ImGui::InputText(id, buf, n);
}

// ---- pages
static void extra_row(const char *label, char (&path)[1024], const char *prompt, bool file = false) {
	ImGui::PushID(label);
#ifdef __APPLE__
    const bool inline_label = ImGui::GetContentRegionAvail().x >= px(550);
    const float field_start = ImGui::GetCursorPosX() + px(230);
    if (inline_label) ImGui::AlignTextToFramePadding();
#endif
	ImGui::TextUnformatted(label);
#ifdef __APPLE__
    if (inline_label) ImGui::SameLine(field_start);
#endif
	float width = px(105);
	path_row("##path", path, sizeof path, 2, width);
	ImGui::SameLine();
	if (ImGui::Button("Browse...", ImVec2(width, 0))) {
		std::string s = file ? plat::pick_file(prompt, "Game license", "*.*") : plat::pick_folder(prompt);
		if (!s.empty()) snprintf(path, sizeof path, "%s", s.c_str());
	}
	ImGui::SameLine();
	if (ImGui::Button("Clear", ImVec2(width, 0))) path[0] = 0;
	ImGui::PopID();
}

static void page_setup() {
	if (g_has_payload && installed_at(P(g_target))) { /* an update: said below */ }
#ifdef __APPLE__
    ImGui::BeginChild("setup_inputs", ImVec2(0, -px(100)));
#endif
	float bw = px(150);
	{
		begin_card("folder");
		heading("1.  Where to install");
		path_row("##target", g_target, sizeof g_target, 1, bw);
		ImGui::SameLine();
		if (ImGui::Button("Browse...##t", ImVec2(bw, 0))) {
			std::string s = plat::pick_folder("Choose where to install the game");
			if (!s.empty()) {
#ifdef __APPLE__
                snprintf(g_target, sizeof g_target, "%s", s.c_str());
#else
				fs::path p = P(s);
				// (a new folder inside the one chosen, unless it is an install or already this game's)
				if (!installed_at(p) && S(p.filename()) != DEFAULT_FOLDER) p /= P(DEFAULT_FOLDER);
				snprintf(g_target, sizeof g_target, "%s", S(p).c_str());
#endif
			}
		}
#ifdef __APPLE__
        dim("Choose or create a folder for the app, saves and textures.");
        if (ImGui::RadioButton("Copy game files (portable)", !g_link_library)) g_link_library = false;
        if (ImGui::GetContentRegionAvail().x >= px(590)) ImGui::SameLine();
        if (ImGui::RadioButton("Keep game files in Project Nativ", g_link_library)) g_link_library = true;
        dim(g_link_library ? "The app reads your game, update and DLC from their current folders. Keep those folders available."
                           : "Move or copy the whole install folder to play without the original library.");
#else
		dim("Everything goes in this one folder. You can move or copy it later, to another drive or compatible computer.");
#endif
		end_card();
	}
	{
#ifndef __APPLE__
#ifdef __linux__
        if (g_has_payload && installed_at(P(g_target))) {
            std::error_code err;
            if (fs::is_regular_file(P(g_target) / ".book-build" / "manifest.json", err)) {
                if (accent_button("Quick update", ImVec2(-1, px(44)), true)) {
                    g_root = P(g_target);
                    g_finished_banner = false;
                    start_install(g_root, "", "", {}, false, g_footer);
                    g_page = P_PROGRESS;
                    return;
                }
                dim("Reuse compiled game files and keep your DLC, textures and saves. Use full setup below to change game content.");
            } else dim("This install needs one full rebuild to enable quick updates. Select your firmware, game, update and DLC below.");
        }
#endif
        begin_card("optional_artwork");
        heading("Optional HD textures v3");
        dim("US and Europe 1.00 / 1.01, with or without DLC. The expansion requires regional update 1.01.");
        texture_download_button();
        dim("After setup, import the intact ZIP under Artwork in the launcher.");
        end_card();
#endif
		begin_card("firmware");
		heading("2.  Vita firmware");
#ifdef __APPLE__
        extra_row("Vita firmware folder", g_firmware, "Choose your extracted firmware folder containing os0 and vs0");
#else
        float small = px(150);
		path_row("##firmware", g_firmware, sizeof g_firmware, 2, small);
		ImGui::SameLine();
		if (ImGui::Button("Firmware file...", ImVec2(small, 0))) {
			std::string s = plat::pick_file("Choose Sony's Vita firmware update file", "Vita firmware (*.PUP)", "*.PUP");
			if (!s.empty()) snprintf(g_firmware, sizeof g_firmware, "%s", s.c_str());
		}
		ImGui::SameLine();
		if (ImGui::Button("Vita3K folder...", ImVec2(small, 0))) {
			std::string s = plat::pick_folder("Choose the Vita3K folder holding os0 and vs0");
			if (!s.empty()) snprintf(g_firmware, sizeof g_firmware, "%s", s.c_str());
		}
#endif
		Check c = check_firmware(g_firmware);
#ifdef __APPLE__
        if (c.ok && g_nativ_firmware == g_firmware) {
            dot_text(GOOD, "Firmware found in your Project Nativ library.");
        } else
#endif
		if (g_firmware[0]) dot_text(c.ok ? GOOD : BAD, c.text); else dim(c.text.c_str());
		end_card();
	}
	{
		begin_card("game");
		heading("3.  Your game");
#ifdef __APPLE__
        dim("Setup scans your Project Nativ library for prepared firmware, the base game, its license, the v1.01 update and the Expansion Pack.");
        if (ImGui::Button("Rescan Project Nativ library")) {
            const bool use_library_firmware = !g_firmware[0] || g_nativ_firmware == g_firmware;
            g_nativ_firmware = find_nativ_firmware();
            if (use_library_firmware)
                snprintf(g_firmware, sizeof g_firmware, "%s", g_nativ_firmware.c_str());
            g_nativ_backups = find_nativ_backups();
            ImGui::OpenPopup("nativ_backups");
        }
        if (ImGui::BeginPopup("nativ_backups")) {
            if (g_nativ_backups.empty())
                dim("No prepared Book of Memories backup found. Use Browse to choose your own folder.");
            else
                heading("Choose a prepared backup");
            for (const auto &backup : g_nativ_backups) {
                std::string label = backup.title == EU_ID ? "Europe" : "US";
                label += backup.extras.patch.empty() ? " v1.00" : " v1.01";
                if (!backup.extras.dlc.empty()) label += " with Expansion Pack";
                if (backup.extras.base_license.empty()) label += " (license needed)";
                if (ImGui::Selectable(label.c_str(), backup.game == g_game_path)) use_nativ_backup(backup);
            }
            ImGui::EndPopup();
        }
        extra_row("Base game backup (v1.00)", g_game_path, "Choose your prepared US or European v1.00 backup");
        const Check game = check_game(g_game_path);
        if (g_game_path[0]) dot_text(game.ok ? GOOD : BAD, game.text);
        else dim("US and European backups are supported.");
        if (g_game_path[0] && ImGui::TreeNode("Compatibility report")) {
            const auto report = region::inspect(P(g_game_path)).report;
            if (ImGui::Button("Copy report")) ImGui::SetClipboardText(report.c_str());
            ImGui::TextWrapped("%s", report.c_str());
            ImGui::TreePop();
        }
        extra_row("Base game license (required)", g_base_license, "Choose your base game .rif or work.bin", true);
        if (!g_base_license[0]) dim("Select the .rif or work.bin for your base game.");
        else {
            const Check license = check_base_license(g_base_license, base_title(g_game_path));
            if (!license.ok) dot_text(BAD, license.text);
        }
#else
		static std::string report;
		bool selected_folder = false;
		path_row("##game", g_game_path, sizeof g_game_path, 1, bw);
		if (ImGui::IsItemEdited()) report.clear();
		ImGui::SameLine();
		if (ImGui::Button("Browse...##g", ImVec2(bw, 0))) {
			std::string s = plat::pick_folder("Choose the game folder (US or Europe v1.00)");
			if (!s.empty()) {
				snprintf(g_game_path, sizeof g_game_path, "%s", s.c_str());
				report.clear();
				selected_folder = true;
			}
		}
		Check c = check_game(g_game_path);
		if (ImGui::Button("Check compatibility") || (selected_folder && !c.ok))
			report = region::inspect(P(g_game_path)).report;
		if (!report.empty()) {
			if (ImGui::Button("Copy report")) ImGui::SetClipboardText(report.c_str());
			ImGui::TextWrapped("%s", report.c_str());
		}
		if (g_game_path[0]) dot_text(c.ok ? GOOD : BAD, c.text);
		else if (!g_game_path[0]) dim(c.text.c_str());
        if (base_title(g_game_path) == EU_ID)
			extra_row("Base game license (auto-detect if blank)", g_base_license, "Choose your European base game .rif or work.bin", true);
#endif
		end_card();
	}
	begin_card("extras");
	heading("4.  Update and Expansion Pack (optional)");
#ifdef __APPLE__
    const std::string title = base_title(g_game_path);
    const bool eu = title == EU_ID;
    dim("Leave both fields empty for v1.00. The Expansion Pack requires the matching v1.01 update.");
    extra_row("Update v1.01", g_patch, "Choose the prepared v1.01 update for your base game");
    extra_row("Expansion Pack", g_dlc, "Choose your prepared Expansion Pack folder");
    Extras extras{g_patch, g_dlc, g_license, g_base_license};
    Check selected = title.empty() ? Check{false, "Choose the base game to detect the region."} : extras.check(eu);
    if (!title.empty()) dot_text(selected.ok ? GOOD : BAD, selected.text);
#else
	bool eu = base_title(g_game_path) == EU_ID;
	dim(eu ? "Use PCSB00115 files only. The European Expansion Pack requires the European v1.01 update." : "Leave these blank for the base game. The Expansion Pack requires the v1.01 update.");
	extra_row(eu ? "Europe update v1.01" : "US update v1.01", g_patch, eu ? "Choose the patch/PCSB00115 folder" : "Choose the patch/PCSE00011 folder");
	extra_row("Expansion Pack", g_dlc, "Choose your DLC backup or SILENTHILLBOOKD1 folder");
	if (g_dlc[0] || g_license[0])
		extra_row("DLC license (leave blank to detect automatically)", g_license, "Choose your Expansion Pack .rif or work.bin", true);
	Extras extras{g_patch, g_dlc, g_license, eu ? g_base_license : ""};
	Check selected = extras.check(eu);
	dot_text(selected.ok ? GOOD : BAD, selected.text);
#endif
	end_card();
	fs::path target = P(g_target);
	static int display = BOOK_DISPLAY_NATIVE;
	static bool display_edited = false;
	if (target != g_setup_display_target) {
		g_setup_display_target = target;
		display = read_display(target);
		display_edited = false;
	}
	begin_card("setup_display");
#ifdef __APPLE__
    if (ImGui::TreeNode("Game resolution")) {
        if (book_display_picker(display)) display_edited = true;
        ImGui::TreePop();
    }
#else
	heading("Game resolution");
	if (book_display_picker(display)) display_edited = true;
	dim("Saved for this installation when setup finishes.");
#endif
	end_card();
#ifdef __APPLE__
    ImGui::EndChild();
#endif
	ImGui::Spacing();
    bool update = installed_at(target);
    uint64_t have = plat::free_bytes(g_target);
#ifdef __APPLE__
    uint64_t needed = 10ull << 30;
    bool valid_target = target.is_absolute();
#else
    ImGui::Checkbox("Add a desktop shortcut", &g_shortcut);
    uint64_t needed = NEEDED_BYTES + (g_patch[0] ? PATCH_BYTES : 0);
    bool valid_target = g_target[0] != 0;
#endif
    bool space = have >= needed;
    bool ready = valid_target && space && selected.ok && check_firmware(g_firmware).ok && check_game(g_game_path).ok;
#ifdef __APPLE__
    ready = ready && check_base_license(extras.base_license, title).ok;
#endif
	if (!space && g_target[0]) {
		char b[160];
		snprintf(b, sizeof b, "That drive has %.1f GB free. Setup needs about %.0f GB while it runs.", have / 1073741824.0, needed / 1073741824.0);
		dot_text(BAD, b);
	} else if (update) dot_text(GOOD, "Rebuilding replaces game content with the selections above. Select the patch and DLC again to keep them. Saves and settings stay.");
	else if (!plat::has_file_dialogs()) dim("This system has no file dialog program (kdialog or zenity), so type the paths above.");
#ifdef __APPLE__
    else dim("Requires Apple Command Line Tools and 10 GB free. Python is included. Keep your Mac plugged in.");
#else
	else dim("Allow 5 GB while building the base game or 8 GB with the patch. Keep a Steam Deck plugged in during setup.");
#endif
	ImGui::Spacing();
	if (accent_button(update ? "Update" : "Install", ImVec2(px(220), px(46)), ready)) {
		g_root = target;
		g_finished_banner = false;
		start_install(target, g_firmware, g_game_path, extras, g_shortcut, g_footer, display_edited ? display : -1, g_link_library);
		g_page = P_PROGRESS;
	}
	if (installed_at(target)) {
		ImGui::SameLine();
		if (ImGui::Button("Back", ImVec2(px(100), px(46)))) show_play(target);
	}
	ImGui::Spacing();
#ifndef __APPLE__
	dim("The port is built locally from your own files. Nothing is uploaded, and no game or firmware files are included in this program.");
#endif
}

static void page_progress() {
	Job &j = *g_job;
	int step = j.step;
	bool failed = j.failed;
	float part = j.part;
	if (j.done) {
		j.thread.join();
		delete g_job; g_job = 0;
		g_finished_banner = true;
#ifndef __APPLE__
		g_art_tried = false;
#endif
		g_saves_checked = -100;
		show_play(g_root);
		return;
	}
	float done = 0;
	for (int i = 0; i < step && i < S_COUNT; i++) done += STEP_WEIGHT[i];
	begin_card("steps");
	for (int i = 0; i < S_COUNT; i++) {
		ImVec4 c = i < step ? GOOD : i == step ? (failed ? BAD : book_ui::accent_hover) : book_ui::muted;
		dot_text(c, STEP_NAME[i]);
	}
	end_card();
	ImGui::Spacing();
	if (failed) {
		std::string e;
		{ std::lock_guard<std::mutex> g(j.m); e = j.error; }
		dot_text(BAD, e);
	} else {
		auto secs = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - j.started).count();
#ifdef __APPLE__
        const float whole = done + std::max(part, 0.0f) * STEP_WEIGHT[step];
        const auto remaining = j.estimated_total_seconds.load() - secs;
        char overlay[32];
        snprintf(overlay, sizeof overlay, "%d%%", static_cast<int>(whole * 100));
        ImGui::ProgressBar(whole, ImVec2(-1, px(24)), overlay);
        ImGui::Text("Elapsed %lld:%02lld", static_cast<long long>(secs / 60), static_cast<long long>(secs % 60));
        ImGui::SameLine();
        if (remaining > 0) {
            const auto rounded = ((remaining + 4) / 5) * 5;
            ImGui::Text("  Estimated time left %lld:%02lld", rounded / 60, rounded % 60);
        } else if (step == S_FINISH) {
            dim("  Finishing installation");
        } else {
            dim("  Calculating time remaining");
        }
#else
		float whole = done + (part >= 0 ? part * STEP_WEIGHT[step] : 0.5f * STEP_WEIGHT[step]);
		char overlay[64];
		snprintf(overlay, sizeof overlay, "%d%%   %d:%02d", (int)(whole * 100), (int)(secs / 60), (int)(secs % 60));
		ImGui::ProgressBar(whole, ImVec2(-1, px(24)), overlay);
#endif
	}
	ImGui::Spacing();
	float bottom = px(46) + ImGui::GetStyle().ItemSpacing.y * 2 + ImGui::GetStyle().WindowPadding.y;
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.05f, 0.05f, 0.06f, 1));
	ImGui::BeginChild("log", ImVec2(0, -bottom), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
	{
		std::lock_guard<std::mutex> g(j.m);
		ImGui::PushStyleColor(ImGuiCol_Text, book_ui::muted);
		ImGuiListClipper clip;
		clip.Begin((int)j.log.size());
		while (clip.Step())
			for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) ImGui::TextUnformatted(j.log[i].c_str());
		ImGui::PopStyleColor();
		if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - px(40)) ImGui::SetScrollHereY(1);
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();
	ImGui::Spacing();
	if (failed) {
		if (ImGui::Button("Back", ImVec2(px(140), px(40)))) {
			j.thread.join();
			delete g_job; g_job = 0;
			g_page = P_SETUP;
		}
		ImGui::SameLine();
		if (ImGui::Button("Open folder", ImVec2(px(140), px(40)))) plat::open_folder(S(j.target));
	} else if (ImGui::Button("Cancel", ImVec2(px(140), px(40)))) {
		j.cancelled = true;
		plat::kill_tools();
		j.thread.join();
		std::error_code ec;
		fs::remove_all(j.target / "_setup", ec);
		if (!installed_at(j.target)) fs::remove(j.target / "setup.log", ec);
		delete g_job; g_job = 0;
		g_page = P_SETUP;
	}
}

static void refresh_saves_info() {
	double now = ImGui::GetTime();
	if (now - g_saves_checked < 2) return;
	g_saves_checked = now;
	auto files = save_files(g_root / "Saves");
	if (files.empty()) { g_saves_info = "No saves yet."; return; }
	std::error_code ec;
	fs::file_time_type newest{};
	uint64_t size = 0;
	for (auto &f : files) {
		auto t = fs::last_write_time(f, ec);
		if (!ec && t > newest) newest = t;
		size += fs::file_size(f, ec);
	}
	auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(newest - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
	time_t tt = std::chrono::system_clock::to_time_t(sys);
	char when[64];
	strftime(when, sizeof when, "%d %b %Y, %H:%M", localtime(&tt));
	char b[160];
	snprintf(b, sizeof b, "%d files, %.0f KB. Last saved %s.", (int)files.size(), size / 1024.0, when);
	g_saves_info = b;
}

static void multiplayer_panel(){
    static int count=4;
    static char code[96]={};
    static bool copied=false;
    if(room){
        if(room->done){
            std::string error=room->error;
            if(error.empty() && play(g_root,&error,room.get())){
                set_status(""); g_finished_banner=false; plat::window_minimize();
            }else set_status(error,true);
            room.reset();
            return;
        }
        if(room->total){
            ImGui::Text("%s   %d / %d players",room->network.mask?"LAN":"Tailscale",room->players.load(),room->total);
            ImGui::TextUnformatted(room->invite.c_str());
            if(ImGui::Button(copied?"Copied":"Copy invite")){
                ImGui::SetClipboardText(room->invite.c_str());copied=true;
            }
            dim("Share privately. In game, choose Multiplayer > Ad Hoc Game > Host.");
        }else{
            ImGui::TextUnformatted(room->network.mask?"Joining LAN room...":"Joining room via Tailscale...");
            dim("In game, choose Multiplayer > Ad Hoc Game > Join.");
        }
        dim("The game starts automatically when everyone connects.");
        if(ImGui::Button("Cancel room")) room.reset();
        return;
    }
    if(!ImGui::CollapsingHeader("Multiplayer  /  LAN or Tailscale (experimental)")) return;
    if(ImGui::RadioButton("Host on LAN",host_lan)) host_lan=true;
    ImGui::SameLine();
    if(ImGui::RadioButton("Host on Tailscale",!host_lan)) host_lan=false;
    dim(host_lan?"Use trusted local Wi-Fi or Ethernet. LAN traffic is unencrypted.":"All players need access to each other over Tailscale.");
    dim("Joining? Paste the invite below. The network is detected automatically.");
    dim("After launch, select Multiplayer > Ad Hoc Game and host or join.");
    std::string error;
    ImGui::SetNextItemWidth(px(150));
    ImGui::SliderInt("Players including you",&count,2,4);
    if(ImGui::Button("Host game",ImVec2(px(132),px(34)))){
        copied=false;
        if(!begin_room(count,"",error))set_status(error,true);
        else set_status("");
    }
    ImGui::Spacing();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##roomCode","Paste invite code",code,sizeof code,ImGuiInputTextFlags_CharsNoBlank);
    if(ImGui::Button("Join game",ImVec2(px(132),px(34)))){
        if(!begin_room(0,code,error))set_status(error,true);
        else {set_status(""); code[0]=0;}
    }
}
static void saves_panel(bool running) {
	begin_card("saves");
	heading("Saves");
	refresh_saves_info();
	dim(g_saves_info.c_str());
	ImGui::BeginDisabled(running);
	float bw = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3;
	if (ImGui::Button("Open save folder", ImVec2(bw, px(36)))) { std::error_code ec; fs::create_directories(g_root / "Saves", ec); plat::open_folder(S(g_root / "Saves")); }
	ImGui::SameLine();
	if (ImGui::Button("Export to zip...", ImVec2(bw, px(36)))) {
		std::string name = "Silent Hill BoM saves " + stamp("%Y-%m-%d") + ".zip";
		std::string to = plat::pick_save("Export saves", name.c_str(), "Zip file (*.zip)", "*.zip");
		if (!to.empty()) {
			std::string err;
			if (zip_folder(g_root / "Saves", P(to), &err)) set_status("Saves exported to " + to);
			else set_status(err, true);
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Import...", ImVec2(bw, px(36)))) ImGui::OpenPopup("import");
	if (ImGui::BeginPopup("import")) {
		std::string from;
		if (ImGui::Selectable("From a zip file...")) from = plat::pick_file("Import saves", "Zip file (*.zip)", "*.zip");
		if (ImGui::Selectable("From a folder...")) from = plat::pick_folder("Choose a folder holding saves");
		if (!from.empty()) {
			if (plat::ask_yes_no("Import saves", "Replace your current saves with these? A copy of the current ones goes to Save Backups first.")) {
				std::string msg;
				bool ok = import_saves(g_root, P(from), &msg);
				set_status(msg, !ok);
				g_saves_checked = -100;
			}
		}
		ImGui::EndPopup();
	}
	ImGui::EndDisabled();
#ifdef __APPLE__
    dim("Close the game before copying saves between Mac and Windows. Import backs up your current saves first.");
#else
	dim("To keep saves in step between machines, point Syncthing at the save folder. It holds nothing but saves. Close the game and let the sync finish before you play on another machine.");
#endif
	end_card();
}

static void page_play() {
    if(texture_busy()) { ImGui::BeginDisabled(); texture_panel(); ImGui::EndDisabled(); return; }
    if(room){multiplayer_panel();return;}
	bool running = g_game != 0;
	if (g_finished_banner) {
#ifdef __APPLE__
        dot_text(GOOD, "Setup finished. You can play now or import your HD texture ZIP under Artwork.");
#else
		std::string name = g_has_payload ? "Setup finished. The folder is ready to use, and you can delete this setup program." : "Setup finished.";
		dot_text(GOOD, name);
#endif
		ImGui::Spacing();
	}
	if (g_has_payload && g_game_build != APP_VERSION) {
		begin_card("build_update");
		heading("Update the installed game");
#ifdef __APPLE__
        dim("Rebuild in this portable folder using the new Mac build. Your saves and settings stay here.");
#else
		dim("Choose this folder in Setup to update. Your saves and settings stay.");
#endif
		ImGui::BeginDisabled(running);
		if (ImGui::Button("Update this install")) show_setup();
		ImGui::EndDisabled();
		end_card();
		ImGui::Spacing();
	}
	if (!running && !g_play_focused) { ImGui::SetKeyboardFocusHere(); g_play_focused = true; }   // (the controller starts on PLAY)
	bool launch = accent_button(running ? "Running..." : "PLAY", ImVec2(-1, px(64)), !running);
    bool prebuild = false;
    ImGui::BeginDisabled(running || g_game_build != APP_VERSION);
    prebuild = ImGui::Button("Pre-build shaders & play", ImVec2(-1, px(40)));
    ImGui::EndDisabled();
    dim(g_game_build != APP_VERSION ? "Update this install once to enable shader preparation." : "Waits for known and predicted shaders before play. The first run may take several minutes.");
    if (launch || prebuild) {
		std::string err;
		if (play(g_root, &err, nullptr, prebuild)) { set_status(""); g_finished_banner = false; plat::window_minimize(); }
		else set_status(err, true);
	}
	ImGui::Spacing();
	ImGui::BeginDisabled(running);
#ifndef __APPLE__
	multiplayer_panel();
#endif
    texture_panel();
    if(texture_busy()) { ImGui::EndDisabled(); return; }
#ifdef __APPLE__
    ImGui::EndDisabled();
    saves_panel(running);
    ImGui::BeginDisabled(running);
    multiplayer_panel();
#endif
    begin_card("play_display");
	heading("Game resolution");
	int display = g_play_display;
	if (book_display_picker(display)) {
		const bool saved = save_display(g_root, display);
		if (saved) g_play_display = display;
		set_status(saved ? "Resolution saved for the next launch." : "Could not save the display resolution.", !saved);
	}
	dim("Applies the next time you launch the game.");
	end_card();
	ImGui::Checkbox("Third-person camera (experimental)", &g_third_person);
	if (g_third_person) {
		dim("Look with the mouse, right stick or I/J/K/L. Home recenters.");
		dim("Walls may block the view. Press F3 to switch cameras.");
	}
	if (ImGui::CollapsingHeader("Cheats")) {
		ImGui::Checkbox("God mode (1 HP minimum)", &g_god_mode);
		ImGui::Checkbox("Infinite weapon durability", &g_durability);
		ImGui::Checkbox("Unlimited ammo", &g_ammo);
		ImGui::Checkbox("No Keys Required (US 1.01, single-player)", &g_no_keys);
		if (g_no_keys) dim("For this launch only. Open padlocks without spending keys. Back up Saves first.");
		ImGui::Checkbox("Instant reward unlocks", &g_instant);
		if (g_instant) dim("Max backpack, power attacks, artifacts and shop accessories. Includes all early rewards.");
		ImGui::Checkbox("Unlimited money", &g_money);
		ImGui::Checkbox("Free shop purchases", &g_free_shop);
		if (g_instant || g_money) dim("Back up Saves first. Upgrades and money can persist.");
		ImGui::BeginDisabled(g_instant);
		ImGui::Checkbox("Early weapons", &g_reward[0]);
		ImGui::Checkbox("Early artifacts", &g_reward[1]);
		ImGui::Checkbox("Early backpacks and power attacks", &g_reward[2]);
		ImGui::Checkbox("Unlock character accessories", &g_reward[3]);
		ImGui::EndDisabled();
		if (!g_free_shop && !g_instant && (g_reward[0] || g_reward[1] || g_reward[2]))
			dim("Available from Zone 1. Shop prices and random drops still apply.");
		if (g_reward[0] || g_reward[1] || g_reward[2] || g_reward[3])
			dim("Back up Saves first. Items you obtain may stay on your save.");
		ImGui::Checkbox("Teleport to zone (solo or co-op host)", &g_teleport);
		if (g_teleport) {
			ImGui::SetNextItemWidth(-130);
			ImGui::SliderInt("Destination", &g_destination, 1, 100, "Zone %d", ImGuiSliderFlags_AlwaysClamp);
			dim("Confirm the highlighted zone in Zone Select. Guests follow the host.");
			dim("Current Save may label the destination instead of your saved zone.");
		} else ImGui::Checkbox("Unlock Zones 1-100 (experimental)", &g_zones);
		if (g_zones || g_teleport) dim("Back up Saves first. Playing later zones may change saved progress.");
		ImGui::Checkbox("Modify attributes", &g_modify_stats);
		if (g_modify_stats) {
			static const char *const names[] = {"Strength", "Dexterity", "Vitality", "Agility", "Mind", "Intelligence"};
			dim("Back up Saves first. The game may save changed base stats.");
			dim("Set a stat to 0 to leave it unchanged.");
			for (int i = 0; i < 6; ++i) {
				ImGui::SetNextItemWidth(-130);
				ImGui::SliderInt(names[i], &g_stats[i], 0, 25, "%d", ImGuiSliderFlags_AlwaysClamp);
			}
		}
		ImGui::Checkbox("Lock karma", &g_lock_karma);
		if (g_lock_karma) {
			ImGui::Indent();
			if (ImGui::RadioButton("Keep starting karma", !g_custom_karma)) g_custom_karma = false;
			if (ImGui::RadioButton("Set a level", g_custom_karma)) g_custom_karma = true;
			if (g_custom_karma) {
				ImGui::SetNextItemWidth(-1);
				ImGui::SliderInt("##karma", &g_karma_level, 0, 100, "Karma  %d / 100", ImGuiSliderFlags_AlwaysClamp);
				dim("50 is neutral. The game may save your chosen level.");
			}
			ImGui::Unindent();
		}
		dim("Applies to the next launch only. Back up your saves before playing.");
	}
	ImGui::EndDisabled();
	ImGui::Spacing();
#ifndef __APPLE__
	saves_panel(running);
#endif
	ImGui::Spacing();
	begin_card("install");
	heading("This install");
	dim(S(g_root).c_str());
	float b2 = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3;
	if (ImGui::Button("Open folder", ImVec2(b2, px(36)))) plat::open_folder(S(g_root));
	ImGui::SameLine();
#ifndef __APPLE__
	if (ImGui::Button("Desktop shortcut", ImVec2(b2, px(36)))) {
		bool ok = plat::desktop_shortcut_make(S(g_root / P(LAUNCHER_NAME)));
		set_status(ok ? "Desktop shortcut made." : "Could not make the desktop shortcut.", !ok);
	}
	ImGui::SameLine();
#endif
	ImGui::BeginDisabled(running);
	if (g_has_payload) {
		if (ImGui::Button("Reinstall or update...", ImVec2(b2, px(36)))) show_setup();
	} else if (plat::can_add_to_steam()) {
		if (ImGui::Button("Add to Steam", ImVec2(b2, px(36)))) {
			bool ok = plat::add_to_steam(S(g_root / P(LAUNCHER_NAME)));
			set_status(ok ? "Sent to Steam. Look for it under Non-Steam in your library." : "Steam did not take it. In Desktop Mode, use Add to Steam on this file's menu.", !ok);
		}
	} else if (ImGui::Button("Project page", ImVec2(b2, px(36)))) plat::open_url(REPO_URL);
	ImGui::EndDisabled();
	dim("In the game: Alt+Enter for fullscreen, F10 for settings and key bindings, - and = for volume.");
	end_card();
	if (!g_status.empty()) {
		ImGui::Spacing();
		dot_text(g_status_bad ? BAD : GOOD, g_status);
	}
}
static void page_broken() {
	dot_text(BAD, "The Game folder is missing from this folder.");
	ImGui::Spacing();
	dim("This launcher needs the Game folder beside it. If you moved the launcher by itself, put it back. Otherwise run the setup program again: your Saves folder is kept.");
	ImGui::Spacing();
	if (ImGui::Button("Project page", ImVec2(px(160), px(36)))) plat::open_url(REPO_URL);
}

void app_frame() {
	if (g_auto_play && g_page == P_PLAY) {
		g_auto_play = false;
		std::string err;
		if (play(g_root, &err, nullptr, g_auto_prebuild)) plat::window_minimize(); else set_status(err, true);
	}
	if (g_game) {
		int code = 0;
		if (plat::game_finished(g_game, &code)) {
			g_game = 0;
			g_play_display = read_display(g_root);
			g_saves_checked = -100;
			plat::window_restore();
			if (code != 0) set_status("The game stopped with error code " + std::to_string(code) + ". Its log is Game/session.log.", true);
		}
	}
#ifdef __APPLE__
    if (!g_art_tried) {
        g_art_tried = true;
        const auto banner = P(plat::exe_path()) / "Contents/Resources/InstallBanner.png";
        g_art = plat::load_texture(S(banner), &g_art_w, &g_art_h);
    }
#else
	if (!g_art_tried && g_page == P_PLAY) {
		g_art_tried = true;
		fs::path sys = g_root / "Game" / "fs" / "app0" / "sce_sys" / "livearea" / "contents";
		std::error_code ec;
		for (const fs::path &p : {sys / "bg0.png", sys / "bg.png", g_root / "Game" / "fs" / "app0" / "sce_sys" / "pic0.png"}) {
			if (!fs::exists(p, ec)) continue;
			g_art = plat::load_texture(S(p), &g_art_w, &g_art_h);
			if (g_art) break;
		}
	}
#endif
	ImGuiViewport *v = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(v->Pos);
	ImGui::SetNextWindowSize(v->Size);
	ImGui::Begin("##main", 0, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings);
	header();
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGuiWindowFlags page_flags = 0;
#ifdef __APPLE__
    if (g_page == P_SETUP) page_flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
#endif
	ImGui::BeginChild("page", ImVec2(0, 0), ImGuiChildFlags_None, page_flags);
	ImGui::PopStyleColor();
	switch (g_page) {
	case P_SETUP: page_setup(); break;
	case P_PROGRESS: page_progress(); break;
	case P_PLAY: page_play(); break;
	case P_BROKEN: page_broken(); break;
	}
	ImGui::EndChild();
	ImGui::End();
}

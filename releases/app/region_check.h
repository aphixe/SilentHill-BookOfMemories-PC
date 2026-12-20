#pragma once
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>
#include <cstdint>

// Read only bounded metadata. Never include paths, arbitrary strings or file contents in reports.
namespace region {
namespace fs = std::filesystem;
struct Header {
	std::vector<uint8_t> b;
	Header(const fs::path &p, size_t limit) : b(limit) {
		std::ifstream in(p, std::ios::binary);
		in.read(reinterpret_cast<char *>(b.data()), limit);
		b.resize(in.gcount());
	}
	uint32_t u16(size_t p) const { return b.at(p) | (b.at(p+1) << 8); }
	uint32_t u32(size_t p) const { return u16(p) | (u16(p+2) << 16); }
	std::string field(const std::string &name) const {
		if (b.size()<20 || u32(0)!=0x46535000 || u32(16)>(b.size()-20)/16) return {};
		size_t keys=u32(8), data=u32(12);
		if (keys<20+16*u32(16) || data<keys || data>b.size()) return {};
		for (size_t i=0; i<u32(16); ++i) {
			size_t p=20+i*16, k=keys+u16(p), v=data+u32(p+12), n=u32(p+4);
			if (k+name.size()>=data || b[k+name.size()] || !std::equal(name.begin(),name.end(),b.begin()+k)) continue;
			if (!n || n>48 || v+n>b.size() || b[v+n-1]) return {};
			return std::string(b.begin()+v,b.begin()+v+n-1);
		}
		return {};
	}
};

inline std::string layout(const Header &f, const std::string &version, bool eu) {
	const char *unknown="Layout unavailable. Try the installed Vita3K game folder if available.\n";
	if (f.b.size()<128 || f.u32(0)!=0x00454353 || f.u32(68) || f.u32(76)) return unknown;
	size_t h=f.u32(64), table=f.u32(72);
	if (h<128 || h+52>f.b.size() || f.u32(h)!=0x464c457f || f.u16(h+4)!=0x101 ||
	    f.u16(h+18)!=40 || f.u16(h+42)!=32) return unknown;
	size_t count=f.u16(h+44);
	if (!count || count>32 || table<h+52 || table+32*count>f.b.size()) return unknown;
	const uint32_t reference[4][2][4]={
		{{0x81000000,7120388,7120944,5},{0x816cb000,207684,13068204,6}},
		{{0x81000000,6981500,6982056,5},{0x816a9000,206948,12974332,6}},
		{{0x81000000,6975580,6976136,5},{0x816a8000,206948,12974268,6}},
		{{0x81000000,7120492,7121048,5},{0x816cb000,207684,13068284,6}}
	};
	bool patch=version=="1.01";
	auto entry=f.u32(h+24);
	bool match=entry==(eu?(patch?0x5851ac:0x569308):patch?0x5851ec:0x567d64);
	std::ostringstream out;
	out<<"Entry 0x"<<std::hex<<entry<<"\n";
	size_t loads=0;
	for (size_t i=0; i<count; ++i) {
		size_t p=table+32*i;
		if (f.u32(p)!=1) continue;
		uint32_t row[]={f.u32(p+8),f.u32(p+16),f.u32(p+20),f.u32(p+24)};
		if (row[1]>row[2] || uint64_t(row[0])+row[2]>0x100000000ULL) return unknown;
		if (loads>=2 || !std::equal(row,row+4,reference[eu ? !patch : 2 + patch][loads])) match=false;
		++loads;
		out<<"Load 0x"<<std::hex<<row[0]<<std::dec<<" file "<<row[1]<<" memory "<<row[2]<<" flags "<<row[3]<<"\n";
	}
	if (!loads) return unknown;
	if (eu) out<<(version!="1.00" && !patch ? "No EU reference for this version" : match && loads==2 ? "Matches EU header" : "Differs from EU header")<<"\n";
	else out<<(version!="1.00" && !patch ? "No US reference" : match && loads==2 ? "Matches US header" : "Differs from US header")<<"\n";
	return out.str();
}

struct Result { bool identified; std::string report; };
inline unsigned package_part(const fs::path &path) {
	std::error_code ec;
	auto size = fs::file_size(path, ec);
	if (ec || size < 128) return 0;
	Header h(path, 65536);
	if (h.b.size() < 128 || h.u32(0) != 0x474b507f) return 0;
	auto be = [&](size_t p) -> uint32_t {
		return (uint32_t(h.b[p]) << 24) | (uint32_t(h.b[p+1]) << 16) |
		       (uint32_t(h.b[p+2]) << 8) | h.b[p+3];
	};
	if ((uint64_t(be(24)) << 32 | be(28)) != size || be(32)) return 0;
	size_t end = be(36), p = be(8);
	if (end > h.b.size() || p < 128 || be(12) > 128) return 0;
	for (unsigned i = 0; i < be(12); ++i) {
		if (p + 8 > end) return 0;
		size_t type = be(p), length = be(p+4);
		p += 8;
		if (length > end - p) return 0;
		if (type == 14 && length >= 8) {
			size_t offset = be(p), bytes = be(p+4);
			if (offset < p+length || offset > end || bytes > end-offset) return 0;
			std::string id(h.b.begin()+48, h.b.begin()+84);
			h.b.resize(offset+bytes);
			h.b.erase(h.b.begin(), h.b.begin()+offset);
			if (h.field("TITLE_ID") != "PCSB00115" || h.field("CONTENT_ID") != id) return 0;
			auto cat = h.field("CATEGORY");
			if (id == "EP0101-PCSB00115_00-SILENTHILLBOOKD1" && cat == "ac" && h.field("VERSION") == "01.00") return 4;
			if (id != "EP0101-PCSB00115_00-SILENTHILLBOOKOM") return 0;
			if (cat == "gd" && h.field("APP_VER") == "01.00") return 1;
			if (cat == "gp" && h.field("APP_VER") == "01.01") return 2;
			return 0;
		}
		p += length;
	}
	return 0;
}

// Only inspect package headers in the selected folder and its immediate subfolders.
inline Result packages(const fs::path &folder) {
	std::error_code ec;
	unsigned parts = 0, count = 0, visited = 0;
	bool invalid = false;
	fs::recursive_directory_iterator it(folder, ec), last;
	for (; !ec && it != last; it.increment(ec)) {
		if (++visited > 2048) return {false,"Too many entries. Select a smaller game folder."};
		if (it.depth() || it->is_symlink(ec)) it.disable_recursion_pending();
		auto ext = it->path().extension();
		if ((ext != ".pkg" && ext != ".PKG") || it->is_symlink(ec) || !it->is_regular_file(ec)) continue;
		if (++count > 16) return {false,"Select only the game's package folders."};
		auto part = package_part(it->path());
		if (!part || (parts & part)) invalid = true;
		parts |= part;
	}
	if (ec) return {false,"Cannot read the selected folder."};
	if (!count) return {false,"Missing sce_sys/param.sfo or package files. Select the game folder."};
	std::ostringstream out;
	out << "EU PCSB00115 package check (metadata only)\n";
	for (unsigned i = 0; i < 3; ++i) {
		const char *labels[] = {"Base 1.00", "Update 1.01", "Expansion Pack 1.00"};
		out << labels[i] << ((parts & (1u<<i)) ? " found\n" : " missing\n");
	}
	if (invalid) out << "Duplicate, damaged or unrelated package detected.\n";
	if ((parts & 6) == 4) out << "The Expansion Pack requires update 1.01.\n";
	out << "Choose the extracted EU v1.00 base folder to install.\n";
	return {parts == 7 && !invalid, out.str()};
}
inline Result inspect_single(const fs::path &folder) {
	std::error_code ec;
	fs::path root;
	if (folder.empty()) return {false,"Choose a game folder."};
	for (auto rel : {"","PCSB00115","PCSE00011","app/PCSB00115","app/PCSE00011","ux0/app/PCSB00115","ux0/app/PCSE00011","app0"}) {
		auto dir=folder/rel;
		if (!fs::is_regular_file(dir/"sce_sys/param.sfo",ec)) continue;
		if (!root.empty()) return {false,"Multiple editions found. Choose one title folder."};
		root=dir;
		if (!*rel) break;
	}
	if (root.empty()) return packages(folder);
	Header sfo(root/"sce_sys/param.sfo",65536);
	auto id=sfo.field("TITLE_ID"), ver=sfo.field("APP_VER"), cat=sfo.field("CATEGORY");
	if (ver.size()==5 && ver[0]=='0') ver.erase(0,1);
	if ((id!="PCSB00115" && id!="PCSE00011") || (cat!="gd" && cat!="gp") ||
	    ver.size()!=4 || ver[1]!='.' || ver.find_first_not_of("0123456789.")!=std::string::npos || ver.rfind('.')!=1)
		return {false,"Unknown or invalid game metadata. Choose the base game or patch folder."};
	bool eu=id=="PCSB00115";
	std::ostringstream out;
	out<<"Book of Memories | "<<(eu?"EU ":"US ")<<id<<" | "<<(cat=="gp"?"patch ":"base ")<<ver<<"\n";
	if (eu) out << (cat=="gd" && ver=="1.00" ? "EU base game. Setup verifies the executable during installation.\n" : "Select the v1.00 base game first, then add v1.01 under Update and Expansion Pack.\n");
	out<<"Header check only. Game code and gameplay untested.\n";
	bool complete=true, knownEU=eu && cat=="gd" && ver=="1.00";
	for (auto file : {"eboot.bin","language.pod","common.pod"}) {
		auto path=root/file;
		out<<file<<" ";
		auto size=fs::file_size(path,ec);
		if (ec && cat=="gp" && file[0]=='c') { out<<"optional for patch\n"; continue; }
		if (ec || size<4 || !fs::is_regular_file(path,ec)) { out<<"missing or incomplete\n"; complete=false; continue; }
		if (file[0]=='e' && size!=3807536) knownEU=false;
		if (file[0]=='l' && size!=1437989) knownEU=false;
		Header f(path, file[0]=='e'?4096:4);
		if (f.b.size()<4) { out<<"unreadable\n"; complete=false; continue; }
		out<<size<<" bytes ";
		if (file[0]=='e') out<<(f.u32(0)==0x00454353?"SCE":"unknown format")<<"\n"<<layout(f,ver,eu);
		else out<<(f.u32(0)==0x35444f50?"POD5":"unknown format")<<"\n";
	}
	if (complete && knownEU) out<<"Program and language sizes match the reported EU 1.00 backup.\n";
	out<<"Sound banks";
	for (std::string lang : {"de","en","es","fr","it","ja","mx","pt"})
		if (fs::is_regular_file(root/("pp2"+lang+"snd.pod"),ec)) out<<" "<<lang;
	out<<"\n";
	return {complete,out.str()};
}

inline Result inspect(const fs::path &folder) {
	if (folder.empty()) return inspect_single(folder);
	std::error_code ec;
	auto ux = fs::is_directory(folder/"ux0/app",ec) ? folder/"ux0" : folder;
	auto base = ux/"app/PCSB00115";
	if (!fs::is_directory(base,ec)) return inspect_single(folder);
	auto patch = ux/"patch/PCSB00115";
	auto dlc = ux/"addcont/PCSB00115/SILENTHILLBOOKD1";
	auto check = [](const fs::path &dir, const char *category, const char *version) {
		Header sfo(dir/"sce_sys/param.sfo",65536);
		bool addon = std::string(category) == "ac";
		return sfo.field("TITLE_ID") == "PCSB00115" && sfo.field("CATEGORY") == category &&
		       sfo.field(addon ? "VERSION" : "APP_VER") == version &&
		       sfo.field("CONTENT_ID") == (addon ? "EP0101-PCSB00115_00-SILENTHILLBOOKD1" :
		                                         "EP0101-PCSB00115_00-SILENTHILLBOOKOM");
	};
	if (!check(base,"gd","01.00")) return {false,"Missing or mismatched EU base metadata."};
	auto result = inspect_single(base);
	bool updated = false;
	if (fs::is_directory(patch,ec)) {
		if (!check(patch,"gp","01.01")) return {false,result.report+"Mismatched EU update.\n"};
		auto part = inspect_single(patch);
		result.report += part.report;
		updated = part.identified;
		result.identified &= updated;
	} else result.report += "EU update absent.\n";
	if (fs::is_directory(dlc,ec)) {
		auto size = fs::file_size(dlc/"data.dat",ec);
		if (ec || !size || !check(dlc,"ac","01.00"))
			return {false,result.report+"Incomplete or mismatched EU Expansion Pack.\n"};
		result.report += "EU Expansion Pack metadata and data.dat present.\n";
		if (!updated) return {false,result.report+"The Expansion Pack requires update 1.01.\n"};
	} else result.report += "EU Expansion Pack absent.\n";
	return result;
}
}

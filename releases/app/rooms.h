#pragma once
#include <array>
#include <memory>
#include <random>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <bcrypt.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>
#endif

// One private room per host. The short-lived TCP connection assigns seats.
// The game owns the separate UDP sockets after startup.
namespace rooms {
#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket invalid = INVALID_SOCKET;
static void drop(Socket s) { closesocket(s); }
#else
using Socket = int;
constexpr Socket invalid = -1;
static void drop(Socket s) { close(s); }
#endif
struct Stream {
    Socket fd = invalid;
    ~Stream(){ if(fd != invalid) drop(fd); }
    Stream() = default;
    Stream(const Stream&) = delete;
    void setup(Socket s) {
        fd=s;
        if(fd==invalid) throw std::runtime_error("Could not open a room connection.");
#ifdef _WIN32
        u_long on=1;
        if(ioctlsocket(fd,FIONBIO,&on)) throw std::runtime_error("Socket setup failed.");
#else
        if(fcntl(fd,F_SETFL,O_NONBLOCK)<0) throw std::runtime_error("Socket setup failed.");
#endif
    }
};
static bool tail(uint32_t ip){return ntohl(ip)>>22==0x191;}
static bool private_ip(uint32_t ip){
    auto v=ntohl(ip);
    return (v>>24)==10 || (v>>20)==0xac1 || (v>>16)==0xc0a8;
}
struct Network {
    uint32_t local=0, mask=0;
    bool accepts(uint32_t ip) const {
        if(!mask) return tail(ip);
        return private_ip(ip) && ((local^ip)&mask)==0 &&
               (ip==local || ((ip&~mask)!=0 && (ip&~mask)!=~mask));
    }
};
static Network local_ip(bool lan,uint32_t host){
    Network best{};
    int rank=-1;
    auto consider=[&](uint32_t ip,uint32_t mask,bool vpn,int priority){
        if(!lan){
            if(vpn && tail(ip)) best={ip,0};
            return;
        }
        Network net{ip,mask};
        if(vpn || !mask || !private_ip(ip) || (host && !net.accepts(host)))return;
        if(ip==host) priority+=10;
        if(priority>rank){ best=net; rank=priority; }
    };
#ifdef _WIN32
    static const bool ready=[](){ WSADATA data; return WSAStartup(MAKEWORD(2,2),&data)==0; }();
    if(!ready) throw std::runtime_error("Windows networking unavailable.");
    ULONG size=16384;
    std::vector<unsigned char> buf(size);
    for(int attempt=0;attempt<3;attempt++){
        buf.resize(size);
        auto first=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
        auto r=GetAdaptersAddresses(AF_INET,GAA_FLAG_INCLUDE_GATEWAYS,nullptr,first,&size);
        if(r==ERROR_BUFFER_OVERFLOW) continue;
        if(r!=NO_ERROR) break;
        for(auto p=first;p;p=p->Next){
            if(p->OperStatus!=IfOperStatusUp) continue;
            for(auto u=p->FirstUnicastAddress;u;u=u->Next){
                auto a=reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr);
                unsigned bits=u->OnLinkPrefixLength;
                if(a && a->sin_family==AF_INET && bits<=32)
                    consider(a->sin_addr.s_addr,bits?htonl(0xffffffffu<<(32-bits)):0,
                             p->FriendlyName && wcsstr(p->FriendlyName,L"Tailscale"),p->FirstGatewayAddress?2:1);
            }
        }
        break;
    }
#else
    ifaddrs *list=nullptr;
    if(!getifaddrs(&list)){
        for(auto p=list;p;p=p->ifa_next){
            if(!p->ifa_addr || !p->ifa_netmask || p->ifa_addr->sa_family!=AF_INET || !(p->ifa_flags&IFF_UP))continue;
            consider(reinterpret_cast<sockaddr_in*>(p->ifa_addr)->sin_addr.s_addr,
                     reinterpret_cast<sockaddr_in*>(p->ifa_netmask)->sin_addr.s_addr,
                     !strcmp(p->ifa_name,"tailscale0"),p->ifa_name[0]=='e'||p->ifa_name[0]=='w'?2:1);
        }
        freeifaddrs(list);
    }
#endif
    if(best.local)return best;
    if(lan)throw std::runtime_error("No matching private LAN. Connect to the same Wi-Fi or Ethernet network.");
    throw std::runtime_error("Connect Tailscale first, then try again.");
}
using Ticket=std::array<unsigned char,20>;
static constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
static std::string encode(const Ticket &t){
    unsigned acc=0,bits=0;
    std::string s;
    for(auto b:t){
        acc=(acc<<8)|b; bits+=8;
        while(bits>=6){bits-=6; s+=alphabet[(acc>>bits)&63];}
    }
    if(bits) s+=alphabet[(acc<<(6-bits))&63];
    return s;
}
static Ticket decode(const std::string &s){
    Ticket t{};
    unsigned acc=0,bits=0,n=0;
    if(s.size()!=27) throw std::runtime_error("Paste the full 27-character invite.");
    for(char ch:s){
        auto p=std::strchr(alphabet,ch);
        if(!ch || !p) throw std::runtime_error("Invalid invite code.");
        acc=(acc<<6)|unsigned(p-alphabet); bits+=6;
        if(bits>=8){bits-=8;t[n++]=static_cast<unsigned char>(acc>>bits);}
    }
    if(encode(t)!=s) throw std::runtime_error("Invalid invite code.");
    return t;
}
using Clock=std::chrono::steady_clock;
struct Room {
    std::atomic<bool> cancel{false}, done{false};
    std::atomic<int> players{1};
    std::string invite, error;
    plat::Env env;
    int total=0;
    Network network;
    std::thread worker;
    ~Room(){ cancel=true; if(worker.joinable())worker.join(); }
    bool wait(Socket s, bool writing, Clock::time_point until){
        while(!cancel && Clock::now()<until){
            fd_set f; FD_ZERO(&f); FD_SET(s,&f);
            timeval timeout{0,100000};
            int r=select(int(s+1),writing?nullptr:&f,writing?&f:nullptr,nullptr,&timeout);
            if(r) return r>0;
        }
        return false;
    }
    bool transfer(Socket s,bool writing,void *data,int length,int seconds){
        auto end=Clock::now()+std::chrono::seconds(seconds);
        char *p=static_cast<char*>(data);
        while(length>0){
            if(!wait(s,writing,end))return false;
#ifdef _WIN32
            constexpr int flags=0;
#else
            constexpr int flags=MSG_NOSIGNAL;
#endif
            int n=writing?send(s,p,length,flags):recv(s,p,length,0);
            if(n<=0)return false;
            p+=n; length-=n;
        }
        return true;
    }
    void connect_room(uint32_t local,Ticket t){
        Stream link, guests[3];
        link.setup(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
        sockaddr_in addr{}; addr.sin_family=AF_INET; addr.sin_addr.s_addr=local;
        addr.sin_port=htons(total?43759:0);
        if(bind(link.fd,reinterpret_cast<sockaddr*>(&addr),sizeof addr))
            throw std::runtime_error("Cannot open the room. Check for another host.");
        unsigned char roster[18]={};
        if(total){
            if(listen(link.fd,4))throw std::runtime_error("Cannot accept players.");
            memcpy(roster+2,&local,4);
            roster[1]=total;
            auto limit=Clock::now()+std::chrono::seconds(180);
            for(int i=1;i<total;){
                if(!wait(link.fd,false,limit))throw std::runtime_error("Room timed out. Create a new invite.");
                sockaddr_in from{};
#ifdef _WIN32
                int len=sizeof from;
#else
                socklen_t len=sizeof from;
#endif
                Stream incoming;
                incoming.setup(accept(link.fd,reinterpret_cast<sockaddr*>(&from),&len));
                unsigned char key[16];
                if(!network.accepts(from.sin_addr.s_addr)||!transfer(incoming.fd,false,key,16,4)||memcmp(key,t.data()+4,16))continue;
                memcpy(roster+2+4*i,&from.sin_addr.s_addr,4);
                std::swap(guests[i-1].fd,incoming.fd);
                players=++i;
            }
            for(int i=1;i<total;i++){
                roster[0]=i;
                if(!transfer(guests[i-1].fd,true,roster,2+4*total,5))throw std::runtime_error("Guest disconnected. Host again.");
            }
            roster[0]=0;
        }else{
            memcpy(&addr.sin_addr.s_addr,t.data(),4);
            if(!network.accepts(addr.sin_addr.s_addr))throw std::runtime_error("Invalid network invite.");
            addr.sin_port=htons(43759);
            connect(link.fd,reinterpret_cast<sockaddr*>(&addr),sizeof addr);
            if(!transfer(link.fd,true,t.data()+4,16,10)||!transfer(link.fd,false,roster,2,190))
                throw std::runtime_error("Room unavailable. Check network access and the invite.");
            if(roster[1]<2||roster[1]>4||!roster[0]||roster[0]>=roster[1]||
               !transfer(link.fd,false,roster+2,4*roster[1],5)||memcmp(roster+2,t.data(),4)||
               memcmp(roster+2+4*roster[0],&local,4))throw std::runtime_error("Invalid room roster.");
        }
        std::string peers,key;
        for(int i=0;i<roster[1];i++){
            uint32_t ip; memcpy(&ip,roster+2+4*i,4);
            char text[INET_ADDRSTRLEN];
            if(!network.accepts(ip)||!inet_ntop(AF_INET,&ip,text,sizeof text))throw std::runtime_error("Invalid room endpoint.");
            if(i) peers+=',';
            peers+=text;
        }
        for(int i=4;i<20;i++){char hex[3];snprintf(hex,3,"%02x",t[i]);key+=hex;}
        env={{"BOM_PEERS",peers},{"BOM_ROOM",key},{"SH_SLOT",std::to_string(roster[0])},{"RECOMP_ONLINE","0"},{"BOM_LAN_MASK",std::to_string(ntohl(network.mask))}};
    }
    void start(int count,const std::string &code,bool lan){
        total=count;
        if(count && (count<2||count>4))throw std::runtime_error("Choose 2 to 4 players.");
        Ticket t{};
        if(!count)t=decode(code);
        uint32_t host=0;
        if(!count){
            memcpy(&host,t.data(),4);
            lan=private_ip(host);
            if(!lan && !tail(host))throw std::runtime_error("Invalid room address.");
        }
        network=local_ip(lan,host);
        uint32_t ip=network.local;
        if(count){
            memcpy(t.data(),&ip,4);
#ifdef _WIN32
            if(BCryptGenRandom(nullptr,t.data()+4,16,BCRYPT_USE_SYSTEM_PREFERRED_RNG))throw std::runtime_error("Invite generation failed.");
#else
            std::random_device random;
            for(int i=4;i<20;i++)t[i]=random();
#endif
            invite=encode(t);
        }
        worker=std::thread([this,ip,t]{
            try{connect_room(ip,t);}catch(const std::exception &e){error=e.what();}
            done=true;
        });
    }
};
}

// Read only the two local POD5 entries requested as loose files by Ad Hoc loading.
namespace rooms {
static void extract(const fs::path &app,const fs::path &out,const std::string &archive,const std::string &entry,const char *leaf){
    std::ifstream f;
    auto lower=[](std::string s){for(char &c:s)if(c>='A'&&c<='Z')c+='a'-'A';return s;};
    for(auto &p:fs::directory_iterator(app)){
        if(lower(p.path().filename().u8string())==archive){f.open(p.path(),std::ios::binary);break;}
    }
    uint32_t h[69]={};
    if(!f.read(reinterpret_cast<char*>(h),sizeof h)||memcmp(h,"POD5",4)||h[22]>100000||h[68]>16000000)
        throw std::runtime_error("Missing or invalid "+archive+". Check your game installation.");
    f.seekg(h[66]);
    std::vector<std::array<uint32_t,8>> index(h[22]);
    std::string paths(h[68],0);
    if(!f.read(reinterpret_cast<char*>(index.data()),32*index.size())||!f.read(paths.data(),paths.size()))
        throw std::runtime_error("Incomplete "+archive);
    for(auto &row:index){
        if(row[0]>=paths.size()||row[1]!=row[3]||!row[1]||row[1]>4194304)continue;
        std::string path=lower(paths.substr(row[0],entry.size()+1));
        std::replace(path.begin(),path.end(),'\\','/');
        if(path.size()!=entry.size()+1||path.back()!=0||path.compare(0,entry.size(),entry))continue;
        f.seekg(row[2]);
        std::vector<char> data(row[1]);
        if(!f.read(data.data(),data.size()))break;
        std::ofstream file(out/leaf,std::ios::binary|std::ios::trunc);
        file.write(data.data(),data.size());
        file.close();
        if(!file)throw std::runtime_error("Cannot prepare multiplayer files.");
        return;
    }
    throw std::runtime_error("Game archive is missing "+entry);
}
static void prepare(const fs::path &game,plat::Env &env){
    fs::path app=game/"fs";
    for(auto &e:env)if(e.first=="RECOMP_FS")app=game/fs::u8path(e.second);
    app/="app0";
    const auto out=fs::absolute(game/"room-cache");
    fs::create_directories(out);
    extract(app,out,"pp2general.pod","art/fx/dfx_spark.tex","dfx_spark.tex");
    extract(app,out,"pp2world_fire.pod","sets/world_fire.bst","world_Fire.bst");
    env.push_back({"BOM_ROOM_FILES",out.u8string()});
}
}

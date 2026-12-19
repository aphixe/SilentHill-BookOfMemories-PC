/* Experimental, explicit four-slot roster. Only matching calls, no public discovery. */
static struct sockaddr_in room_peer[4];
static int seats;
static int room_fd=-1, slot=-1, active, tick, joined, busy;
static uint32_t room_cb;
static unsigned char hello[68], room_key[32];
static uint32_t room_id(int i) { return htonl(0x0a000001u+i); }

static int room_setup(void) {
    if (slot>=0) return 1;
    const char *id=getenv("SH_SLOT"), *key=getenv("BOM_ROOM"), *hosts=getenv("BOM_PEERS");
    if (!id || strlen(id)!=1 || *id<'0'||*id>'3'||!key||strlen(key)!=32||!hosts) return 0;
    const char *mode=getenv("BOM_LAN_MASK");
    uint32_t mask=mode?(uint32_t)strtoul(mode,NULL,10):0;
    char list[80];
    if(strlen(hosts)>=sizeof list) return 0;
    strcpy(list,hosts);
    char *ip=list;
    for(int i=0;i<4;i++){
        char *next=strchr(ip,',');
        if(next) *next++=0;
        seats=i+1;
        struct sockaddr_in *a=&room_peer[i];
        a->sin_family=AF_INET; a->sin_port=htons(43760+i);
        if(inet_pton(AF_INET,ip,&a->sin_addr)!=1) return 0;
        uint32_t v=ntohl(a->sin_addr.s_addr);
        if(mask){
            if((v>>24)!=10 && (v>>20)!=0xac1 && (v>>16)!=0xc0a8) return 0;
            if((v ^ ntohl(room_peer[0].sin_addr.s_addr)) & mask) return 0;
        }else if(v!=0x7f000001 && (v>>22)!=0x191) return 0;
        if(!next) break;
        if(i==3) return 0;
        ip=next;
    }
    if(*id-'0'>=seats || seats<2) return 0;
    memcpy(room_key,key,32);
    slot=*id-'0';
    return 1;
}
static void h_netctl_adhoc_state(Cpu *c){ if(A0) WR32(A0, room_setup()?3:0); RET(0); }
static void room_addr(Cpu *c){ if(!room_setup()||!A0){ RET(0x80412101);return;} WR32(A0,room_id(slot)); RET(0); }
static void room_create(Cpu *c){
    if(slot<0 || A0!=(slot?2:1)){ RET(-1);return; }
    room_cb=RD32(c->r[13]+16);
    RET(1);
}
static pthread_t room_worker;
static int matching;
static void *room_receive(void *unused);
struct RoomEvent { int from, type, size; unsigned char data[2048]; };
static struct RoomEvent events[64];
static unsigned head,tail;
static pthread_mutex_t room_lock=PTHREAD_MUTEX_INITIALIZER;
static void room_stop(Cpu *c){
    matching=0;
    fprintf(stderr,"ROOM matching stopped, keeping gameplay active\n");
    RET(0);
}
static void room_disconnect(Cpu *c){
    matching=0;
    if(active){
        __atomic_store_n(&active,0,__ATOMIC_RELEASE);
        pthread_join(room_worker,0);
    }

    if(room_fd>=0) CLOSESOCK(room_fd);
    room_fd=-1;
    RET(0);
}
static void room_start(Cpu *c){
    if(active) room_disconnect(c);
    if(!room_cb||slot<0||room_fd>=0||RD32(c->r[13])!=68){RET(-1);return;}
    memcpy(hello,G(RD32(c->r[13]+4)),68);
    room_fd=(int)socket(AF_INET,SOCK_DGRAM,0);
    if(room_fd<0||bind(room_fd,(struct sockaddr*)&room_peer[slot],sizeof room_peer[0])) goto failed;
#ifdef _WIN32
    u_long nb=1;
    if(ioctlsocket(room_fd,FIONBIO,&nb)) goto failed;
#else
    if(fcntl(room_fd,F_SETFL,O_NONBLOCK)<0) goto failed;
#endif
    head=tail=0;
    active=matching=1; tick=joined=0;
    if(pthread_create(&room_worker,0,room_receive,0)){active=0;goto failed;}
    fprintf(stderr,"ROOM start slot %d callback %x\n",slot,room_cb);
    RET(0); return;
failed:
    fprintf(stderr,"ROOM bind failed\n");
    room_disconnect(c); RET(-1);
}
static int room_send(int i,int event,const void *data,int size){
    if(!active||size<0||size>2048||i<0||i>=seats||i==slot) return -1;
    unsigned char buf[2081];
    memcpy(buf,room_key,32);buf[32]=event;memcpy(buf+33,data,size);
    return sendto(room_fd,(const char*)buf,size+33,0,(struct sockaddr*)&room_peer[i],sizeof room_peer[i])==size+33?0:-1;
}
static int room_index(uint32_t id){
    for(int i=0;i<4;i++) if(id==room_id(i)) return i;
    return -1;
}
static void room_select(Cpu *c){
    int i=room_index(RD32(A1));
    int r=room_send(i,slot?2:6,G(A3),A2);
    if(!r) joined|=1<<i;
    fprintf(stderr,"ROOM select %d bytes %u result %d\n",i,A2,r);
    RET(r);
}
static void room_data(Cpu *c){
    int i=room_index(RD32(A1));
    RET(room_send(i,11,G(A3),A2));
}
static void room_members(Cpu *c){
    int n=0;
    for(int i=0;i<4 && n<RD32(A1) && n<4;i++) if(i==slot||(joined&(1<<i))){
        WR32(A2+n*4,room_id(i)); n++;
    }
    WR32(A1,n); RET(0);
}
/* Matching is menu-scoped. RakNet still needs datagrams during blocking joins and loads. */
static void *room_receive(void *unused){
    while(__atomic_load_n(&active,__ATOMIC_ACQUIRE)){
        if(wait_readable(room_fd,10)<=0) continue;
        unsigned char buf[2082];
        struct sockaddr_in from; socklen_t l=sizeof from;
        int n=recvfrom(room_fd,(char*)buf,sizeof buf,0,(struct sockaddr*)&from,&l);
        if(n<0) continue;
        if(n<33||n>2081||memcmp(buf,room_key,32)) continue;
        int i=ntohs(from.sin_port)-43760;
        if(i<0||i>=seats||i==slot||from.sin_addr.s_addr!=room_peer[i].sin_addr.s_addr) continue;
        int ev=buf[32];n-=33;
        if(ev==20 && n>=6 && buf[33]=='N' && buf[34]=='P'){
            net_ov_dgram(room_id(i),3658,3658,buf+33,n);
            continue;
        }
        pthread_mutex_lock(&room_lock);
        if(tail-head<64){
            struct RoomEvent *e=&events[tail++%64];
            e->from=i; e->type=ev; e->size=n;
            memcpy(e->data,buf+33,n);
        }
        pthread_mutex_unlock(&room_lock);
    }
    return NULL;
}
static void room_peers(Cpu *c){
    if(!active||!A0){RET(0x80412101);return;}
    unsigned count=0, capacity=A1?RD32(A0):4;
    for(int i=0;i<seats && count<capacity;i++){
        if(i==slot) continue;
        if(A1){
            uint32_t row=A1+80*count;
            memset(G(row),0,80);
            WR32(row,room_id(i));
            snprintf((char*)G(row+4),16,"Player%d",i+1);
            WR32(row+52,1);
        }
        count++;
    }
    WR32(A0,count); RET(0);
}
void sh_room_poll(Cpu *c){
    if(!matching||busy) return;
    busy=1;
    if(!slot && tick++%15==0) for(int i=1;i<seats;i++) if(!(joined&(1<<i))) room_send(i,1,hello,68);
    for(int j=0;j<12 && matching;j++){
        pthread_mutex_lock(&room_lock);
        if(head==tail){pthread_mutex_unlock(&room_lock);break;}
        struct RoomEvent e=events[head++%64];
        pthread_mutex_unlock(&room_lock);
        int ev=e.type,i=e.from,n=e.size;
        if(!((ev==1&&!i&&!joined&&n==68)||(ev==2&&!slot&&n==44)||(ev==6&&!i&&n==2&&joined)||(ev==11&&(joined&(1<<i))&&n>=4))) continue;
        Cpu parent=*c;
        parent.r[13]=(c->r[13]-2112)&~7u;
        uint32_t addr=parent.r[13];
        WR32(addr,room_id(i));
        memset(G(addr+8),0,2048);
        memcpy(G(addr+8),e.data,n);
        WR32(addr-512,addr+8);
        if(ev!=1||!tick++) fprintf(stderr,"ROOM event %d from %d bytes %d\n",ev,i,n);
        if(ev==11) fprintf(stderr,"ROOM payload type %u\n",RD32(addr+8));
        guest_call4(&parent,room_cb,1,ev,addr,n);
        if(active && (ev==6 || ev==2) && (joined&(1<<i))){
            WR32(addr,room_id(i));
            WR32(addr-512,0);
            guest_call4(&parent,room_cb,1,7,addr,0);
            fprintf(stderr,"ROOM established %d\n",i);
        }
    }
    busy=0;
}

static int room_target(const struct sockaddr_in *to){
    if(!active || ntohs(to->sin_port)!=3658) return -1;
    return room_index(to->sin_addr.s_addr);
}

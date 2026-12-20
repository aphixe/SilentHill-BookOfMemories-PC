/* Optional Book of Memories rewards. Keep POD5 sizes and offsets intact so
 * FIOS can split or repeat reads anywhere without touching installed data. */
typedef struct RewardTable {
	uint32_t start, size;
	struct RewardTable *next;
	char data[];
} RewardTable;
static RewardTable *reward_fd[4096];
static unsigned reward_mask;

static int reward_accessories(char *data, size_t size) {
	char *row = strchr(data, '\n');
	if (!row || !strstr(data, "Acquisition Type")) return 0;
	int count = 0;
	for (char *s = row; (s = strstr(s, "\"SHOP\"")); s += 6) count++;
	/* These tables are positional. Reclaim the extra three bytes per
	 * DEFAULT from the unused column labels, preserving the column count. */
	const char *labels = strstr(data, "DLC Version") ? "\"Tag\",\"F\",\"M\",\"Type\",\"Get\",\"D" : "\"Tag\",\"F\",\"M\",\"Type\",\"G";
	int width = (int)(row - data) - count * 3;
	if (!count || width < (int)strlen(labels)+2 || width > 256) return 0;
	char *dst = data;
	memcpy(dst, labels, strlen(labels));
	memset(dst + strlen(labels), 'x', width - strlen(labels));
	dst += width;
	dst[-2] = '"'; dst[-1] = '\r';
	char *src = row, *match;
	while ((match = strstr(src, "\"SHOP\""))) {
		memmove(dst, src, match-src);
		dst += match-src;
		memcpy(dst, "\"DEFAULT\"", 9);
		dst += 9;
		src = match + 6;
	}
	memmove(dst, src, data + size - src);
	return count;
}

static int reward_equipment(char *data, unsigned mask) {
	if (!strstr(data, "First Floor Available") || !strstr(data, "Store Availability (Floor)")) return 0;
	int changed = 0;
	for (char *line = strchr(data, '\n'); line && *++line; line = strchr(line, '\n')) {
		char *fields[64] = {line};
		int n = 1, quoted = 0;
		for (char *s = line; *s && *s != '\n'; s++) {
			if (*s == '"') quoted ^= 1;
			if (!quoted && *s == ',' && n < 64) fields[n++] = s+1;
		}
		if (quoted || (n != 60 && n != 62)) continue;
		unsigned type = !strncmp(fields[6], "\"weapon\",", 9) ? 1 :
		                !strncmp(fields[6], "\"artifact\",", 11) ? 2 :
		                !strncmp(fields[6], "\"item\",", 7) ? 4 : 0;
		int edits = 0;
		if (mask & 16) {
			char *price = fields[n-13], *end_price = fields[n-12]-1;
			if (end_price-price >= 2 && *price == '"' && end_price[-1] == '"') { price++; end_price--; }
			if (end_price > price && price+strspn(price,"0123456789") == end_price && *price != '0') {
				memset(price, '0', end_price-price);
				edits++;
			}
		}
		if (!(type & mask)) { changed += edits; continue; }
		/* Expansion rows have two additional columns before these fields. */
		char *floor = fields[n-14], *end = fields[n-13]-1;
		char *shop = fields[n-9], *stop = fields[n-8]-1;
		if (stop-shop>=2 && *shop=='"' && stop[-1]=='"') { shop++; stop--; }
		if (end > floor && end-floor <= 4 && floor+strspn(floor,"0123456789") == end && atoi(floor)>1) {
			memset(floor, '0', end-floor);
			end[-1] = '1';
			edits++;
		}
		if (stop-shop==1 && *shop>='1' && *shop<='9' && shop[-1]=='"' && *stop=='"') {
			memcpy(shop-1,"01+",3);
			edits++;
		} else if (stop-shop >= 2 && *shop>='1' && *shop<='9' &&
		    shop+strspn(shop,"0123456789+;-")==stop && atoi(shop)<10000 && (stop-shop!=2 || memcmp(shop,"1+",2))) {
			memset(shop, '0', stop-shop);
			stop[-2]='1'; stop[-1]='+';
			edits++;
		}
		changed += !!edits;
	}
	return changed;
}

static void reward_load(int fd, const char *name, RewardTable **head) {
	uint32_t h[69];
	struct stat st;
	if (fstat(fd,&st) || pread(fd,h,sizeof h,0)!=sizeof h || memcmp(h,"POD5",4)) return;
	uint32_t n=h[22], offset=h[66], names=h[68];
	if (!n || n>65536 || !names || names>4194304 || st.st_size<(int64_t)offset+names) return;
	int64_t bytes=st.st_size-offset-names;
	if (bytes!=28*n && bytes!=32*n) return;
	char *index=malloc(bytes+names);
	if (!index) return;
	if (pread(fd,index,bytes+names,offset)==bytes+names) {
		for (unsigned i=0; i<n; i++) {
			uint32_t entry[4];
			memcpy(entry,index+i*(bytes/n),sizeof entry);
			uint32_t key=entry[0], size=entry[1], start=entry[2];
			if (key>=names || !size || size>262144 || size!=entry[3] || start>offset || size>offset-start) continue;
			const char *file=index+bytes+key;
			if (!memchr(file,0,names-key)) continue;
			const char *leaf=strrchr(file,'\\');
			if (!leaf) leaf=strrchr(file,'/');
			if (!leaf) continue;
			leaf++;
			int accessory=!strcasecmp(leaf,"accessories.csv") || !strcasecmp(leaf,"accessories1.csv");
			if (accessory ? !(reward_mask&8) : (!(reward_mask&23) ||
			    (strcasecmp(leaf,"generated_weapon_data.csv") && strcasecmp(leaf,"generated_weapon_data1.csv")))) continue;
			RewardTable *t=malloc(sizeof *t+size+1);
			if (!t) break;
			if (pread(fd,t->data,size,start)!=size) { free(t); continue; }
			t->data[size]=0;
			int count=accessory ? reward_accessories(t->data,size) : reward_equipment(t->data,reward_mask);
			if (!count) { free(t); continue; }
			t->start=start; t->size=size; t->next=*head; *head=t;
			fprintf(stderr,"[rewards] %s %s changed %d rows\n",name,leaf,count);
		}
	}
	free(index);
}

/* FIOS reopens the same archive hundreds of times. The installed files
 * and launch settings are fixed for the lifetime of the game process. */
static const char *const reward_archives[] = {
	"common.pod", "common1.pod", "pp2general.pod", "pp2titlescreentest.pod",
	"pp2bloodboss.pod", "pp2earthboss.pod", "pp2fireboss.pod", "pp2lightboss.pod",
	"pp2steelboss.pod", "pp2waterboss.pod", "pp2woodboss.pod",
	"pp2intro_cinematic_a.pod", "pp2intro_cinematic_c.pod", "pp2intro_cinematic_d.pod"
};
static RewardTable *reward_cache[sizeof reward_archives / sizeof *reward_archives];
static pthread_mutex_t reward_lock = PTHREAD_MUTEX_INITIALIZER;

static void reward_open(int fd, const char *path) {
	if (!reward_mask || (unsigned)fd >= 4096 || strncasecmp(path,"app0:",5)) return;
	const char *name = path+5;
	while (*name=='/') name++;
	for (unsigned i=0; i<sizeof reward_archives / sizeof *reward_archives; i++) {
		if (i>=2 && !(reward_mask&8)) break;
		if (strcasecmp(name,reward_archives[i])) continue;
		pthread_mutex_lock(&reward_lock);
		if (!reward_cache[i]) reward_load(fd,name,&reward_cache[i]);
		__atomic_store_n(&reward_fd[fd],reward_cache[i],__ATOMIC_RELEASE);
		pthread_mutex_unlock(&reward_lock);
		break;
	}
}

static void reward_read(int fd, void *buf, ssize_t len, int64_t pos) {
	if ((unsigned)fd>=4096 || len<=0) return;
	RewardTable *head = __atomic_load_n(&reward_fd[fd],__ATOMIC_ACQUIRE);
	if (!head) return;
	if (pos<0) pos=lseek(fd,0,SEEK_CUR)-len;
	if (pos<0 || pos>UINT32_MAX) return;
	for (RewardTable *t=head; t; t=t->next) {
		int64_t start=pos>t->start ? pos : t->start;
		int64_t end=pos+len<t->start+t->size ? pos+len : t->start+t->size;
		if (start<end) memcpy((char*)buf+(start-pos),t->data+(start-t->start),end-start);
	}
}

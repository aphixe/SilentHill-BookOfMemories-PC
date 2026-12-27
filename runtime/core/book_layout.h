#pragma once
#include "settings.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Positions use thousandths of the original HUD, independent of render scale.
 * Keep multi-draw widgets together by classifying their original locations. */
typedef struct { int x, y, w, h; } BookBox;
enum { BOOK_GROUPS = 4 };
static const BookBox book_boxes[BOOK_GROUPS] = {
	{0,0,400,245}, {560,0,440,150}, {0,535,310,465}, {600,720,400,280}
};
typedef struct { int x[BOOK_GROUPS], y[BOOK_GROUPS], pct[BOOK_GROUPS]; } BookLayout;

static inline int book_limit(int n, int lo, int hi) { return n < lo ? lo : n > hi ? hi : n; }
static inline BookBox book_placed(const BookLayout *p, int i) {
	BookBox b=book_boxes[i];
	b.x+=p->x[i]; b.y+=p->y[i];
	b.w=(b.w*p->pct[i]+99)/100;
	b.h=(b.h*p->pct[i]+99)/100;
	return b;
}
static inline BookLayout book_defaults(void) {
	BookLayout p;
	memset(&p,0,sizeof p);
	for (int i=0;i<BOOK_GROUPS;i++) p.pct[i]=100;
	return p;
}
static inline void book_move(BookLayout *p, int i, int x, int y) {
	BookBox b = book_boxes[i], sized=book_placed(p,i);
	p->x[i] = book_limit(x, -b.x, 1000-b.x-sized.w);
	p->y[i] = book_limit(y, -b.y, 1000-b.y-sized.h);
}
static inline void book_resize(BookLayout *p, int i, int percentage) {
	BookBox old=book_placed(p,i);
	p->pct[i]=book_limit(percentage,50,150);
	BookBox now=book_placed(p,i);
	book_move(p,i,p->x[i]+(old.w-now.w)/2,p->y[i]+(old.h-now.h)/2);
}
static inline BookLayout book_read_layout(void) {
	BookLayout p=book_defaults();
	char key[32], buf[96];
	for (int i = 0; i < BOOK_GROUPS; i++) {
		int x,y,z;
		snprintf(key,sizeof key,"book_hud_offset_%d",i);
		if (sscanf(settings_str(key,"",buf,sizeof buf),"%5d,%5d,%4d",&x,&y,&z)==3 && z>=50 && z<=150) {
			p.pct[i]=z; book_move(&p,i,x,y);
		}
	}
	return p;
}
static inline void book_save_layout(const BookLayout *p) {
	char key[32], buf[48];
	for (int i=0;i<BOOK_GROUPS;i++) {
		snprintf(key,sizeof key,"book_hud_offset_%d",i);
		snprintf(buf,sizeof buf,"%d,%d,%d",p->x[i],p->y[i],p->pct[i]);
		settings_set_own(key,buf);
	}
	settings_set_own("book_hud_custom","1");
	settings_save();
}
static inline int book_group(float x, float y) {
	for (int i=0;i<BOOK_GROUPS;i++) {
		BookBox b=book_boxes[i];
		if (x*1000>=b.x && x*1000<=b.x+b.w && y*1000>=b.y && y*1000<=b.y+b.h) return i;
	}
	return -1;
}
static inline int book_overlap(const BookLayout *p) {
	for (int i=0;i<BOOK_GROUPS;i++) for(int j=0;j<i;j++) {
		BookBox a=book_placed(p,i),b=book_placed(p,j);
		int dx=a.x-b.x,dy=a.y-b.y;
		if(dx<b.w && dx>-a.w && dy<b.h && dy>-a.h) return 1;
	}
	return 0;
}
/* Invert translation and scaling after undoing the centered HUD scale. Ignore
 * taps in a vacated slot so a hidden inventory button cannot fire. */
static inline int book_unmove(const BookLayout *p, int *x, int *y) {
	float u=*x/1920.f, v=*y/1088.f;
	for(int i=0;i<BOOK_GROUPS;i++) {
		BookBox box=book_boxes[i];
		float k=p->pct[i]*.01f;
		float a=box.x*.001f+(u-(box.x+p->x[i])*.001f)/k;
		float b=box.y*.001f+(v-(box.y+p->y[i])*.001f)/k;
		if(book_group(a,b)==i) {
			*x=book_limit((int)roundf(a*1920),0,1919);
			*y=book_limit((int)roundf(b*1088),0,1087);
			return 1;
		}
	}
	return book_group(u,v)<0;
}

"""Exercise the HUD editor's actual layout math and persistent settings."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

test = r"""
#include <assert.h>
#include <stdlib.h>
#include "book_layout.h"
int main(int argc, char **argv) {
    settings_load(argv[1]);
    BookLayout p=book_read_layout();
    if (argc==2) {
        assert(!settings_int("book_hud_custom",0));
        for(int i=0;i<BOOK_GROUPS;i++) {
            assert(p.pct[i]==100);
            for(int scale=50;scale<=150;scale++) {
                BookLayout q=p;
                book_resize(&q,i,scale);
                book_move(&q,i,-9999,9999);
                BookBox b=book_placed(&q,i);
                assert(b.x==0 && b.y+b.h==1000);
                int x=(int)roundf((b.x+book_boxes[i].w*scale/200.f)*1.92f);
                int y=(int)roundf((b.y+book_boxes[i].h*scale/200.f)*1.088f);
                /* Isolate each inverse transform from overlapping test positions. */
                for(int j=0;j<BOOK_GROUPS;j++) if(j!=i) {
                    q.x[j]=2000; q.y[j]=2000;
                }
                assert(book_unmove(&q,&x,&y));
                assert(fabsf(x-(book_boxes[i].x+book_boxes[i].w*.5f)*1.92f)<2);
                assert(fabsf(y-(book_boxes[i].y+book_boxes[i].h*.5f)*1.088f)<2);
            }
        }
        book_resize(&p,2,79);
        book_move(&p,2,110,-65);
        assert(!book_overlap(&p));
        book_save_layout(&p);
    } else {
        assert(settings_int("book_hud_custom",0)==1);
        assert(p.x[2]==110 && p.y[2]==-65 && p.pct[2]==79);
        assert(settings_int("volume",0)==73);
        book_move(&p,2,0,-535);
        assert(book_overlap(&p));
    }
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/"layout.exe"
    ini=Path(tmp)/"settings.ini"
    subprocess.run([os.environ.get("CC","gcc"),"-std=c11","-Iruntime/core",
                    "runtime/core/settings.c","-x","c","-","-o",exe,"-lm","-pthread", *([] if sys.platform == "darwin" else ["-static"])],
                   input=test,text=True,check=True)
    # Start with a new path (Windows test compiler has no runtime rename wrapper).
    subprocess.run([exe,ini],check=True)
    with ini.open("a") as f:
        f.write("volume = 73\n")
    subprocess.run([exe,ini,"reload"],check=True)
print("404 scale checks, bounds, overlap and reload passed")

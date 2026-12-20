"""Exercise all 32 reward and price combinations against user-supplied app0 folders."""
import csv
import io
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

source = r"""
#include <stdint.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#ifdef _WIN32
static ssize_t pread(int fd, void *buf, size_t n, off_t off) {
    lseek(fd,off,SEEK_SET);
    return read(fd,buf,n);
}
#else
#define O_BINARY 0
#endif
#include "book_rewards.h"
int main(int argc, char **argv) {
    int fd=open(argv[1],O_RDONLY|O_BINARY);
    if (fd<0) return 1;
    for (reward_mask=0; reward_mask<32; reward_mask++) {
        memset(reward_cache,0,sizeof reward_cache);
        reward_open(fd,argv[2]);
        RewardTable *first = reward_fd[fd];
        reward_fd[fd] = NULL;
        reward_open(fd,argv[2]);
        if (reward_fd[fd]!=first) return 3;
        while (reward_fd[fd]) {
            RewardTable *t=reward_fd[fd];
            char *b=calloc(1,t->size+2);
            for (int i=0; i<t->size+2; i+=997)
                reward_read(fd,b+i,t->size+2-i<997?t->size+2-i:997,t->start-1+i);
            if (b[0] || b[t->size+1] || memcmp(b+1,t->data,t->size)) return 2;
            char name[80];
            sprintf(name,"%u-%u",reward_mask,t->start);
            FILE *out=fopen(name,"wb");
            fwrite(b+1,1,t->size,out);
            fclose(out);
            free(b);
            reward_fd[fd]=t->next;
            free(t);
        }
    }
}
"""

def rows(raw):
    return list(csv.reader(io.StringIO(raw.decode("latin1"))))

def check(exe, pod, tmp):
    subprocess.run([exe, pod.resolve(), "app0:"+pod.name], cwd=tmp, check=True,
                   stderr=subprocess.DEVNULL)
    with pod.open("rb") as f:
        h = struct.unpack("<69I", f.read(276))
        f.seek(h[66])
        index = f.read(28*h[22])
        names = f.read(h[68])
        found = 0
        for key, size, start, *_ in struct.iter_unpack("<7I", index):
            leaf = names[key:].split(b"\0", 1)[0].lower().split(b"\\")[-1]
            if leaf not in (b"accessories.csv", b"accessories1.csv",
                            b"generated_weapon_data.csv", b"generated_weapon_data1.csv"):
                continue
            found += 1
            f.seek(start)
            raw = f.read(size)
            original = rows(raw)
            for mask in range(32):
                file = tmp / f"{mask}-{start}"
                actual = rows(file.read_bytes() if file.exists() else raw)
                if file.exists():
                    file.unlink()
                assert len(actual) == len(original)
                assert len(actual[0]) == len(original[0])
                for before, after in zip(original[1:], actual[1:]):
                    expected = before.copy()
                    if leaf.startswith(b"accessories"):
                        if mask & 8 and before[4] == "SHOP":
                            expected[4] = "DEFAULT"
                    elif mask & {"weapon":1, "artifact":2, "item":4}.get(before[6], 0):
                        if before[-14].isdigit() and 1 < int(before[-14]) < 10000:
                            expected[-14] = "1"
                            after[-14] = str(int(after[-14]))
                        if before[-9][:1].isdigit() and before[-9][0] != "0" and not before[-9].startswith("10000"):
                            expected[-9] = "1+"
                            after[-9] = after[-9].lstrip("0")
                    if mask & 16 and leaf.startswith(b"generated_") and before[-13].isdigit():
                        expected[-13] = "0" * len(before[-13])
                    assert after == expected, (pod, mask, before[0], [(x,y) for x,y in zip(after,expected) if x!=y])
        assert found == 2, pod
        print(pod, "passed all 32 combinations")

if len(sys.argv)<2:
    raise SystemExit("Supply one or more installed app0 paths")
with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    exe = tmp/"test.exe"
    (tmp/"test.c").write_text(source)
    flags = ["-static"] if os.name == "nt" else []
    subprocess.run([os.getenv("CC","cc"), "-Iruntime/core", "-pthread", *flags,
                    tmp/"test.c", "-o", exe], check=True)
    for folder in sys.argv[1:]:
        check(exe, Path(folder)/"common.pod", tmp)
        if (Path(folder)/"common1.pod").exists():
            check(exe, Path(folder)/"common1.pod", tmp)

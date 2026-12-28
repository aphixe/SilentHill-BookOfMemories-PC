#ifndef BOM_COMPACT_LOADER_H
#define BOM_COMPACT_LOADER_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

/* .hd is the raw DEFLATE member from make_texture_zip.py, without ZIP
 * headers or checksum. Verify the archive hashes at installation time.
 * Caller owns the returned three-mip BC3 buffer and frees it with free(). */
static inline unsigned char *hd_inflate(const char *bc3path) {
    enum { bytes = 4194304 + 1048576 + 262144, blocks = bytes / 16 };
    char path[1024];
    if (!bc3path) return NULL;
    size_t n = strlen(bc3path);
    if (n < 4 || n >= sizeof path || strcmp(bc3path+n-4, ".bc3")) return NULL;
    memcpy(path, bc3path, n-4);
    memcpy(path+n-4, ".hd", 4);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned char *in = NULL, *planes = NULL, *bc3 = NULL;
    z_stream z = {0};
    long len;
    int result;
    if (fseek(f, 0, SEEK_END) || (len = ftell(f)) <= 0 ||
        len > bytes + 65536 || fseek(f, 0, SEEK_SET)) goto done;
    in = (unsigned char *)malloc((size_t)len);
    if (!in || fread(in, 1, (size_t)len, f) != (size_t)len ||
        fgetc(f) != EOF || ferror(f)) goto done;
    /* One extra byte makes overlong output detectable even when DEFLATE
     * needs to consume a final empty block after the last texture byte. */
    planes = (unsigned char *)malloc(bytes+1);
    if (!planes) goto done;
    z.next_in = in;
    z.avail_in = (uInt)len;
    z.next_out = planes;
    z.avail_out = bytes+1;
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) goto done;
    result = inflate(&z, Z_FINISH);
    inflateEnd(&z);
    if (result != Z_STREAM_END || z.total_in != (uLong)len || z.total_out != bytes) goto done;
    free(in);
    in = NULL;
    bc3 = (unsigned char *)malloc(bytes);
    if (!bc3) goto done;
    /* Each plane is one byte offset within every 16-byte BC3 block.
     * Keep only 8 KiB of interleaved output hot while visiting all lanes. */
    for (size_t start = 0; start < blocks; start += 512)
        for (size_t lane = 0; lane < 16; ++lane)
            for (size_t j = start; j < start + 512; ++j)
                bc3[j*16+lane] = planes[lane*blocks+j];
done:
    fclose(f);
    free(in);
    free(planes);
    return bc3;
}
#endif

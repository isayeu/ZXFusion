#include "zxos.h"
static unsigned char data[4096], out[4096];
static void say(const char *s) { unsigned int n=0; while(s[n]) ++n; zx_write(s,n); }
#define CHECK(x) do { if (!(x)) { say("FDTEST FAIL: " #x "\n"); return; } } while (0)
void zx_main(void) {
    const char *path="/HOME/FDTEST.BIN";
    int fd=zx_file_open(path, ZX_O_READ|ZX_O_WRITE|ZX_O_CREATE|ZX_O_TRUNC);
    CHECK(fd>=3);
    CHECK(zx_file_write(fd,(void *)1,8)==-1);
    CHECK(zx_file_read(fd,(void *)1,8)==-1);
    CHECK(zx_file_write(fd,data,65537)==-1);
    CHECK(zx_file_open("/BOOT/NO.BIN",ZX_O_WRITE|ZX_O_CREATE)==-1);
    CHECK(zx_file_open("/ETC/SSH/HOSTKEY",ZX_O_READ)==-1);
    CHECK(zx_file_open("/MNT/VDISK/NO.BIN",ZX_O_WRITE|ZX_O_CREATE)==-1);
    for (unsigned int p=0;p<80;++p) {
        for (unsigned int i=0;i<sizeof(data);++i) data[i]=(unsigned char)(p+i);
        CHECK(zx_file_write(fd,data,sizeof(data))==sizeof(data));
    }
    CHECK(zx_file_seek(fd,0,ZX_SEEK_END)==327680);
    CHECK(zx_file_seek(fd,1,ZX_SEEK_END)==-1);
    CHECK(zx_file_seek(fd,0,ZX_SEEK_SET)==0);
    for (unsigned int p=0;p<80;++p) {
        CHECK(zx_file_read(fd,out,sizeof(out))==sizeof(out));
        for (unsigned int i=0;i<sizeof(out);++i) CHECK(out[i]==(unsigned char)(p+i));
    }
    CHECK(zx_file_read(fd,out,1)==0);
    CHECK(zx_delete_path(path)==-1);
    CHECK(zx_file_close(fd)==0);
    CHECK(zx_file_close(fd)==-1);
    int fds[8];
    for (int i=0;i<8;++i) { fds[i]=zx_file_open(path,ZX_O_READ); CHECK(fds[i]>=3); }
    CHECK(zx_file_open(path,ZX_O_READ)==-1);
    for (int i=0;i<8;++i) CHECK(zx_file_close(fds[i])==0);
    CHECK(zx_delete_path(path)==0);
    /* Leave this handle open deliberately. A second run must be able to
       truncate the file, demonstrating process-exit descriptor cleanup. */
    CHECK(zx_file_open("/HOME/FDLEAK.BIN",ZX_O_WRITE|ZX_O_CREATE|ZX_O_TRUNC)>=3);
    say("FDTEST PASS: 320 KiB, pointers, access, seek, limits; exit handle pending\n");
}

/* Asset immutability and the legacy writable overlay are part of the port ABI. */
#define LD_PLATFORM_IMPLEMENTATION
#include "ld_platform.h"

volatile unsigned char keystatus[256];
void timerhandler(void) {}
void ld_audio_poll(void) {}

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr, "platform paths: %s\n", message); exit(1); }
}

int main(void)
{
    char asset[4096], proof[4096];
    int fd; char value; FILE *file;
    _mkdir("obj/lameduke/path-test");
    _mkdir("obj/lameduke/path-test/assets");
    _fullpath(asset, "obj/lameduke/path-test/assets/source.bin", sizeof(asset));
    _fullpath(proof, "obj/lameduke/path-test/assets/forbidden.bin", sizeof(proof));
    _unlink(proof);
    file = fopen(asset, "wb"); check(file != NULL, "cannot create fixture");
    fputc('A', file); fclose(file);
    check(ld_platform_init("obj/lameduke/path-test/assets/", "obj/lameduke/path-test/user/", 1) == 0,
          "trailing separators must be supported");
    check(ld_open(proof, O_CREAT|O_TRUNC|O_WRONLY, S_IREAD|S_IWRITE) == -1,
          "absolute asset write must fail");
    check(ld_open("../assets/forbidden.bin", O_CREAT|O_TRUNC|O_WRONLY, S_IREAD|S_IWRITE) == -1,
          "relative escape into assets must fail");
    check(_access(proof, 0) == -1, "rejected asset writes created a file");
    fd = ld_open("source.bin", O_RDWR);
    check(fd >= 0, "legacy O_RDWR asset read must open");
    check(_read(fd, &value, 1) == 1 && value == 'A', "incorrect asset data");
    check(_write(fd, "Z", 1) == -1, "legacy asset descriptor is writable");
    _close(fd);
    ld_set_map_alias(asset, "M2.MAP");
    fd = ld_open("M2.MAP", O_RDONLY);
    check(fd >= 0 && _read(fd, &value, 1) == 1 && value == 'A', "selected map alias failed");
    _close(fd);
    check(ld_open("L1.MAP", O_RDONLY) == -1, "map alias changed the wrong episode/level");
    ld_set_map_alias(NULL, NULL);
    fd = ld_open("settings.tmp", O_CREAT|O_TRUNC|O_WRONLY, S_IREAD|S_IWRITE);
    check(fd >= 0, "cannot create user overlay");
    check(_write(fd, "B", 1) == 1, "cannot write user overlay"); _close(fd);
    fd = ld_open("settings.tmp", O_RDONLY);
    check(fd >= 0 && _read(fd, &value, 1) == 1 && value == 'B', "overlay read priority failed");
    _close(fd); ld_platform_shutdown();
    check(ld_platform_init("obj/lameduke/path-test/assets/", "obj/lameduke/path-test/assets/blocked-user/", 1) == -1,
          "user overlay inside the asset root must be rejected");
    check(_access("obj/lameduke/path-test/assets/blocked-user", 0) == -1,
          "rejected overlay modified the asset tree");
    puts("LameDuke platform path checks passed");
    return 0;
}

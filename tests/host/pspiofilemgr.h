typedef struct { long long seconds, nanoseconds; } ScePspDateTime;
#define FIO_S_ISDIR(m) ((m) & 0x1000)
typedef struct { unsigned st_mode; long long st_size; ScePspDateTime sce_st_mtime; } SceIoStat;
typedef struct { SceIoStat d_stat; char d_name[256]; } SceIoDirent;
int sceIoGetstat(const char *path, SceIoStat *info);
int sceIoDopen(const char *path);
int sceIoDread(int fd, SceIoDirent *item);
int sceIoDclose(int fd);
int sceIoMkdir(const char *path, int mode);
int sceIoSync(const char *device, unsigned flags);

enum { SCE_PR_GETDEV = 1 };
typedef struct { unsigned maxClusters, freeClusters; } SceDevInf;
typedef struct { SceDevInf *dev_inf; } SceDevctlCmd;
int sceIoDevctl(const char *device, unsigned cmd, void *in, int in_size, void *out, int out_size);

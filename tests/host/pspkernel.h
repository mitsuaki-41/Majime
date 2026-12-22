void sceKernelDcacheWritebackRange(const void *data, unsigned size);
unsigned sceKernelGetSystemTimeLow(void);
typedef unsigned SceSize;
typedef struct { unsigned size; int status; } SceKernelThreadInfo;
enum { PSP_THREAD_STOPPED = 16, PSP_THREAD_ATTR_USER = 1 };
int sceKernelCreateThread(const char *name, int (*run)(SceSize, void *), int priority,
                          unsigned stack, unsigned attr, void *options);
int sceKernelStartThread(int thread, SceSize size, void *args);
int sceKernelWaitThreadEnd(int thread, unsigned *timeout);
int sceKernelDeleteThread(int thread);
int sceKernelReferThreadStatus(int thread, SceKernelThreadInfo *info);
typedef struct { unsigned size; struct { unsigned hi, low; } idleClocks; } SceKernelSystemStatus;
int sceKernelReferSystemStatus(SceKernelSystemStatus *status);
typedef int SceUID;
SceSize sceKernelTotalFreeMemSize(void);

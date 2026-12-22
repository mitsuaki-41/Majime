#define PSP_AUDIO_NEXT_CHANNEL (-1)
#define PSP_AUDIO_FORMAT_STEREO 0
#define PSP_AUDIO_FORMAT_MONO 0x10
#define PSP_AUDIO_SAMPLE_ALIGN(n) (((n) + 63) & ~63)
#define PSP_AUDIO_VOLUME_MAX 0x8000
int sceAudioChReserve(int channel, int samples, int format);
int sceAudioChRelease(int channel);
int sceAudioOutputBlocking(int channel, int volume, void *data);
int sceAudioGetChannelRestLen(int channel);

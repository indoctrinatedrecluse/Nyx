// Small C bridge to stb_vorbis. stb_vorbis.c is compiled as its own C
// translation unit; this file includes only its header section so the C++
// decoders in decoder.cpp can call it through plain C prototypes instead of
// dealing with stb_vorbis's struct layout.

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

struct stb_vorbis* nyx_vorbis_open(const unsigned char* data, int len)
{
    int error = 0;
    return stb_vorbis_open_memory(data, len, &error, 0);
}

int nyx_vorbis_channels(struct stb_vorbis* f)
{
    return stb_vorbis_get_info(f).channels;
}

int nyx_vorbis_rate(struct stb_vorbis* f)
{
    return (int)stb_vorbis_get_info(f).sample_rate;
}

unsigned int nyx_vorbis_samples(struct stb_vorbis* f)
{
    return stb_vorbis_stream_length_in_samples(f);
}

int nyx_vorbis_decode(struct stb_vorbis* f, int* channels, float*** output)
{
    return stb_vorbis_get_frame_float(f, channels, output);
}

int nyx_vorbis_seek(struct stb_vorbis* f, unsigned int sample)
{
    return stb_vorbis_seek(f, sample);
}

void nyx_vorbis_close(struct stb_vorbis* f)
{
    stb_vorbis_close(f);
}

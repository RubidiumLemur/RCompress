#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif

/* stb_image / stb_image_write glue.
 * SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>

#include "pvrtc_image.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "../third_party/stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb_image_write.h"

int pvrtc_image_load(const char *path, unsigned char **rgba, unsigned *width,
                     unsigned *height)
{
    int w = 0, h = 0, comp = 0;
    stbi_uc *data;

    if (!path || !rgba || !width || !height)
        return 1;
    data = stbi_load(path, &w, &h, &comp, 4);
    if (!data)
        return 2;
    *rgba = (unsigned char *)data;
    *width = (unsigned)w;
    *height = (unsigned)h;
    return 0;
}

int pvrtc_image_save(const char *path, const unsigned char *rgba,
                     unsigned width, unsigned height)
{
    if (!path || !rgba || width == 0 || height == 0)
        return 1;
    if (!stbi_write_png(path, (int)width, (int)height, 4, rgba,
                        (int)(width * 4u)))
        return 2;
    return 0;
}

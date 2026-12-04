/* Image loading/saving for the CLI (stb_image based).
 * SPDX-License-Identifier: MIT */
#ifndef RCOMPRESS_IMAGE_H
#define RCOMPRESS_IMAGE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Loads an image as RGBA8 (top-left origin).  Returns 0 on success. */
int pvrtc_image_load(const char *path, unsigned char **rgba, unsigned *width,
                     unsigned *height);

/* Saves RGBA8 as PNG.  Returns 0 on success. */
int pvrtc_image_save(const char *path, const unsigned char *rgba,
                     unsigned width, unsigned height);

#ifdef __cplusplus
}
#endif

#endif /* RCOMPRESS_IMAGE_H */

/**
 * @file JpegPsram.c
 * @brief Keeps the JPEG decoder's working buffers out of internal RAM
 *
 * esp_new_jpeg allocates its working buffers preferring internal RAM. At run time the general
 * internal regions are full, so each decode of album art or a thumbnail took about 6 KB from the
 * pool reserved for allocations that cannot use PSRAM. The linker's --wrap (see CMakeLists.txt)
 * sends the library's calls here, which take PSRAM first and never that reserved pool.
 */

#include <stddef.h>
#include "esp_heap_caps.h"

#define JPEG_FIRST_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

void* __wrap_jpeg_calloc_inner(size_t size)
{
    return heap_caps_calloc_prefer(1, size, 2, JPEG_FIRST_CAPS, MALLOC_CAP_DEFAULT);
}

void* __wrap_jpeg_calloc_align_inner(size_t size, int aligned)
{
    void* buf = heap_caps_aligned_calloc(aligned, 1, size, JPEG_FIRST_CAPS);
    return buf ? buf : heap_caps_aligned_calloc(aligned, 1, size, MALLOC_CAP_DEFAULT);
}

/* single-file libraries */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO_WRITE
#define STBI_NO_THREAD_LOCALS   /* (its failure reason as a plain global: clang would make it TLS, which the Vita's
                                 * module loader takes only inside the code segment) */
#include "stb_image.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#ifndef __vita__
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#endif

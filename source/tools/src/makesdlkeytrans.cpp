// gcc b.c -Lc:/mingw32/lib -lmingw32 -lSDLmain -lSDL

#include "compat.h"
#include "sdl_inc.h"

#if SDL_MAJOR_VERSION >= 2
# include "sdl2host.h"
#else
# include "sdlkeytrans.cpp"
#endif

#undef main

int main(void)
{
#if SDL_MAJOR_VERSION >= 2
    auto const *const translation = sdl2KeyTranslation();
    size_t const count = SDL_NUM_SCANCODES;
#else
    buildkeytranslationtable();
    auto const *const translation = keytranslation;
    size_t const count = sizeof(keytranslation);
#endif

    for (size_t i = 0; i < count; ++i) {
        if (i>0) printf(", ");
        if (i%8 == 7) printf("\n");
        printf("%d", translation[i]);
    }

    return 0;
}


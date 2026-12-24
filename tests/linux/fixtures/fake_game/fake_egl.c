/* Stand-in for libEGL.so.1: only the symbol the capture hooks. */
#include "present_delay.h"

unsigned int eglSwapBuffers(void *display, void *surface);

unsigned int eglSwapBuffers(void *display, void *surface)
{
    (void)display;
    (void)surface;
    present_delay();
    return 1; /* EGL_TRUE */
}

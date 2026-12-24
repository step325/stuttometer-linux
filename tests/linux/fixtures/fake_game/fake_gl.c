/* Stand-in for libGL.so.1: only the symbol the capture hooks. */
#include "present_delay.h"

void glXSwapBuffers(void *display, unsigned long drawable);

void glXSwapBuffers(void *display, unsigned long drawable)
{
    (void)display;
    (void)drawable;
    present_delay();
}

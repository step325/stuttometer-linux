/* The smallest library that exercises the ELF reader: a SONAME, one present function in .dynsym
 * and one that only .symtab knows. Built for 64 and 32 bits by StuttometerLinuxFuzz.cmake. */
int vkQueuePresentKHR(void *queue, const void *info);
int vkQueuePresentKHR(void *queue, const void *info)
{
	return queue == info;
}

__attribute__((visibility("hidden"), used, noinline)) int eglSwapBuffers(int value)
{
	return value + 1;
}

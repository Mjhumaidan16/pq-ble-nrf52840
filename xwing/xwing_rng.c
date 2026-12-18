/* Never called: X-Wing uses only the derandomized ML-KEM functions. */
#include <stddef.h>
#include <stdint.h>
#include <zephyr/kernel.h>

int PQCLEAN_randombytes(uint8_t *output, size_t n)
{
	ARG_UNUSED(output);
	ARG_UNUSED(n);
	k_panic();
	return -1;
}

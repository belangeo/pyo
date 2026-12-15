/* Standalone installed-package smoke test without optional dependencies. */
#include "asig.h"

int main(void)
{
    asig_sine sine = {0};
    if (asig_sine_init(&sine, 48000, 16, NULL) != ASIG_OK)
    {
        return 1;
    }

    asig_sine_process(&sine);
    asig_sine_destroy(&sine);

    return 0;
}

#include <stdio.h>
#include <unistd.h>
/* intenta escribir en memoria del kernel: en ring 0 esto tumbaba el sistema; en ring 3 solo muere este proceso */
int main(void)
{
    printf("NPA %d: voy a escribir en la memoria del kernel (0x100000)...\n", getpid());
    *(volatile int *)0x100000 = 0x1234;
    printf("esto NO deberia imprimirse\n");
    return 0;
}

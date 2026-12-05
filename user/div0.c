#include <stdio.h>
int main(int argc, char **argv)
{
    volatile int z = argc - 1;
    printf("dividiendo entre %d...\n", z);
    printf("%d\n", 100 / z);
    return 0;
}

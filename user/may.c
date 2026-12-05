#include <stdio.h>
/* may: pasa a MAYUSCULAS lo que entra (para probar tubos: ECHO hola | MAY) */
int main(void)
{
    int ch;
    while ((ch = getchar()) != EOF) putchar(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
    return 0;
}

#ifndef REPAIR_TEST_CHECK_H
#define REPAIR_TEST_CHECK_H
#include <stdio.h>
#include <stdlib.h>
#ifdef assert
#undef assert
#endif
static void repair_check_failed(const char *expression,int line) {
    printf("::error::Check failed at line %d: %s\n",line,expression);
    fflush(stdout);abort();
}
#define assert(expression) ((expression)?(void)0:repair_check_failed(#expression,__LINE__))
#endif

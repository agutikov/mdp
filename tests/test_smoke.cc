#include "check.h"

int main()
{
    CHECK_EQ(1 + 1, 2);
    return CHECK_RESULT();
}

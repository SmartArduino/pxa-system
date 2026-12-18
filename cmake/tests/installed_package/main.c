// SPDX-License-Identifier: MIT
#include <pxsys/status.h>

int main(void)
{
    return pxsys_status_is_known(PXSYS_STATUS_OK) ? 0 : 1;
}

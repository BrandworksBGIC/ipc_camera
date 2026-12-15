#include <ipc_middleware_sal.h>
s32 main(void)
{
    return ipc_middleware_main_process(__IPC_VERSION__);
}

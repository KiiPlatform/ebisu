// The lwIP port's tests: lwIP, started once for them all, with the interface
// that drops all it is given and the names they look up, then Catch's session,
// as Catch's own main() would run it. See README.md.

#include "lwip_test.h"

namespace {

void started(void* arg)
{
    sys_sem_signal(static_cast<sys_sem_t*>(arg));
}

// lwIP, started once for all the tests, with the interface that drops, and
// the names they look up.
void start_lwip()
{
    // Before Catch's session, so without its REQUIRE.
    sys_sem_t done;
    if (sys_sem_new(&done, 0) != ERR_OK) {
        fprintf(stderr, "failed to start lwIP\n");
        exit(2);
    }
    tcpip_init(started, &done);
    sys_arch_sem_wait(&done, 0);
    sys_sem_free(&done);
    lwip_test_add_interfaces();
}

}

int main(int argc, char* argv[])
{
    start_lwip();
    return Catch::Session().run(argc, argv);
}

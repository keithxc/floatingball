#include "touch-ux-test-support.h"

#include <QEventLoop>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

namespace TouchUxTest {
void check(bool ok, const char *msg)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", msg);
    fflush(stdout);
    if (!ok) std::exit(1);
}

void waitMs(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
} // namespace TouchUxTest

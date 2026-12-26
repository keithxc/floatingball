#include "applauncher_wave.h"
#include "fb_spec_gen.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <cstdio>
#include <cstdlib>

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "Usage: %s <spec-conformance-dir>\n", argv[0]);
        return 2;
    }
    const QString dir = QString::fromLocal8Bit(argv[1]);

    // 1. Verify generated spec constants sanity
    if (FbSpec::kHoldToDragMs != 380 || FbSpec::ControlCenter::kLeftWeight + FbSpec::ControlCenter::kRightWeight != 100) {
        std::fprintf(stderr, "FAIL: FbSpec generated constants invalid\n");
        return 1;
    }

    // 2. Verify Spring1D matches shared golden conformance vectors identically to Android Java
    QFile f(dir + QStringLiteral("/spring1d_vectors.json"));
    if (!f.open(QIODevice::ReadOnly)) {
        std::fprintf(stderr, "FAIL: unable to open %s\n", qPrintable(f.fileName()));
        return 1;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    const double tol = root.value(QStringLiteral("tolerance")).toDouble(0.005);
    const QJsonArray cases = root.value(QStringLiteral("cases")).toArray();
    if (cases.size() < 3) {
        std::fprintf(stderr, "FAIL: expected >= 3 spring1d cases\n");
        return 1;
    }
    for (const QJsonValue &v : cases) {
        const QJsonObject c = v.toObject();
        AppLauncherWave::Spring1D s;
        s.value = c.value(QStringLiteral("initial")).toDouble();
        s.target = c.value(QStringLiteral("target")).toDouble();
        s.stiffness = c.value(QStringLiteral("stiffness")).toDouble();
        s.damping = c.value(QStringLiteral("damping")).toDouble();
        const double dt = c.value(QStringLiteral("dtSec")).toDouble();
        const int steps = c.value(QStringLiteral("steps")).toInt();
        bool running = false;
        for (int i = 0; i < steps; ++i) {
            running = s.step(dt, 0.002, 0.01);
        }
        const double expected = c.value(QStringLiteral("expectedValue")).toDouble();
        const bool expectedRun = c.value(QStringLiteral("expectedStillRunning")).toBool();
        if (std::abs(s.value - expected) > tol || running != expectedRun) {
            std::fprintf(stderr, "FAIL: case %s got %.6f (run=%d) expected %.6f (run=%d)\n",
                         qPrintable(c.value(QStringLiteral("name")).toString()),
                         s.value, int(running), expected, int(expectedRun));
            return 1;
        }
        std::printf("PASS: spring1d/%s (%.4f)\n",
                    qPrintable(c.value(QStringLiteral("name")).toString()), s.value);
    }
    return 0;
}

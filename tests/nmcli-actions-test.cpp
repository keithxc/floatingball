#include "nmcliactions_p.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <cstdio>

namespace {
const QString samplePass = QStringLiteral("test secret:retained");
int failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        qCritical() << message;
        ++failures;
    }
}

// A stand-in executable for nmcli, invoked with the production shell script.
int recordCall(const QStringList &args)
{
    QFile log(qEnvironmentVariable("FB_TEST_LOG"));
    if (!log.open(QIODevice::Append)) return 90;
    const QString call = args.join(QLatin1Char('|'));
    if (call.contains(samplePass) ||
        QProcessEnvironment::systemEnvironment().toStringList().join(QLatin1Char('\n')).contains(samplePass))
        return 91;
    log.write(call.toUtf8() + '\n');
    if (args.contains(QStringLiteral("passwd-file"))) {
        const QString path = args.value(args.indexOf(QStringLiteral("passwd-file")) + 1);
        if (path != QStringLiteral("/proc/self/fd/0")) return 92;
        for (int i = 0; i < 2; ++i) {
            QFile input(path);
            const QByteArray expected = "802-11-wireless-security.psk:" + samplePass.toUtf8() + '\n';
            if (!input.open(QIODevice::ReadOnly) || input.readAll() != expected)
                return 93;
        }
    }
    if (call == QLatin1String("radio|wifi")) std::puts("enabled");
    if (call == QLatin1String("-t|-f|DEVICE,TYPE|device|status")) std::puts("wlan-test:wifi");
    if (args.contains(QStringLiteral("6")) && qEnvironmentVariableIsSet("FB_TEST_FAIL_5G")) return 4;
    return args.contains(QStringLiteral("up")) && qEnvironmentVariableIsSet("FB_TEST_FAIL") ? 4 : 0;
}

QByteArray simulate(const QTemporaryDir &dir, bool saved, bool password, bool fail)
{
    QProcess proc;
    const QString logPath = dir.filePath(QStringLiteral("calls"));
    QFile::remove(logPath);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PATH"), dir.path());
    env.insert(QStringLiteral("FB_TEST_LOG"), logPath);
    env.insert(QStringLiteral("FB_WIFI_STOP_HS"), QStringLiteral("0"));
    env.insert(QStringLiteral("FB_WIFI_SSID"), QStringLiteral("Nearby AP"));
    env.insert(QStringLiteral("FB_WIFI_UUID"), saved ? QStringLiteral("saved-uuid") : QString());
    env.insert(QStringLiteral("FB_WIFI_NEW_UUID"), QStringLiteral("new-uuid"));
    env.insert(QStringLiteral("FB_WIFI_PASSWORD_INPUT"), password ? QStringLiteral("1") : QStringLiteral("0"));
    env.insert(QStringLiteral("FB_WIFI_KEY_MGMT"), QStringLiteral("sae"));
    if (fail) env.insert(QStringLiteral("FB_TEST_FAIL"), QStringLiteral("1"));
    else env.remove(QStringLiteral("FB_TEST_FAIL"));
    proc.setProcessEnvironment(env);
    if (password) check(NmcliActions::setPasswordInput(&proc, samplePass), "secret input");
    proc.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), NmcliActions::wifiConnectScript()});
    check(proc.waitForFinished(5000), "workflow deadline");
    check(proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == (fail ? 4 : 0),
          "workflow exit status");
    QFile log(logPath);
    if (!log.open(QIODevice::ReadOnly)) return {};
    return log.readAll();
}
void checkHotspot(const QTemporaryDir &dir, bool skip5g, bool wpa3)
{
    QProcess proc;
    const QString logPath = dir.filePath(QStringLiteral("ap-calls"));
    QFile::remove(logPath);
    QProcessEnvironment env;
    env.insert(QStringLiteral("PATH"), dir.path());
    env.insert(QStringLiteral("FB_TEST_LOG"), logPath);
    env.insert(QStringLiteral("FB_TEST_FAIL_5G"), QStringLiteral("1"));
    env.insert(QStringLiteral("FB_HS_CON"), QStringLiteral("Test AP"));
    env.insert(QStringLiteral("FB_HS_SSID"), QStringLiteral("Test AP"));
    env.insert(QStringLiteral("FB_HS_SEC"), wpa3 ? QStringLiteral("sae") : QStringLiteral("wpa-psk"));
    env.insert(QStringLiteral("FB_HS_SKIP_5G"), skip5g ? QStringLiteral("1") : QStringLiteral("0"));
    proc.setProcessEnvironment(env);
    check(NmcliActions::setPasswordInput(&proc, samplePass), "hotspot secret input");
    proc.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), NmcliActions::hotspotStartScript()});
    check(proc.waitForFinished(5000) && proc.exitCode() == 0, "hotspot activation");
    const QByteArray output = proc.readAllStandardOutput();
    QFile log(logPath);
    check(log.open(QIODevice::ReadOnly), "hotspot helper log");
    const QByteArray calls = log.readAll();
    check(output.endsWith(skip5g ? "FB_BAND_24G\n" : "FB_BAND_24G_FALLBACK\n"),
          "hotspot caches adapter band fallback");
    check(calls.count("passwd-file|/proc/self/fd/0") == (skip5g ? 1 : 2),
          "each hotspot activation receives private secret");
    check(calls.contains("wifi-sec.pmf|3") == wpa3, "WPA3-only protected management frames");
    check(calls.contains(wpa3 ? "wifi-sec.key-mgmt|sae" : "wifi-sec.key-mgmt|wpa-psk"),
          "hotspot key management");
}

}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (QFileInfo(app.arguments().first()).fileName() == QLatin1String("nmcli"))
        return recordCall(app.arguments().mid(1));
    QTemporaryDir dir;
    if (!dir.isValid() || !QFile::link(app.applicationFilePath(), dir.filePath("nmcli"))) return 1;
    if (!QFile::link(QStandardPaths::findExecutable(QStringLiteral("awk")), dir.filePath("awk"))) return 1;
    checkHotspot(dir, false, true);
    checkHotspot(dir, true, false);
    using NmcliActions::keyManagement;
    check(keyManagement("WPA3") == "sae", "WPA3-only AP");
    check(keyManagement("WPA2 WPA3") == "wpa-psk", "transition AP");
    check(keyManagement("WPA2 802.1X").isEmpty(), "enterprise AP");
    check(keyManagement("WEP") == "none", "WEP AP");
    QProcess proc;
    for (const QString &invalid : {QString(), QStringLiteral("one\ntwo"), QStringLiteral("one\rtwo"),
                                   QStringLiteral("one\0two")})
        check(!NmcliActions::setPasswordInput(&proc, invalid), "reject invalid password-file record");
    int completed = 0;
    NmcliActions::onCompletion(&proc, &app, [&](int code, QProcess::ExitStatus status) {
        if (code == -1 && status == QProcess::CrashExit) ++completed;
    });
    proc.start(dir.filePath("missing"));
    proc.waitForStarted();
    check(completed == 1, "failed start releases pending action exactly once");
    check(simulate(dir, true, false, false) == "-w|15|connection|up|uuid|saved-uuid\n",
          "known network uses original UUID");
    check(simulate(dir, true, true, false) ==
              "-w|15|connection|up|uuid|saved-uuid|passwd-file|/proc/self/fd/0\n",
          "known network retries with new secret without replacing saved profile");
    check(simulate(dir, false, false, false) == "-w|15|device|wifi|connect|Nearby AP\n",
          "open network delegates security detection to NM");
    const QByteArray success = simulate(dir, false, true, false);
    check(success.contains("wifi-sec.key-mgmt|sae") && success.contains("autoconnect|no|save|no") &&
              success.contains("connection|modify|uuid|new-uuid|connection.autoconnect|yes"),
          "persist new WPA3 profile after successful activation");
    const QByteArray rejected = simulate(dir, false, true, true);
    check(rejected.endsWith("connection|delete|uuid|new-uuid\n") && !rejected.contains("|modify|"),
          "failed authentication cleans up the pending new profile");
    return failures ? 1 : 0;
}

#include "tailscale_service.h"
#include "uilanguage.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <atomic>
#include <memory>

namespace {
enum Failure { Missing = -2, Isolated = -3, Timeout = -4, TooLarge = -5, ProcessFailure = -6 };

bool isolated()
{
    if (qEnvironmentVariableIntValue("FLOATINGBALL_TEST_NO_HARDWARE") == 1) return true;
    if (qEnvironmentVariableIsSet("FLOATINGBALL_TEST_MODE")) return true;
    auto guardedPlatform = [](const QString &platform) {
        const auto name = platform.section(u':', 0, 0).trimmed().toLower();
        return name == QLatin1String("offscreen") || name == QLatin1String("minimal");
    };
    if (guardedPlatform(qEnvironmentVariable("QT_QPA_PLATFORM"))) return true;
    if (qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        return guardedPlatform(QGuiApplication::platformName());
    return false;
}

QString executable()
{
    QStringList candidates;
#ifdef Q_OS_WIN
    for (const auto *variable : {"ProgramW6432", "ProgramFiles", "ProgramFiles(x86)"}) {
        const auto base = qEnvironmentVariable(variable);
        if (!base.isEmpty()) candidates << QDir(base).filePath(QStringLiteral("Tailscale/tailscale.exe"));
    }
    candidates << QStringLiteral("C:/Program Files/Tailscale/tailscale.exe");
    const QString file = QStringLiteral("tailscale.exe");
#else
#ifdef Q_OS_MACOS
    candidates << QStringLiteral("/Applications/Tailscale.app/Contents/MacOS/Tailscale")
               << QStringLiteral("/Applications/Tailscale.app/Contents/MacOS/tailscale")
               << QStringLiteral("/opt/homebrew/bin/tailscale");
#endif
    candidates << QStringLiteral("/usr/local/bin/tailscale") << QStringLiteral("/usr/bin/tailscale")
               << QStringLiteral("/bin/tailscale") << QStringLiteral("/run/current-system/sw/bin/tailscale")
               << QDir::home().filePath(QStringLiteral(".nix-profile/bin/tailscale"));
    const QString file = QStringLiteral("tailscale");
#endif
    for (const auto &directory : qEnvironmentVariable("PATH").split(QDir::listSeparator())) {
        // Do not search the working directory via empty or relative PATH entries.
        if (QDir::isAbsolutePath(directory)) candidates << QDir(directory).filePath(file);
    }
    for (const auto &candidate : candidates) {
        const QFileInfo info(candidate);
        if (info.isFile() && info.isExecutable()) return info.absoluteFilePath();
    }
    return {};
}

enum class Diagnostic { Other, Permission, LoggedOut, Stopped, ExitNodeConflict };

Diagnostic diagnostic(const QByteArray &stderrBytes)
{
    // Classify transient bytes; never retain or display command diagnostics.
    const auto error = stderrBytes.toLower();
    if (error.contains("permission") || error.contains("access denied") || error.contains("not permitted"))
        return Diagnostic::Permission;
    if (error.contains("cannot advertise") || error.contains("advertise an exit node")
        || error.contains("exit node while advertising") || error.contains("cannot use an exit node"))
        return Diagnostic::ExitNodeConflict;
    if (error.contains("login") || error.contains("logged out") || error.contains("not logged in"))
        return Diagnostic::LoggedOut;
    if (error.contains("connect") || error.contains("daemon") || error.contains("tailscaled")
        || error.contains("stopped") || error.contains("not running")) return Diagnostic::Stopped;
    return Diagnostic::Other;
}

QString commandError(const Tailscale::CommandResult &result)
{
    switch (result.exitCode) {
    case Missing: return UiLanguage::text("未找到 Tailscale，请安装客户端并确认命令行工具可用。");
    case Isolated: return UiLanguage::text("测试模式已禁用真实 Tailscale 命令，请注入测试运行器。");
    case Timeout: return UiLanguage::text("Tailscale 命令超时，请检查后台服务后重试。");
    case TooLarge: return UiLanguage::text("Tailscale 输出过大，请在终端检查客户端状态。");
    case ProcessFailure: return UiLanguage::text("无法启动 Tailscale，请检查程序权限和客户端安装。");
    default: break;
    }
    switch (diagnostic(result.err)) {
    case Diagnostic::Permission:
#ifdef Q_OS_LINUX
        // Display only. No elevated command is ever run by this service.
        return UiLanguage::text("Tailscale 权限不足，请在客户端授权当前用户后重试。")
            + QStringLiteral("\nsudo tailscale set --operator=$USER");
#else
        return UiLanguage::text("Tailscale 权限不足，请在客户端授权当前用户后重试。");
#endif
    case Diagnostic::ExitNodeConflict:
        return UiLanguage::text("本机正在提供出口节点，无法同时使用其他出口节点，请先关闭本机出口宣告。");
    case Diagnostic::LoggedOut:
        return UiLanguage::text("Tailscale 尚未登录，请打开客户端登录后重试。");
    case Diagnostic::Stopped:
        return UiLanguage::text("无法连接 Tailscale 后台服务，请启动客户端后重试。");
    case Diagnostic::Other: break;
    }
    return UiLanguage::text("Tailscale 命令失败，请在客户端检查状态、登录和出口节点权限。");
}

Tailscale::State failureState(const Tailscale::CommandResult &result)
{
    if (result.exitCode == Missing) return Tailscale::State::NotInstalled;
    if (result.exitCode < 0) return Tailscale::State::Error;
    switch (diagnostic(result.err)) {
    case Diagnostic::LoggedOut: return Tailscale::State::NeedsLogin;
    case Diagnostic::Stopped: return Tailscale::State::Stopped;
    default: return Tailscale::State::Error;
    }
}

struct Pending {
    std::atomic_bool submitted = false;
    Tailscale::Completion completion;
};
} // namespace

namespace Tailscale {
Service::Service(QObject *parent) : QObject(parent) {}

void Service::setRunnerForTest(Runner runner)
{
    m_runner = std::move(runner);
}

void Service::setCommandTimeoutForTest(int milliseconds)
{
    m_timeoutMs = qBound(1, milliseconds, 5000);
}

void Service::run(const QStringList &arguments, Completion completion)
{
    const auto stdoutLimit = arguments.value(0) == QLatin1String("status")
        ? statusStdoutLimit : commandStdoutLimit;
    auto *operation = new QObject(this);
    const QPointer<QObject> guard(operation);
    auto pending = std::make_shared<Pending>();
    pending->completion = std::move(completion);
    auto *timer = new QTimer(operation);
    timer->setSingleShot(true);
    // The operation owns the pending callback. Stored runner callbacks hold only
    // weak state and cannot resurrect or call a destroyed Service.
    const QPointer<QTimer> deadline(timer);
    Completion finish = [weak = std::weak_ptr<Pending>(pending), guard, deadline, stdoutLimit](CommandResult result) {
        const auto state = weak.lock();
        if (!state || !guard || state->submitted.exchange(true)) return;
        if (result.out.size() > stdoutLimit || result.err.size() > stderrLimit)
            result = {TooLarge, {}, {}};
        QMetaObject::invokeMethod(guard.data(), [state, guard, deadline, result = std::move(result)]() mutable {
            if (!guard) return;
            if (deadline) deadline->stop();
            guard->deleteLater();
            auto callback = std::move(state->completion);
            if (callback) callback(std::move(result));
        }, Qt::QueuedConnection);
    };
    connect(timer, &QTimer::timeout, operation, [pending, finish] {
        if (!pending->submitted.load()) finish({Timeout, {}, {}});
    });
    timer->start(m_timeoutMs);
    if (m_runner) {
        // Copy before calling: a synchronous fake may replace its own runner.
        const auto runner = m_runner;
        runner(arguments, finish);
        return;
    }
    if (isolated()) {
        finish({Isolated, {}, {}});
        return;
    }
    const auto program = executable();
    if (program.isEmpty()) {
        finish({Missing, {}, {}});
        return;
    }
    auto *process = new QProcess(operation);
    auto result = std::make_shared<CommandResult>();
    process->setStandardInputFile(QProcess::nullDevice());
    process->setProcessChannelMode(QProcess::SeparateChannels);
    const auto drain = [process, result, finish, pending, stdoutLimit] {
        if (pending->submitted.load()) return;
        for (const auto channel : {QProcess::StandardOutput, QProcess::StandardError}) {
            process->setReadChannel(channel);
            auto &output = channel == QProcess::StandardOutput ? result->out : result->err;
            const auto limit = channel == QProcess::StandardOutput ? stdoutLimit : stderrLimit;
            const auto remaining = limit - output.size();
            // Read at most this channel's allowance plus one overflow sentinel.
            output += process->read(remaining + 1);
            if (output.size() > limit) {
                *result = {};
                finish({TooLarge, {}, {}});
                process->kill();
                return;
            }
        }
    };
    connect(process, &QProcess::readyReadStandardOutput, operation, drain);
    connect(process, &QProcess::readyReadStandardError, operation, drain);
    connect(process, &QProcess::finished, operation,
            [process, result, drain, finish](int code, QProcess::ExitStatus exitStatus) {
        drain();
        result->exitCode = exitStatus == QProcess::NormalExit ? code : ProcessFailure;
        finish(std::move(*result));
        *result = {};
    });
    connect(process, &QProcess::errorOccurred, operation, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish({ProcessFailure, {}, {}});
    });
    connect(timer, &QTimer::timeout, process, [process] { process->kill(); });
    process->start(program, arguments);
}

void Service::refreshStatus(std::function<void(Status)> completion)
{
    const QPointer<Service> guard(this);
    run({QStringLiteral("status"), QStringLiteral("--json")},
        [guard, completion = std::move(completion)](CommandResult result) mutable {
        if (!guard) return;
        if (result.exitCode != 0) {
            Status status;
            status.state = failureState(result);
            status.error = commandError(result);
            result = {};
            if (completion) completion(std::move(status));
            return;
        }
        auto status = parseStatusJson(result.out);
        result = {}; // Drop private status JSON before another command or outside callback.
        if (status.state != State::Running) {
            if (completion) completion(std::move(status));
            return;
        }
        // Preferences can be unavailable on managed clients. Never print them or
        // turn a missing boolean into false; switching may omit that flag entirely.
        guard->run({QStringLiteral("debug"), QStringLiteral("prefs")},
                   [guard, status = std::move(status), completion = std::move(completion)]
                   (CommandResult prefs) mutable {
            if (!guard) return;
            if (prefs.exitCode == 0) {
                const auto parsed = parsePrefsJson(prefs.out);
                status.prefsLoaded = parsed.available;
                status.allowLan = parsed.allowLan;
                status.advertiseExitNode = parsed.advertiseExitNode;
                status.acceptRoutes = parsed.acceptRoutes;
                status.shieldsUp = parsed.shieldsUp;
                status.operatorUser = parsed.operatorUser;
            }
            prefs = {}; // Only sanitized fields survive the private prefs result.
            if (completion) completion(std::move(status));
        });
    });
}

void Service::selectExitNode(const QString &target, bool allowLan,
                             std::function<void(bool, QString)> completion)
{
    selectExitNode(target, std::optional<bool>(allowLan), false, std::move(completion));
}

void Service::selectExitNode(const QString &target, std::optional<bool> allowLan,
                             std::function<void(bool, QString)> completion)
{
    selectExitNode(target, allowLan, false, std::move(completion));
}

void Service::selectExitNode(const QString &target, std::optional<bool> allowLan,
                             bool disableAdvertiseExitNode,
                             std::function<void(bool, QString)> completion)
{
    QString error;
    const auto args = buildSetExitNodeArgs(target, allowLan, disableAdvertiseExitNode, &error);
    if (args.isEmpty()) {
        QTimer::singleShot(0, this, [completion = std::move(completion), error] {
            if (completion) completion(false, error);
        });
        return;
    }
    run(args, [completion = std::move(completion)](CommandResult result) {
        const bool success = result.exitCode == 0;
        const auto error = success ? QString() : commandError(result);
        result = {};
        if (completion) completion(success, error);
    });
}

void Service::setRunning(bool up, std::function<void(bool, QString)> completion)
{
    run(buildSetRunningArgs(up), [completion = std::move(completion)](CommandResult result) {
        const bool success = result.exitCode == 0;
        const auto error = success ? QString() : commandError(result);
        result = {};
        if (completion) completion(success, error);
    });
}

void Service::setAdvertiseExitNode(bool advertise, bool clearExitNode,
                                   std::function<void(bool, QString)> completion)
{
    run(buildSetAdvertiseExitNodeArgs(advertise, clearExitNode),
        [completion = std::move(completion)](CommandResult result) {
        const bool success = result.exitCode == 0;
        const auto error = success ? QString() : commandError(result);
        result = {};
        if (completion) completion(success, error);
    });
}

void Service::setBoolPref(BoolPref pref, bool enabled,
                          std::function<void(bool, QString)> completion)
{
    run(buildSetBoolPrefArgs(pref, enabled),
        [completion = std::move(completion)](CommandResult result) {
        const bool success = result.exitCode == 0;
        const auto error = success ? QString() : commandError(result);
        result = {};
        if (completion) completion(success, error);
    });
}
} // namespace Tailscale

#pragma once

#include "uilanguage.h"
#include <QString>

namespace PlatformCapabilities {

inline bool unifiedCaptureMenu()
{
#ifdef Q_OS_LINUX
    return true;
#else
    return false;
#endif
}

inline bool supportsInlineHotspotSubpage()
{
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    return false;
#else
    return true;
#endif
}

inline QString emptySearchFooterHint()
{
#ifdef Q_OS_MACOS
    return UiLanguage::text("0 个匹配 · 右键悬浮球「开始」可呼出聚焦搜索");
#else
    return UiLanguage::text("0 个匹配 · 右键悬浮球「开始」可呼出 KRunner");
#endif
}

inline QString hotspotRowTitle()
{
#ifdef Q_OS_MACOS
    return UiLanguage::text("互联网共享");
#else
    return UiLanguage::text("个人热点");
#endif
}

inline QString hotspotRowTooltip()
{
#ifdef Q_OS_MACOS
    return UiLanguage::text("点击打开 macOS 互联网共享设置");
#else
    return UiLanguage::text("点击圆标一键开关个人热点");
#endif
}

inline QString hotspotIdleSubtitle(const QString &ssid)
{
#ifdef Q_OS_MACOS
    Q_UNUSED(ssid);
    return UiLanguage::text("未开启");
#else
    return ssid + QStringLiteral(" · WPA3");
#endif
}

} // namespace PlatformCapabilities

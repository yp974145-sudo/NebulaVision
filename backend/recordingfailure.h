#pragma once
#include <QByteArray>
#include <QString>

// 只返回固定类别。原始 stderr 可能包含带签名的地址、账号和本机路径。
inline QString recordingFailure(const QByteArray &stderrBytes)
{
    const QByteArray message = stderrBytes.toLower();
    if (message.contains("no space left")) return "disk_full";
    if (message.contains("permission denied")) return "permission_denied";
    if (message.contains("401 unauthorized") || message.contains("403 forbidden")) return "media_denied";
    if (message.contains("connection refused")) return "connection_refused";
    if (message.contains("timed out")) return "network_timeout";
    if (message.contains("connection reset") || message.contains("network is unreachable")) return "network_lost";
    // Windows 版 FFmpeg 有时只报告数字错误码，不能据此推断为拒绝连接。
    if (message.contains("connection to tcp://") && message.contains("failed")) return "connect_failed";
    if (message.contains("unknown encoder") || message.contains("opening encoder")) return "encoder_unavailable";
    if (message.contains("invalid data")) return "invalid_media";
    return "ffmpeg_failed";
}

#pragma once
#include <QJsonObject>
#include <QThreadPool>

namespace Detection {
inline QThreadPool &pool() {
    // Match detector/worker.py. Queued jobs do not occupy HTTP worker threads.
    struct Pool final : QThreadPool {
        Pool() { setMaxThreadCount(2); }
    };
    static Pool instance;
    return instance;
}

inline QString checkReply(const QJsonObject &result, const QString &id, const QJsonObject &config) {
    if (result.value("jobId").toString() != "job-" + id ||
        !result.value("synthetic").isBool() || !result.value("detections").isArray())
        return "INVALID_RPC_RESPONSE";
    const bool synthetic = result.value("synthetic").toBool();
    const auto mode = config.value("detection_mode").toString("test");
    if (mode == "test" && synthetic) return {};
    const auto version = config.value("model_version").toString();
    if (mode == "onnx" && !synthetic && !version.isEmpty() &&
        result.value("modelVersion").toString() == version) return {};
    return "MODEL_MISMATCH";
}
} // namespace Detection

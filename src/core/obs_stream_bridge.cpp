#include "core/obs_stream_bridge.hpp"

#include <obs-module.h>

#include <QMetaObject>

#include "core/bili_protocol.hpp"

namespace olivetools {

ObsStreamBridge::ObsStreamBridge(QObject *parent)
    : QObject(parent)
{
    obs_frontend_add_event_callback(&ObsStreamBridge::onFrontendEvent, this);
}

ObsStreamBridge::~ObsStreamBridge()
{
    obs_frontend_remove_event_callback(&ObsStreamBridge::onFrontendEvent, this);
}

bool ObsStreamBridge::applyStreamEndpoint(StreamProtocol protocol, const StreamEndpoint &endpoint, QString *errorOut)
{
    if (!endpoint.isValid()) {
        if (errorOut) *errorOut = QStringLiteral("所选协议的推流地址或推流码为空");
        return false;
    }

    if (isObsStreaming()) {
        if (errorOut) *errorOut = QStringLiteral("OBS 当前正在推流，无法修改推流服务器设置");
        return false;
    }

    QString server;
    QString key;
    if (protocol == StreamProtocol::Srt) {
        if (!protocol::isStandardSrtUrl(endpoint.addr.toStdString())) {
            if (errorOut) {
                *errorOut = QStringLiteral("B 站返回的 SRT 地址为私有协议（rtmpsrt://，仅官方直播姬支持），OBS 原生不支持，请使用 RTMP-1 或 RTMP-2");
            }
            return false;
        }
        server = QString::fromStdString(protocol::composeSrtUrl(endpoint.addr.toStdString(), endpoint.code.toStdString()));
        key.clear();
    } else {
        server = endpoint.addr;
        key = endpoint.code;
    }

    obs_data_t *settings = obs_data_create();
    obs_data_set_string(settings, "server", server.toUtf8().constData());
    obs_data_set_string(settings, "key", key.toUtf8().constData());
    obs_data_set_bool(settings, "use_auth", false);

    obs_service_t *service = obs_service_create("rtmp_custom", "olivetools_bili_custom_service", settings, nullptr);
    obs_data_release(settings);

    if (!service) {
        if (errorOut) *errorOut = QStringLiteral("创建 OBS 自定义推流服务失败");
        return false;
    }

    obs_frontend_set_streaming_service(service);
    obs_frontend_save_streaming_service();
    obs_service_release(service);

    blog(
        LOG_INFO,
        "[OLiveTools] Applied %s stream service to OBS (server=%s)",
        protocol == StreamProtocol::Srt ? "SRT" : "RTMP",
        protocol::maskString(server.toStdString(), 10, 5).c_str());
    return true;
}

bool ObsStreamBridge::isObsStreaming() const
{
    return obs_frontend_streaming_active();
}

void ObsStreamBridge::startObsStreaming()
{
    if (!obs_frontend_streaming_active()) {
        blog(LOG_INFO, "[OLiveTools] Starting OBS streaming...");
        obs_frontend_streaming_start();
    }
}

void ObsStreamBridge::stopObsStreaming()
{
    if (obs_frontend_streaming_active()) {
        blog(LOG_INFO, "[OLiveTools] Stopping OBS streaming...");
        obs_frontend_streaming_stop();
    }
}

void ObsStreamBridge::onFrontendEvent(enum obs_frontend_event event, void *privateData)
{
    auto *self = static_cast<ObsStreamBridge *>(privateData);
    if (!self) return;

    switch (event) {
    case OBS_FRONTEND_EVENT_STREAMING_STARTED:
        QMetaObject::invokeMethod(self, &ObsStreamBridge::obsStreamingStarted, Qt::QueuedConnection);
        break;
    case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
        QMetaObject::invokeMethod(self, &ObsStreamBridge::obsStreamingStopped, Qt::QueuedConnection);
        break;
    case OBS_FRONTEND_EVENT_EXIT:
        emit self->obsExiting();
        break;
    default:
        break;
    }
}

} // namespace olivetools

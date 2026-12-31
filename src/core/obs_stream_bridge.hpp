#pragma once

#include <obs-frontend-api.h>

#include <QObject>
#include <QString>

#include "core/models.hpp"

namespace olivetools {

class ObsStreamBridge : public QObject {
    Q_OBJECT

public:
    explicit ObsStreamBridge(QObject *parent = nullptr);
    ~ObsStreamBridge() override;

    bool applyStreamEndpoint(StreamProtocol protocol, const StreamEndpoint &endpoint, QString *errorOut = nullptr);
    bool isObsStreaming() const;
    void startObsStreaming();
    void stopObsStreaming();

signals:
    void obsStreamingStarted();
    void obsStreamingStopped();
    void obsExiting();

private:
    static void onFrontendEvent(enum obs_frontend_event event, void *privateData);
};

} // namespace olivetools

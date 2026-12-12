#pragma once

#include <QList>
#include <xf86drmMode.h>

// Qt's linuxfb DRM backend sets its mode only at startup. Reclaiming DRM
// master alone cannot recover after an external player changes that mode.
namespace DrmDisplay {

struct Api {
    decltype(&drmModeGetResources) resources = drmModeGetResources;
    decltype(&drmModeFreeResources) freeResources = drmModeFreeResources;
    decltype(&drmModeGetCrtc) crtc = drmModeGetCrtc;
    decltype(&drmModeFreeCrtc) freeCrtc = drmModeFreeCrtc;
    decltype(&drmModeGetConnector) connector = drmModeGetConnector;
    decltype(&drmModeFreeConnector) freeConnector = drmModeFreeConnector;
    decltype(&drmModeGetEncoder) encoder = drmModeGetEncoder;
    decltype(&drmModeFreeEncoder) freeEncoder = drmModeFreeEncoder;
    decltype(&drmModeSetCrtc) setCrtc = drmModeSetCrtc;
};

struct Crtc {
    drmModeCrtc value = {};
    QList<uint32_t> connectors;
};

inline QList<Crtc> capture(int fd, const Api &api = {})
{
    QList<Crtc> saved;
    drmModeResPtr resources = api.resources(fd);
    if (!resources) return saved;
    for (int i = 0; i < resources->count_crtcs; ++i) {
        drmModeCrtcPtr crtc = api.crtc(fd, resources->crtcs[i]);
        if (!crtc) continue;
        if (crtc->mode_valid && crtc->buffer_id) {
            Crtc state;
            state.value = *crtc;
            for (int j = 0; j < resources->count_connectors; ++j) {
                drmModeConnectorPtr connector = api.connector(fd, resources->connectors[j]);
                if (!connector) continue;
                if (connector->encoder_id) {
                    drmModeEncoderPtr encoder = api.encoder(fd, connector->encoder_id);
                    if (encoder) {
                        if (encoder->crtc_id == crtc->crtc_id)
                            state.connectors.append(connector->connector_id);
                        api.freeEncoder(encoder);
                    }
                }
                api.freeConnector(connector);
            }
            if (!state.connectors.isEmpty()) saved.append(state);
        }
        api.freeCrtc(crtc);
    }
    api.freeResources(resources);
    return saved;
}

inline bool restore(int fd, QList<Crtc> saved, const Api &api = {})
{
    bool restored = true;
    for (Crtc &state : saved) {
        const auto &crtc = state.value;
        if (api.setCrtc(fd, crtc.crtc_id, crtc.buffer_id, crtc.x, crtc.y,
                        state.connectors.data(), int(state.connectors.size()), &state.value.mode) < 0)
            restored = false;
    }
    return restored;
}

} // namespace DrmDisplay

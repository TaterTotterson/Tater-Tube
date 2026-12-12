#include <QtTest>
#include "platform/DrmDisplayState.h"

namespace {
uint32_t crtcIds[] = {10, 20, 30};
uint32_t connectorIds[] = {1, 2, 3, 4};
drmModeRes resources;
drmModeCrtc crtcs[3];
drmModeConnector connectors[4];
drmModeEncoder encoders[3];
bool resourcesAvailable;
int freedResources, freedCrtcs, freedConnectors, freedEncoders;
struct RestoreCall { int fd; uint32_t crtc, framebuffer, x, y; QList<uint32_t> connectors; drmModeModeInfo mode; };
QList<RestoreCall> calls;

DrmDisplay::Api fakeApi()
{
    DrmDisplay::Api api;
    api.resources = [](int) -> drmModeResPtr { return resourcesAvailable ? &resources : nullptr; };
    api.freeResources = [](drmModeResPtr) { ++freedResources; };
    api.crtc = [](int, uint32_t id) -> drmModeCrtcPtr { return id == 30 ? nullptr : &crtcs[id == 10 ? 0 : 1]; };
    api.freeCrtc = [](drmModeCrtcPtr) { ++freedCrtcs; };
    api.connector = [](int, uint32_t id) -> drmModeConnectorPtr { return &connectors[id - 1]; };
    api.freeConnector = [](drmModeConnectorPtr) { ++freedConnectors; };
    api.encoder = [](int, uint32_t id) -> drmModeEncoderPtr { return &encoders[id - 1]; };
    api.freeEncoder = [](drmModeEncoderPtr) { ++freedEncoders; };
    api.setCrtc = [](int fd, uint32_t crtc, uint32_t fb, uint32_t x, uint32_t y,
                     uint32_t *outputs, int count, drmModeModeInfoPtr mode) -> int {
        RestoreCall call{fd, crtc, fb, x, y, {}, *mode};
        for (int i = 0; i < count; ++i) call.connectors.append(outputs[i]);
        calls.append(call);
        return 0;
    };
    return api;
}
}

class DrmDisplayStateTest : public QObject {
    Q_OBJECT
private slots:
    void init() {
        resources = {};
        resources.count_crtcs = 3; resources.crtcs = crtcIds;
        resources.count_connectors = 4; resources.connectors = connectorIds;
        for (int i = 0; i < 3; ++i) {
            crtcs[i] = {}; crtcs[i].crtc_id = crtcIds[i];
            crtcs[i].buffer_id = 100 + i; crtcs[i].mode_valid = 1;
            crtcs[i].x = 2 + i; crtcs[i].y = 4 + i;
            crtcs[i].mode.hdisplay = 720 + i; crtcs[i].mode.vdisplay = 1280 + i;
            encoders[i] = {}; encoders[i].crtc_id = i < 2 ? 10 : 20;
        }
        for (int i = 0; i < 4; ++i) {
            connectors[i] = {}; connectors[i].connector_id = i + 1;
            connectors[i].encoder_id = i < 3 ? i + 1 : 0;
        }
        resourcesAvailable = true;
        freedResources = freedCrtcs = freedConnectors = freedEncoders = 0;
        calls.clear();
    }
    void restoresOriginalBuffersModesAndClonedOutputsAfterPlayerChangesThem() {
        const auto api = fakeApi();
        const auto saved = DrmDisplay::capture(17, api);
        QCOMPARE(saved.size(), 2);
        QCOMPARE(freedResources, 1); QCOMPARE(freedCrtcs, 2);
        QCOMPARE(freedConnectors, 8); QCOMPARE(freedEncoders, 6);
        // The external application has replaced the framebuffers and modes.
        crtcs[0].buffer_id = 999; crtcs[0].mode.hdisplay = 320;
        connectors[0].encoder_id = 0;
        QVERIFY(DrmDisplay::restore(17, saved, api));
        QCOMPARE(calls.size(), 2);
        QCOMPARE(calls[0].fd, 17); QCOMPARE(calls[0].crtc, 10u);
        QCOMPARE(calls[0].framebuffer, 100u);
        QCOMPARE(calls[0].x, 2u); QCOMPARE(calls[0].y, 4u);
        QCOMPARE(calls[0].connectors, QList<uint32_t>({1, 2}));
        QCOMPARE(calls[0].mode.hdisplay, uint16_t(720));
        QCOMPARE(calls[0].mode.vdisplay, uint16_t(1280));
        QCOMPARE(calls[1].crtc, 20u); QCOMPARE(calls[1].framebuffer, 101u);
        QCOMPARE(calls[1].connectors, QList<uint32_t>({3}));
    }
    void missingOrInactiveDisplaysAreNotSaved() {
        const auto api = fakeApi();
        resourcesAvailable = false;
        QVERIFY(DrmDisplay::capture(17, api).isEmpty());
        QCOMPARE(freedResources, 0);
        resourcesAvailable = true;
        crtcs[0].mode_valid = 0; crtcs[1].buffer_id = 0;
        QVERIFY(DrmDisplay::capture(17, api).isEmpty());
        QCOMPARE(freedCrtcs, 2); QCOMPARE(freedResources, 1);
        QCOMPARE(freedConnectors, 0);
    }
    void failedRestoreStillAttemptsOtherOutputs() {
        auto api = fakeApi();
        const auto saved = DrmDisplay::capture(17, api);
        int attempts = 0;
        // Use a separate callback rather than a real DRM device in the test.
        api.setCrtc = [](int, uint32_t crtc, uint32_t, uint32_t, uint32_t,
                         uint32_t *, int, drmModeModeInfoPtr) -> int {
            calls.append({0, crtc, 0, 0, 0, {}, {}});
            return crtc == 10 ? -1 : 0;
        };
        QVERIFY(!DrmDisplay::restore(17, saved, api));
        attempts = calls.size();
        QCOMPARE(attempts, 2);
        QCOMPARE(calls[1].crtc, 20u);
    }
};

QTEST_GUILESS_MAIN(DrmDisplayStateTest)
#include "DrmDisplayStateTest.moc"

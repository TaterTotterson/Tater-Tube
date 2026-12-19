#pragma once

#include <QByteArray>
#include <algorithm>

namespace MenuCue {

// Both sounds are already converted to native signed 16-bit stereo. Blend
// two milliseconds at the next unread frame instead of cutting to the start
// of the new sound. QByteArray only detaches when there is actual overlap.
inline QByteArray transition(const QByteArray &playing, qsizetype offset,
                             QByteArray next, int sampleRate)
{
    constexpr qsizetype channels = 2;
    constexpr qsizetype frameBytes = channels * sizeof(qint16);
    if (offset <= 0 || offset >= playing.size() || offset % frameBytes != 0)
        return next;
    const auto frames = std::min<qsizetype>({sampleRate / 500,
        (playing.size() - offset) / frameBytes, next.size() / frameBytes});
    if (frames <= 0) return next;
    const auto *old = reinterpret_cast<const qint16 *>(playing.constData() + offset);
    auto *out = reinterpret_cast<qint16 *>(next.data());
    for (qsizetype frame = 0; frame < frames; ++frame) {
        for (qsizetype channel = 0; channel < channels; ++channel) {
            const auto i = frame * channels + channel;
            out[i] = qint16((old[i] * (frames - frame) + out[i] * frame) / frames);
        }
    }
    return next;
}

} // namespace MenuCue

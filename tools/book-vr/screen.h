#pragma once
#include <DirectXMath.h>
#include <openxr/openxr.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>

constexpr XrPosef identity{{0, 0, 0, 1}, {}};

inline XrVector3f operator+(XrVector3f a, XrVector3f b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline XrVector3f operator-(XrVector3f a, XrVector3f b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline XrVector3f rotate(XrQuaternionf q, XrVector3f p) {
    using namespace DirectX;
    XMFLOAT3 v;
    XMStoreFloat3(&v, XMVector3Rotate(XMVectorSet(p.x, p.y, p.z, 0), XMVectorSet(q.x, q.y, q.z, q.w)));
    return {v.x, v.y, v.z};
}

inline XrPosef compose(XrPosef parent, XrPosef child) {
    using namespace DirectX;
    const auto a = parent.orientation;
    const auto b = child.orientation;
    XMFLOAT4 q;
    XMStoreFloat4(&q, XMQuaternionNormalize(XMQuaternionMultiply(
        XMVectorSet(b.x, b.y, b.z, b.w), XMVectorSet(a.x, a.y, a.z, a.w))));
    return {{q.x, q.y, q.z, q.w}, parent.position + rotate(a, child.position)};
}

inline XrPosef relativeTo(XrPosef parent, XrPosef world) {
    const auto q = parent.orientation;
    const XrQuaternionf inverse{-q.x, -q.y, -q.z, q.w};
    return compose({inverse, {}}, {world.orientation, world.position - parent.position});
}

inline XrPosef smoothGrabPose(XrPosef current, XrPosef target, float seconds) {
    using namespace DirectX;
    // Use a 35 ms time constant so smoothing feels similar at different refresh rates.
    const float blend = 1.f - std::exp(-seconds / .035f);
    const auto a = current.orientation;
    const auto b = target.orientation;
    XMFLOAT4 q;
    XMStoreFloat4(&q, XMQuaternionNormalize(XMQuaternionSlerp(
        XMVectorSet(a.x, a.y, a.z, a.w), XMVectorSet(b.x, b.y, b.z, b.w), blend)));
    const auto delta = target.position - current.position;
    return {{q.x, q.y, q.z, q.w}, current.position +
        XrVector3f{delta.x * blend, delta.y * blend, delta.z * blend}};
}

struct QuestExit {
    using Clock = std::chrono::steady_clock;
    std::optional<Clock::time_point> since;

    bool update(bool left, bool right, Clock::time_point now) {
        if (!left || !right) {
            since.reset();
            return false;
        }
        if (!since) since = now;
        return now - *since >= std::chrono::seconds(2);
    }
};

struct Screen {
    static constexpr float defaultWidth = 2.4f;
    static constexpr float minWidth = .6f, maxWidth = 6.f;
    XrPosef pose = identity;
    float width = defaultWidth;
    bool anchored = false;
    int grabbed = -1;
    std::optional<XrPosef> screenInHand;
    bool previousClick = false;

    void update(XrPosef head, bool click, const bool (&hold)[2],
                const std::optional<XrPosef> (&hands)[2], float resize, float seconds) {
        const bool reset = !anchored || (click && !previousClick);
        previousClick = click;
        if (reset) {
            // Place the panel at eye height and upright even if the user is looking down.
            const auto facing = rotate(head.orientation, {0, 0, -1});
            const float yaw = std::atan2(-facing.x, -facing.z) * 0.5f;
            pose.orientation = {0, std::sin(yaw), 0, std::cos(yaw)};
            pose.position = head.position + rotate(pose.orientation, {0, 0, -2.1f});
            width = defaultWidth;
            grabbed = -1;
            screenInHand.reset();
            anchored = true;
        }
        if (click) return;
        if (grabbed >= 0 && !hold[grabbed]) {
            grabbed = -1;
            screenInHand.reset();
        }
        if (grabbed < 0) {
            if (hold[0] && hands[0]) grabbed = 0;
            else if (hold[1] && hands[1]) grabbed = 1;
        }
        if (grabbed >= 0) {
            const auto& hand = hands[grabbed];
            if (!hand) screenInHand.reset();
            else if (!screenInHand) screenInHand = relativeTo(*hand, pose);
            else pose = smoothGrabPose(pose, compose(*hand, *screenInHand), seconds);
        }
        if (std::abs(resize) > 0.20f) {
            const float stick = std::copysign((std::abs(resize) - 0.20f) / 0.80f, resize);
            width = std::clamp(width * std::exp(stick * std::min(seconds, 0.05f)), minWidth, maxWidth);
        }
    }
};

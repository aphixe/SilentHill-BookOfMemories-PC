#pragma once
#include "screen.h"
#include <iomanip>
#include <istream>
#include <limits>
#include <locale>
#include <ostream>
#include <string>

inline bool readScreenLayout(std::istream& in, XrReferenceSpaceType space, Screen& screen) {
    in.imbue(std::locale::classic());
    std::string version;
    int savedSpace{};
    XrPosef pose{};
    float width{};
    auto& p = pose.position;
    auto& q = pose.orientation;
    if (!(in >> version >> savedSpace >> p.x >> p.y >> p.z >> q.x >> q.y >> q.z >> q.w >> width)
        || version != "BookVR-Screen-1" || savedSpace != int(space)
        || !(in >> std::ws).eof()) return false;
    const float lengthSquared = q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w;
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)
        || !std::isfinite(lengthSquared) || std::abs(lengthSquared - 1.f) > .001f
        || !std::isfinite(width) || width < Screen::minWidth || width > Screen::maxWidth) return false;
    screen.pose = compose(identity, pose);
    screen.width = width;
    screen.anchored = true;
    return true;
}

inline void writeScreenLayout(std::ostream& out, XrReferenceSpaceType space, const Screen& screen) {
    out.imbue(std::locale::classic());
    const auto& p = screen.pose.position;
    const auto& q = screen.pose.orientation;
    out << "BookVR-Screen-1 " << int(space) << '\n'
        << std::setprecision(std::numeric_limits<float>::max_digits10)
        << p.x << ' ' << p.y << ' ' << p.z << '\n'
        << q.x << ' ' << q.y << ' ' << q.z << ' ' << q.w << '\n'
        << screen.width << '\n';
}

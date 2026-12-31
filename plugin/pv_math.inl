// Pure sums of the hands and weapons: vectors, rotations, the grip frame and the weight and kick of the guns.
// Same formulas as mod/pragmata_vr.lua (see the comments there); no engine calls, so tools/test_math can compare
// them with the Lua ones outside the game.
namespace pvm {

struct V { double x = 0, y = 0, z = 0; };
inline V operator+(V a, V b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline V operator-(V a, V b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline V operator*(V a, double k) { return { a.x * k, a.y * k, a.z * k }; }
inline double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V cross(V a, V b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline double len(V a) { return std::sqrt(dot(a, a)); }
inline V unit(V a) { const double l = len(a); return { a.x / l, a.y / l, a.z / l }; }

struct R { V a[3]; };                                       // the three axes in the world
inline V apply(const R& m, V v) { return m.a[0] * v.x + m.a[1] * v.y + m.a[2] * v.z; }
inline V inv(const R& m, V v) { return { dot(m.a[0], v), dot(m.a[1], v), dot(m.a[2], v) }; }
inline R mul(const R& a, const R& b) { return { { apply(a, b.a[0]), apply(a, b.a[1]), apply(a, b.a[2]) } }; }

struct Q { double w = 1, x = 0, y = 0, z = 0; };
inline Q qmul(Q a, Q b) {
    return { a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
             a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w };
}
inline Q conj(Q q) { return { q.w, -q.x, -q.y, -q.z }; }
inline double qdot(Q a, Q b) { return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z; }
inline Q norm(Q q) { const double l = std::sqrt(qdot(q, q)); return { q.w / l, q.x / l, q.y / l, q.z / l }; }
inline Q about(V axis, double angle) { const double s = std::sin(angle * 0.5); return { std::cos(angle * 0.5), axis.x * s, axis.y * s, axis.z * s }; }
inline V rotvec(Q q) {                                      // axis times angle, the short way round
    if (q.w < 0) q = { -q.w, -q.x, -q.y, -q.z };
    const double s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    const double k = s > 1e-7 ? 2 * std::atan2(s, q.w) / s : 2;
    return { q.x * k, q.y * k, q.z * k };
}
inline R axes(Q q) {
    const double w = q.w, x = q.x, y = q.y, z = q.z;
    return { { { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) },
               { 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w) },
               { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) } } };
}
inline V turn(Q q, V v) { return apply(axes(q), v); }

inline Q quat(const R& m) {
    const double m00 = m.a[0].x, m10 = m.a[0].y, m20 = m.a[0].z, m01 = m.a[1].x, m11 = m.a[1].y, m21 = m.a[1].z,
                 m02 = m.a[2].x, m12 = m.a[2].y, m22 = m.a[2].z, t = m00 + m11 + m22;
    if (t > 0) { const double k = std::sqrt(t + 1) * 2; return { k / 4, (m21 - m12) / k, (m02 - m20) / k, (m10 - m01) / k }; }
    if (m00 > m11 && m00 > m22) { const double k = std::sqrt(1 + m00 - m11 - m22) * 2; return { (m21 - m12) / k, k / 4, (m01 + m10) / k, (m02 + m20) / k }; }
    if (m11 > m22) { const double k = std::sqrt(1 + m11 - m00 - m22) * 2; return { (m02 - m20) / k, (m01 + m10) / k, k / 4, (m12 + m21) / k }; }
    const double k = std::sqrt(1 + m22 - m00 - m11) * 2;
    return { (m10 - m01) / k, (m02 + m20) / k, (m12 + m21) / k, k / 4 };
}

// Smallest rotation that takes direction a to direction b, applied to m.
inline R swing(const R& m, V a, V b) {
    a = unit(a), b = unit(b);
    const V k = cross(a, b);
    const double c = dot(a, b);
    if (c < -0.9999) return m;
    const auto one = [&](V v) { return v * c + cross(k, v) + k * (dot(k, v) / (1 + c)); };
    return { { one(m.a[0]), one(m.a[1]), one(m.a[2]) } };
}

// Frame of a weapon held in the controller, from the grip pose. side = 1 right hand, -1 left hand.
struct Grip { double pitch, x, y, z; };                     // cfg.gun_pitch (degrees), gun_x, gun_y, gun_z
constexpr double PI = 3.14159265358979323846;
inline void grip_frame(const Grip& g, V gp, const R& gr, double side, R& W, V& pos) {
    const double a = g.pitch * PI / 180;
    const V up0 = gr.a[2] * -1, fw0 = gr.a[1] * -1;
    const V barrel = unit(up0 * std::cos(a) + fw0 * std::sin(a));
    const V top = unit(up0 * std::sin(a) - fw0 * std::cos(a));
    W = { { cross(top, barrel), top, barrel } };
    pos = gp + W.a[0] * (-g.x * side) + W.a[1] * g.y + W.a[2] * g.z;
}

// ---- weight and kick ----
struct Gun { const char* name; double mass, L, b, kick, recover, side, thump, rise; bool proc; };
constexpr Gun GUNS[] = {
    { "wp7900", 1.1, 0.27, 0.06, 7, 0.24, 0, 0, 0, false }, { "wp20000", 1.1, 0.27, 0.06, 7, 0.24, 0, 0, 0, false },
    { "wp7000", 5.0, 0.7, 0.16, 3, 0.28, 0.35, 0, 0, false },
    { "wp10100", 11.0, 1.0, 0.25, 0, 0, 0, 0, 0, true }, { "wp7700", 11.0, 1.0, 0.25, 0, 0, 0, 0, 0, true },
    { "wp8000", 14.0, 1.0, 0.28, 28, 0.36, 0, 0.035, 70, false },
    { "wp8100", 11.0, 0.95, 0.25, 0.8, 0.20, 0, 0, 0, false },
    { "wp8200", 10.0, 0.9, 0.22, 12, 0.30, 0, 0, 0, false },
    { "wp7600", 10.0, 0.8, 0.2, 2.5, 0.24, 0, 0, 0, false },
    { "wp7800", 10.0, 0.85, 0.22, 12, 0.30, 0, 0, 0, false },
    { "wp8300", 10.0, 0.85, 0.22, 10, 0.30, 0, 0, 0, false },
    { "wp8500", 10.0, 0.8, 0.2, 8, 0.30, 0, 0, 0, false },
    { "wp8600", 12.0, 1.0, 0.25, 4, 0.25, 0, 0, 0, false },
    { "wp8700", 10.0, 0.8, 0.2, 10, 0.30, 0, 0, 0, false },
    { "wp8900", 10.0, 0.8, 0.2, 8, 0.30, 0, 0, 0, false },
    { "wp9000", 13.0, 1.0, 0.22, 0, 0.30, 0, 0, 0, false },
    { "wp9100", 16.0, 1.2, 0.32, 30, 0.36, 0, 0.035, 70, false },
};
constexpr Gun OTHER = { "", 2.0, 0.5, 0.10, 4, 0.25, 0, 0, 0, false };
inline const Gun& gun_of(const std::string& name) {
    for (const auto& g : GUNS) if (name == g.name) return g;
    return OTHER;
}

// The fixed kick curves (from the user's RE5 VR mod, its 12-gauge): metres back, degrees up and rolled, seconds up and
// back, share left with two hands. The wave gun is a big energy blast: more shove back, less flip, a heavier return.
struct Proc { double back, pitch, roll, rise, recover, two; };
constexpr Proc SHOTGUN = { 0.14, 38, 12, 0.055, 0.40, 0.4 };
// The wave gun from momentum (assumed blast 30 N s, twice a 12-gauge; gun 11 kg + forearm 2.5 kg): v = J/M = 2.2 m/s.
// Braking that in 0.14 s gives 16 cm, which the user felt as a push: the impact asked for is shorter and further,
// 21 cm in 0.065 s. The muzzle climb would be about 5 degrees; shown as 14, a game has to be felt.
constexpr Proc WAVE = { 0.21, 14, 4, 0.065, 0.60, 0.65 };
inline const Proc& proc_of(const std::string& name) { return name == "wp10100" ? WAVE : SHOTGUN; }
constexpr double STEP = 0.002, FASTEST = 120, TURN_LEASH = 0.8, PLACE_LEASH = 0.15;

struct State {
    std::string name;                                       // empty: nothing in the hand
    long long frame = -1;
    double t = 0; bool has_t = false;
    V tx, x, v, w; Q tq, q;
    double climb = 0, climbV = 0, climbGoal = 0, yaw = 0, yawV = 0, yawGoal = 0, thump = 0, thumpV = 0, thumpGoal = 0;
    bool proc = false; double proc_t = 0, proc_from = 0, proc_scale = 0, procN = 0;
    double two = 0, lag = 0;
    V offMove; Q offTurn;
};

inline void in_hand(State& S, V p, Q q) {
    S.tx = S.x = p, S.tq = S.q = q;
    S.v = {}, S.w = {};
    S.climb = S.climbV = S.climbGoal = S.yaw = S.yawV = S.yawGoal = S.thump = S.thumpV = S.thumpGoal = 0;
    S.proc = false, S.procN = 0;
}

// A shot really went off. `chance` is uniform in [0, 1].
inline bool kick_shot(State& S, double k, double now, double chance) {
    if (S.name.empty() || k <= 0) return false;
    const Gun& G = gun_of(S.name);
    const double two = S.two;
    if (G.proc) {
        S.proc = true, S.proc_t = now, S.proc_from = S.procN, S.proc_scale = (1 - (1 - proc_of(S.name).two) * two) * k;
        return true;
    }
    const double hands = (1 - 0.7 * two) * (1 - 0.25 * two) * k;
    const double rad = G.kick * hands * PI / 180;
    S.climbGoal = std::min(S.climbGoal + rad, 40 * PI / 180);
    S.thumpGoal = std::min(S.thumpGoal + G.thump * hands, 0.06);
    if (G.side > 0) S.yawGoal = std::max(-0.17, std::min(0.17, S.yawGoal + (-0.45 + 0.55 * (chance * 2 - 1)) * G.side * rad));
    return true;
}

inline void spring(State& S, V p, Q q, const Gun& G, double dt, double weight) {
    const V vt = (p - S.tx) * (1 / dt), wt = rotvec(qmul(q, conj(S.tq))) * (1 / dt);
    if (weight <= 0 || len(vt) > 20) {                      // no weight, or the controller was lost and found
        S.x = p, S.q = q, S.v = vt, S.w = wt, S.tx = p, S.tq = q;
        return;
    }
    const double grip = 1 + 3 * S.two;
    const double m = std::max(G.mass * weight, 0.05);
    const double soft = std::min(1.0, 4 / G.mass);
    const double k = std::min(4000 * soft * grip, m * FASTEST * FASTEST);
    const double c = 2 * std::sqrt(k * m), force = 400 * grip, torque = 100 * grip;
    const double kA = (400 + 3 * G.mass * 9.81 * G.b) * soft * grip;
    const double across = m * (G.L * G.L / 12 + G.b * G.b);
    const double kAxis[3] = { kA, kA, kA * 0.25 }, own[3] = { across, across, std::max(m * 0.0025, across / 10) };
    double I[3], D[3];
    for (int i = 0; i < 3; ++i) I[i] = std::max(own[i], kAxis[i] / (FASTEST * FASTEST)), D[i] = 2 * std::sqrt(kAxis[i] * I[i]);
    const int n = static_cast<int>(std::max(1.0, std::min(30.0, std::ceil(dt / STEP - 1e-4))));
    const double h = dt / n;
    const V dq = rotvec(qmul(q, conj(S.tq)));
    for (int step = 1; step <= n; ++step) {
        const double a = static_cast<double>(step) / n;
        const V target = S.tx + (p - S.tx) * a;
        const double angle = len(dq) * a;
        const Q want = angle > 1e-7 ? norm(qmul(about(unit(dq), angle), S.tq)) : S.tq;
        V f = (target - S.x) * k + (vt - S.v) * c;          // the grip
        if (len(f) > force) f = f * (force / len(f));
        const V off0 = target - S.x, accel = f * (1 / m);
        S.v = S.v + accel * h;
        S.x = S.x + S.v * h;
        if (dot(off0, target - S.x) < 0) S.x = target, S.v = vt;    // no return past the hand
        const V off = target - S.x;
        if (len(off) > PLACE_LEASH) S.x = target + unit(off) * -PLACE_LEASH;
        V e = rotvec(qmul(want, conj(S.q)));                // its turn, about its own axes
        const double apart = len(e);
        if (apart > TURN_LEASH) {
            S.q = norm(qmul(about(unit(e), apart - TURN_LEASH), S.q));
            e = e * (TURN_LEASH / apart);
        }
        const R o = axes(S.q);
        const V eL = inv(o, e), dL = inv(o, wt - S.w);
        V pull = { kAxis[0] * eL.x, kAxis[1] * eL.y, kAxis[2] * eL.z }, damp = { D[0] * dL.x, D[1] * dL.y, D[2] * dL.z };
        for (V* part : { &pull, &damp }) {
            part->z = std::max(-torque * 0.25, std::min(torque * 0.25, part->z));
            const double pl = len(*part);
            if (pl > torque) *part = *part * (torque / pl);
        }
        // the centre of mass, ahead of the grip along the barrel, trails the grip's acceleration
        const V tau = pull + damp + inv(o, cross(o.a[2] * -G.b, accel * -m));
        S.w = S.w + apply(o, { tau.x / I[0], tau.y / I[1], tau.z / I[2] }) * h;
        const Q d = qmul({ 0, S.w.x, S.w.y, S.w.z }, S.q);
        S.q = norm({ S.q.w + d.w * 0.5 * h, S.q.x + d.x * 0.5 * h, S.q.y + d.y * 0.5 * h, S.q.z + d.z * 0.5 * h });
        if (dot(e, rotvec(qmul(want, conj(S.q)))) < 0) S.q = want, S.w = wt;
    }
    S.tx = p, S.tq = q;
}

inline void kick_step(State& S, const Gun& G, double dt, double now) {
    const double recover = G.recover > 0 ? G.recover : 0.3;
    S.climbGoal *= std::exp(-dt / recover);
    S.yawGoal *= std::exp(-dt / recover);
    S.thumpGoal *= std::exp(-dt / 0.12);
    const double up = G.rise > 0 ? G.rise : 55;             // up is the gun's force (quick), down is the hand's (soft)
    const int n = static_cast<int>(std::max(1.0, std::ceil(dt / 0.004)));
    const double h = dt / n;
    const auto go = [h](double& x, double& v, double goal, double w) { v += (w * w * (goal - x) - 2 * w * v) * h; x += v * h; };
    for (int i = 0; i < n; ++i) {
        go(S.climb, S.climbV, S.climbGoal, S.climbGoal >= S.climb ? up : 14);
        go(S.yaw, S.yawV, S.yawGoal, std::abs(S.yawGoal) >= std::abs(S.yaw) ? up : 14);
        go(S.thump, S.thumpV, S.thumpGoal, S.thumpGoal >= S.thump ? up * 1.8 : 30);
    }
    if (S.proc) {
        const double t = now - S.proc_t;
        const Proc& P = proc_of(S.name);
        if (t < P.rise) {
            const double u = 1 - t / P.rise;
            S.procN = S.proc_from + (1 - S.proc_from) * (1 - u * u);
        } else {
            const double u = (t - P.rise) / P.recover;
            S.procN = u >= 1 ? 0 : 0.5 * (1 + std::cos(PI * u));
            if (u >= 1) S.proc = false;
        }
    }
}

// The raw pose of the right controller (tracking space) in; the pose of the weighted and kicked gun out, in place.
// `other` = the left controller's position or null. Returns true when the state moved on (once per game frame).
inline bool weigh(State& S, V& p, R& rot, const std::string& name, const V* other, const Grip& grip, double weight,
                  double kick, long long frame, double now) {
    if (weight <= 0 && kick <= 0) { S.name.clear(); return false; }
    const Gun& G = gun_of(name);
    R W; V at;
    grip_frame(grip, p, rot, 1, W, at);
    bool stepped = false;
    if (frame != S.frame || S.name != name) {
        Q q = norm(quat({ { W.a[0] * -1, W.a[1], W.a[2] * -1 } }));
        if (S.name != name || !S.has_t || now - S.t > 0.2) in_hand(S, at, q), S.name = name, S.two = 0;
        const double dt = std::max(0.001, std::min(0.05, now - (S.has_t ? S.t : now)));
        S.t = now, S.has_t = true, S.frame = frame;
        if (qdot(S.q, q) < 0) q = { -q.w, -q.x, -q.y, -q.z };
        double two = 0;
        if (other != nullptr) {
            const V d = *other - at;
            const double along = std::max(0.0, std::min(0.35, dot(d, W.a[2])));
            if (len(d + W.a[2] * -along) < 0.14) two = 1;
        }
        S.two += (two - S.two) * (1 - std::exp(-dt / 0.12));
        spring(S, at, q, G, dt, weight);
        kick_step(S, G, dt, now);

        Q drawn = S.q;
        const R o = axes(S.q);                              // the gun's own right, up, back
        V back, lift;
        drawn = norm(qmul(about(o.a[1], S.yaw), drawn));
        if (std::abs(S.climb) > 1e-5) {
            drawn = norm(qmul(about(o.a[0], S.climb), drawn));  // muzzle up
            const double arm = S.climb * 0.65;                  // the arm folds about the elbow
            lift = o.a[1] * (0.32 * std::sin(arm));
            back = o.a[2] * (0.32 * (1 - std::cos(arm)) + 0.0025 * S.climb * 180 / PI);
        }
        if (S.proc && S.procN > 1e-4) {
            const double k = S.procN * S.proc_scale;
            const Proc& P = proc_of(S.name);
            drawn = norm(qmul(about(o.a[2], -P.roll * PI / 180 * k), qmul(about(o.a[0], P.pitch * PI / 180 * k), drawn)));
            back = back + o.a[2] * (P.back * k);
        }
        back = back + o.a[2] * S.thump;
        S.offTurn = norm(qmul(drawn, conj(q)));
        S.offMove = (S.x - at) + lift + back;
        S.lag = len(rotvec(S.offTurn)) * 180 / PI;
        stepped = true;
    }
    p = at + S.offMove + turn(S.offTurn, p - at);
    for (auto& axis : rot.a) axis = turn(S.offTurn, axis);
    return stepped;
}

}  // namespace pvm

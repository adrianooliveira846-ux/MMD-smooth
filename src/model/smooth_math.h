// Curve math shared by playback and the graph. Channels: pos X,Y,Z then rotation X,Y,Z (degrees).
static const float kAuto = 1e30f;
// Handle types. Step holds the value until the next key.
enum HandleMode { kModeAuto, kModeAligned, kModeFree, kModeVector, kModeStep };
struct Handle {  // left/right speed per frame, left/right length in frames; kAuto = automatic
    float l[6], r[6], a[6], b[6];
    int mode[6];
    Handle() { for (int i = 0; i < 6; ++i) { l[i] = r[i] = a[i] = b[i] = kAuto; mode[i] = kModeAuto; } }
};
struct Key { double frame; double v[6]; Handle h; };
static const double kDeg = 57.295779513082323;
static void ToEuler(const float* q, double* e) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    double s = 2 * (w * x - y * z);
    s = s > 1 ? 1 : (s < -1 ? -1 : s);
    e[0] = std::asin(s) * kDeg;
    if (std::fabs(s) < 0.99999) {
        e[1] = std::atan2(2 * (w * y + x * z), 1 - 2 * (x * x + y * y)) * kDeg;
        e[2] = std::atan2(2 * (w * z + x * y), 1 - 2 * (x * x + z * z)) * kDeg;
    } else {
        e[1] = std::atan2(2 * (w * y - x * z), 1 - 2 * (y * y + z * z)) * kDeg;
        e[2] = 0;
    }
}
static void ToQuat(const double* e, float* q) {
    const double x = e[0] / kDeg / 2, y = e[1] / kDeg / 2, z = e[2] / kDeg / 2;
    const double sx = std::sin(x), cx = std::cos(x), sy = std::sin(y), cy = std::cos(y), sz = std::sin(z), cz = std::cos(z);
    q[0] = float(cy * sx * cz + sy * cx * sz);
    q[1] = float(sy * cx * cz - cy * sx * sz);
    q[2] = float(cy * cx * sz - sy * sx * cz);
    q[3] = float(cy * cx * cz + sy * sx * sz);
}
// Pick the angles closest to the previous key, so curves do not jump
static void Continue(const double* prev, double* e) {
    double best[3] = {0, 0, 0}, score = 1e30;
    for (int option = 0; option < 2; ++option) {
        double c[3] = {option ? 180 - e[0] : e[0], option ? e[1] + 180 : e[1], option ? e[2] + 180 : e[2]};
        double total = 0;
        for (int i = 0; i < 3; ++i) {
            c[i] -= 360 * std::floor((c[i] - prev[i] + 180) / 360);
            total += std::fabs(c[i] - prev[i]);
        }
        if (total < score - 1e-6) { score = total; for (int i = 0; i < 3; ++i) best[i] = c[i]; }
    }
    for (int i = 0; i < 3; ++i) e[i] = best[i];
}
static double AutoSpeed(const std::vector<Key>& k, size_t i, int c) {
    if (i == 0 || i + 1 >= k.size()) return 0;
    const double h0 = k[i].frame - k[i - 1].frame, h1 = k[i + 1].frame - k[i].frame;
    const double d0 = (k[i].v[c] - k[i - 1].v[c]) / h0, d1 = (k[i + 1].v[c] - k[i].v[c]) / h1;
    if (d0 * d1 <= 0) return 0;
    const double a = 2 * h1 + h0, b = h1 + 2 * h0;
    return (a + b) / (a / d0 + b / d1);
}
// side -1 = left handle, +1 = right handle
static void HandlePoint(const std::vector<Key>& k, size_t i, int c, int side, double& x, double& y) {
    const bool exists = side < 0 ? i > 0 : i + 1 < k.size();
    const int mode = k[i].h.mode[c];
    double len = 0, speed = side < 0 ? k[i].h.l[c] : k[i].h.r[c];
    if (mode == kModeAuto || speed == kAuto) speed = AutoSpeed(k, i, c);
    if (mode == kModeVector) speed = 0;
    if (exists) {
        const double gap = std::fabs(k[i + side].frame - k[i].frame);
        len = side < 0 ? k[i].h.a[c] : k[i].h.b[c];
        if (len == kAuto || mode == kModeAuto || mode == kModeVector) len = gap / 3;
        len = len > gap ? gap : len;
        if (mode == kModeVector)  // points straight at the neighbouring key
            speed = (k[i + side].v[c] - k[i].v[c]) / (k[i + side].frame - k[i].frame);
    }
    x = k[i].frame + side * len;
    y = k[i].v[c] + side * len * speed;
}
static double Bez(double a, double b, double c, double d, double u) {
    const double v = 1 - u;
    return v * v * v * a + 3 * v * v * u * b + 3 * v * u * u * c + u * u * u * d;
}
static double Value(const std::vector<Key>& k, size_t i, int c, double frame) {
    double px, py, qx, qy, lo = 0, hi = 1;
    if (k[i].h.mode[c] == kModeStep) return frame < k[i + 1].frame ? k[i].v[c] : k[i + 1].v[c];
    HandlePoint(k, i, c, 1, px, py);
    HandlePoint(k, i + 1, c, -1, qx, qy);
    for (int n = 0; n < 30; ++n) {
        const double m = (lo + hi) / 2;
        (Bez(k[i].frame, px, qx, k[i + 1].frame, m) < frame ? lo : hi) = m;
    }
    return Bez(k[i].v[c], py, qy, k[i + 1].v[c], lo);
}

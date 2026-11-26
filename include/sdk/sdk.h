#pragma once
#include <cstdint>
#include <cstddef>
#include <cmath>
#include <d3d9.h>

// SDK types: FVector, FQuat, FTransform, matrix math, W2S
// Adapted from the example source with updated offsets.

#define FN_PI 3.14159265358979323846f

struct FVector {
    double x, y, z;

    FVector() : x(0), y(0), z(0) {}
    FVector(double x, double y, double z) : x(x), y(y), z(z) {}

    inline double dot(const FVector& v) const { return x * v.x + y * v.y + z * v.z; }
    inline double distance(const FVector& v) const {
        double dx = v.x - x, dy = v.y - y, dz = v.z - z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    FVector operator-(const FVector& v) const { return { x - v.x, y - v.y, z - v.z }; }
    FVector operator+(const FVector& v) const { return { x + v.x, y + v.y, z + v.z }; }
    FVector operator*(double s) const { return { x * s, y * s, z * s }; }
};

struct FVector2D {
    double x, y;
    FVector2D() : x(0), y(0) {}
    FVector2D(double x, double y) : x(x), y(y) {}
};

struct FQuat {
    double x, y, z, w;
};

struct FTransform {
    FQuat rot;
    FVector translation;
    uint8_t pad[8];
    FVector scale;
    uint8_t pad2[8];

    D3DMATRIX to_matrix_with_scale() const {
        FVector s(
            (scale.x == 0.0) ? 1.0 : scale.x,
            (scale.y == 0.0) ? 1.0 : scale.y,
            (scale.z == 0.0) ? 1.0 : scale.z
        );
        double x2 = rot.x + rot.x;
        double y2 = rot.y + rot.y;
        double z2 = rot.z + rot.z;
        double xx2 = rot.x * x2;
        double yy2 = rot.y * y2;
        double zz2 = rot.z * z2;
        double yz2 = rot.y * z2;
        double wx2 = rot.w * x2;
        double xy2 = rot.x * y2;
        double wz2 = rot.w * z2;
        double xz2 = rot.x * z2;
        double wy2 = rot.w * y2;

        D3DMATRIX m;
        m._41 = translation.x;
        m._42 = translation.y;
        m._43 = translation.z;
        m._11 = (1.0 - (yy2 + zz2)) * s.x;
        m._22 = (1.0 - (xx2 + zz2)) * s.y;
        m._33 = (1.0 - (xx2 + yy2)) * s.z;
        m._32 = (yz2 - wx2) * s.z;
        m._23 = (yz2 + wx2) * s.y;
        m._21 = (xy2 - wz2) * s.y;
        m._12 = (xy2 + wz2) * s.x;
        m._31 = (xz2 + wy2) * s.z;
        m._13 = (xz2 - wy2) * s.x;
        m._14 = 0.0f; m._24 = 0.0f; m._34 = 0.0f; m._44 = 1.0f;
        return m;
    }
};
static_assert(sizeof(FTransform) == 0x60, "FTransform must be 0x60");

inline D3DMATRIX matrix_mult(D3DMATRIX pM1, D3DMATRIX pM2) {
    D3DMATRIX pOut;
    pOut._11 = pM1._11 * pM2._11 + pM1._12 * pM2._21 + pM1._13 * pM2._31 + pM1._14 * pM2._41;
    pOut._12 = pM1._11 * pM2._12 + pM1._12 * pM2._22 + pM1._13 * pM2._32 + pM1._14 * pM2._42;
    pOut._13 = pM1._11 * pM2._13 + pM1._12 * pM2._23 + pM1._13 * pM2._33 + pM1._14 * pM2._43;
    pOut._14 = pM1._11 * pM2._14 + pM1._12 * pM2._24 + pM1._13 * pM2._34 + pM1._14 * pM2._44;
    pOut._21 = pM1._21 * pM2._11 + pM1._22 * pM2._21 + pM1._23 * pM2._31 + pM1._24 * pM2._41;
    pOut._22 = pM1._21 * pM2._12 + pM1._22 * pM2._22 + pM1._23 * pM2._32 + pM1._24 * pM2._42;
    pOut._23 = pM1._21 * pM2._13 + pM1._22 * pM2._23 + pM1._23 * pM2._33 + pM1._24 * pM2._43;
    pOut._24 = pM1._21 * pM2._14 + pM1._22 * pM2._24 + pM1._23 * pM2._34 + pM1._24 * pM2._44;
    pOut._31 = pM1._31 * pM2._11 + pM1._32 * pM2._21 + pM1._33 * pM2._31 + pM1._34 * pM2._41;
    pOut._32 = pM1._31 * pM2._12 + pM1._32 * pM2._22 + pM1._33 * pM2._32 + pM1._34 * pM2._42;
    pOut._33 = pM1._31 * pM2._13 + pM1._32 * pM2._23 + pM1._33 * pM2._33 + pM1._34 * pM2._43;
    pOut._34 = pM1._31 * pM2._14 + pM1._32 * pM2._24 + pM1._33 * pM2._34 + pM1._34 * pM2._44;
    pOut._41 = pM1._41 * pM2._11 + pM1._42 * pM2._21 + pM1._43 * pM2._31 + pM1._44 * pM2._41;
    pOut._42 = pM1._41 * pM2._12 + pM1._42 * pM2._22 + pM1._43 * pM2._32 + pM1._44 * pM2._42;
    pOut._43 = pM1._41 * pM2._13 + pM1._42 * pM2._23 + pM1._43 * pM2._33 + pM1._44 * pM2._43;
    pOut._44 = pM1._41 * pM2._14 + pM1._42 * pM2._24 + pM1._43 * pM2._34 + pM1._44 * pM2._44;
    return pOut;
}

inline D3DMATRIX rot_to_matrix(FVector rot, FVector origin = {0, 0, 0}) {
    // UE FRotator: Pitch=rot.x (around Y), Yaw=rot.y (around Z), Roll=rot.z (around X)
    float radPitch = (float)(rot.x * FN_PI / 180.0);
    float radYaw   = (float)(rot.y * FN_PI / 180.0);
    float radRoll  = (float)(rot.z * FN_PI / 180.0);
    float SP = sinf(radPitch), CP = cosf(radPitch);
    float SY = sinf(radYaw),   CY = cosf(radYaw);
    float SR = sinf(radRoll),  CR = cosf(radRoll);

    // UE left-handed: X=forward, Y=right, Z=up
    // Forward (X) = {CP*CY, CP*SY, SP}
    // Right   (Y) = {SR*SP*CY - CR*SY, SR*SP*SY + CR*CY, -SR*CP}
    // Up      (Z) = {-(CR*SP*CY + SR*SY), CY*SR - CR*SP*SY, CR*CP}
    D3DMATRIX m;
    m.m[0][0] = CP * CY;   m.m[0][1] = CP * SY;   m.m[0][2] = SP;    m.m[0][3] = 0.f;
    m.m[1][0] = SR * SP * CY - CR * SY;
    m.m[1][1] = SR * SP * SY + CR * CY;
    m.m[1][2] = -SR * CP;
    m.m[1][3] = 0.f;
    m.m[2][0] = -(CR * SP * CY + SR * SY);
    m.m[2][1] = CY * SR - CR * SP * SY;
    m.m[2][2] = CR * CP;
    m.m[2][3] = 0.f;
    m.m[3][0] = (float)origin.x;
    m.m[3][1] = (float)origin.y;
    m.m[3][2] = (float)origin.z;
    m.m[3][3] = 1.f;
    return m;
}

struct FNRot {
    double a;
    char pad_0008[24];
    double b;
    char pad_0028[424];
    double c;
};

struct Camera {
    FVector location;
    FVector rotation;
    float fov;
};

inline bool finite_vector(const FVector& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline bool camera_valid(const Camera& cam) {
    return finite_vector(cam.location) && finite_vector(cam.rotation) &&
           std::isfinite(cam.fov) && cam.fov > 0.f && cam.fov < 180.f;
}

template <typename Read>
inline bool read_camera_pov(uintptr_t address, Camera& out, Read&& read) {
    static_assert(offsetof(Camera, rotation) == 0x18);
    static_assert(offsetof(Camera, fov) == 0x30);
    Camera next{};
    // Read the POV prefix together; failed reads must not mix new and old fields.
    if (!read(address, &next, offsetof(Camera, fov) + sizeof(next.fov)) ||
        !camera_valid(next)) return false;
    out = next;
    return true;
}

// Robust W2S built directly from the camera FRotator. No row/column ambiguity:
// UE left-handed basis with yaw around Z, pitch around Y, and roll around X.
// Screen Y uses the same focal length as X (horizontal FOV), which handles the
// aspect ratio correctly for any client rect.
inline bool w2s_camera(const FVector& world, const FVector& cam_pos, const FVector& cam_rot,
                       float fov, int screen_w, int screen_h, FVector2D& out,
                       float origin_x = 0.f, float origin_y = 0.f) {
    if (!finite_vector(world) || !camera_valid({ cam_pos, cam_rot, fov }) ||
        screen_w <= 0 || screen_h <= 0 ||
        !std::isfinite(origin_x) || !std::isfinite(origin_y)) return false;
    const double pitch = cam_rot.x * (FN_PI / 180.0);
    const double yaw = cam_rot.y * (FN_PI / 180.0);
    const double roll = cam_rot.z * (FN_PI / 180.0);
    const double cp = std::cos(pitch), sp = std::sin(pitch);
    const double cy = std::cos(yaw), sy = std::sin(yaw);
    const double cr = std::cos(roll), sr = std::sin(roll);

    const FVector forward(cp * cy, cp * sy, sp);
    const FVector right(sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp);
    const FVector up(-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp);

    const FVector delta = world - cam_pos;
    const double depth = delta.dot(forward);
    if (!std::isfinite(depth) || depth <= 1.0) return false;

    const double horizontal = delta.dot(right);
    const double vertical = delta.dot(up);
    const double tan_half = std::tan(fov * (FN_PI / 360.0));
    if (!std::isfinite(tan_half) || tan_half <= 0.0) return false;

    const double focal = (screen_w * 0.5) / (depth * tan_half);
    const FVector2D projected{
        origin_x + (screen_w * 0.5) + horizontal * focal,
        origin_y + (screen_h * 0.5) - vertical * focal
    };
    if (!std::isfinite(projected.x) || !std::isfinite(projected.y)) return false;
    out = projected;
    return true;
}

// Legacy matrix-based W2S kept for callers that already hold a view matrix.
inline bool w2s(const FVector& world, const FVector& cam_pos, const D3DMATRIX& view_matrix,
                float fov, int screen_w, int screen_h, FVector2D& out,
                float origin_x = 0.f, float origin_y = 0.f) {
    FVector axis_x{ view_matrix.m[0][0], view_matrix.m[0][1], view_matrix.m[0][2] };
    FVector axis_y{ view_matrix.m[1][0], view_matrix.m[1][1], view_matrix.m[1][2] };
    FVector axis_z{ view_matrix.m[2][0], view_matrix.m[2][1], view_matrix.m[2][2] };

    FVector delta = world - cam_pos;
    // Fortnite UE4 maps: screen_x = dot(Y), screen_y = dot(Z), depth = dot(X)
    double t_x = delta.dot(axis_y);
    double t_y = delta.dot(axis_z);
    double t_z = delta.dot(axis_x);

    // Reject points at/behind the near plane. Clamping t_z to 1 used to throw
    // every off-screen/behind player into the same top-right corner.
    if (t_z <= 1.0) return false;

    float half_fov = fov * (float)FN_PI / 360.0f;
    float tan_half = tanf(half_fov);
    if (tan_half < 0.001f) tan_half = 0.001f;

    const double scale = (screen_w * 0.5) / (t_z * tan_half);
    out.x = origin_x + (screen_w * 0.5) + t_x * scale;
    out.y = origin_y + (screen_h * 0.5) - t_y * scale;
    return true;
}

#define NOMINMAX
#include "../include/sdk/sdk.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>

static int failures = 0;
static int checks = 0;
#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        std::printf("FAIL line %d: %s\n", __LINE__, #expression); \
        ++failures; \
    } \
} while (false)

static bool close_to(double actual, double expected) {
    return std::abs(actual - expected) < 0.001;
}

int main() {
    FVector2D screen{};
    const FVector origin{ 10000.0, -20000.0, 1500.0 };
    auto project = [&](FVector relative, FVector rotation = {}, float fov = 90.f) {
        return w2s_camera(origin + relative, origin, rotation, fov, 1920, 1080, screen);
    };

    CHECK(project({ 1000.0, 0.0, 0.0 }));
    CHECK(close_to(screen.x, 960.0) && close_to(screen.y, 540.0));
    CHECK(project({ 1000.0, 100.0, 100.0 }));
    CHECK(close_to(screen.x, 1056.0) && close_to(screen.y, 444.0));
    CHECK(project({ 0.0, 1000.0, 0.0 }, { 0.0, 90.0, 0.0 }));
    CHECK(close_to(screen.x, 960.0) && close_to(screen.y, 540.0));
    CHECK(project({ 1000.0, 0.0, 1000.0 }, { 45.0, 0.0, 0.0 }));
    CHECK(close_to(screen.x, 960.0) && close_to(screen.y, 540.0));
    CHECK(project({ 1000.0, 100.0, 0.0 }, { 0.0, 0.0, 90.0 }));
    CHECK(close_to(screen.x, 960.0) && close_to(screen.y, 444.0));

    CHECK(w2s_camera({ 1000.0, 100.0, 100.0 }, {}, {}, 90.f,
                     1600, 900, screen, 120.f, 70.f));
    CHECK(close_to(screen.x, 1000.0) && close_to(screen.y, 440.0));
    CHECK(project({ 1000.0, 100.0, 0.0 }, {}, 30.f));
    CHECK(screen.x > 1056.0);

    CHECK(!project({ -1000.0, 0.0, 0.0 }));
    CHECK(!project({ 1.0, 0.0, 0.0 }));
    CHECK(!project({ 0.0, 0.0, 0.0 }));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    CHECK(!project({ nan, 0.0, 0.0 }));
    CHECK(!project({ 1000.0, inf, 0.0 }));
    CHECK(!project({ 1000.0, 0.0, 0.0 }, { nan, 0.0, 0.0 }));
    CHECK(!project({ 1000.0, 0.0, 0.0 }, {}, 0.f));
    CHECK(!project({ 1000.0, 0.0, 0.0 }, {}, 180.f));
    CHECK(!project({ 1000.0, 0.0, 0.0 }, {}, static_cast<float>(nan)));
    CHECK(!w2s_camera({ 1000.0, 0.0, 0.0 }, {}, {}, 90.f, 0, 1080, screen));
    CHECK(!w2s_camera({ 1000.0, 0.0, 0.0 }, {}, {}, 90.f, 1920, -1, screen));
    CHECK(!w2s_camera({ 1000.0, 0.0, 0.0 }, {}, {}, 90.f,
                      1920, 1080, screen, static_cast<float>(inf)));

    for (FVector rotation : { FVector{ 0.0, 0.0, 0.0 }, FVector{ 35.0, -70.0, 25.0 },
                              FVector{ -80.0, 145.0, -60.0 } }) {
        const auto matrix = rot_to_matrix(rotation);
        const FVector forward{ matrix._11, matrix._12, matrix._13 };
        const FVector right{ matrix._21, matrix._22, matrix._23 };
        const FVector up{ matrix._31, matrix._32, matrix._33 };
        const FVector point = origin + forward * 1000.0 + right * 100.0 + up * 100.0;
        FVector2D legacy{};
        CHECK(w2s_camera(point, origin, rotation, 90.f, 1920, 1080, screen));
        CHECK(w2s(point, origin, matrix, 90.f, 1920, 1080, legacy));
        CHECK(close_to(screen.x, legacy.x) && close_to(screen.y, legacy.y));
    }

    Camera pov{ origin, {}, 25.f };
    Camera camera{ {}, { 30.0, 40.0, 0.0 }, 80.f };
    auto read = [&](uintptr_t address, void* output, size_t size) {
        CHECK(address == 0x10000);
        CHECK(size == 0x34);
        std::memcpy(output, &pov, size);
        return true;
    };
    CHECK(read_camera_pov(0x10000, camera, read));
    CHECK(camera.location.z == origin.z && camera.rotation.x == 0.0 &&
          camera.rotation.y == 0.0 && camera.fov == 25.f);

    pov.location = {};
    CHECK(read_camera_pov(0x10000, camera, read));
    CHECK(camera.location.x == 0.0 && camera.location.z == 0.0);
    const Camera saved = camera;
    pov.location = { 1.0, 2.0, 3.0 };
    auto partial_read = [&](uintptr_t, void* output, size_t) {
        std::memcpy(output, &pov, sizeof(FVector));
        return false;
    };
    CHECK(!read_camera_pov(0x10000, camera, partial_read));
    CHECK(camera.location.z == saved.location.z && camera.fov == saved.fov);
    pov.fov = 0.f;
    CHECK(!read_camera_pov(0x10000, camera, read));
    CHECK(camera.location.z == saved.location.z && camera.fov == saved.fov);
    pov.fov = 90.f;
    pov.rotation.x = nan;
    CHECK(!read_camera_pov(0x10000, camera, read));
    CHECK(camera.rotation.x == saved.rotation.x && camera.fov == saved.fov);

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

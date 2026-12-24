#include "common.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>

#include "phone3d.h"

#define PI 3.14159265f

static const struct sc_size PORTRAIT = {1080, 2400};
static const struct sc_size LANDSCAPE = {2400, 1080};

static void
init_phone(struct sc_phone3d *phone, struct sc_size content_size) {
    sc_phone3d_init(phone);
    sc_phone3d_layout(phone, sc_phone3d_get_footprint(content_size),
                      content_size);
}

// a click on a visible screen point must give back this point
static void
assert_round_trip(const struct sc_phone3d *phone) {
    static const float values[] = {0.1f, 0.5f, 0.9f};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            float x;
            float y;
            sc_phone3d_project(phone, values[i], values[j], &x, &y);

            float u;
            float v;
            assert(sc_phone3d_unproject(phone, x, y, &u, &v));
            assert(fabsf(u - values[i]) < 0.001f);
            assert(fabsf(v - values[j]) < 0.001f);
            assert(sc_phone3d_hit(phone, x, y) == SC_PHONE3D_SCREEN);
        }
    }
}

static void test_front_view_is_exact(void) {
    struct sc_phone3d phone;
    init_phone(&phone, PORTRAIT);

    struct sc_size viewport = sc_phone3d_get_footprint(PORTRAIT);
    float x;
    float y;
    sc_phone3d_project(&phone, 0, 0, &x, &y);
    assert(fabsf(x - (viewport.width - PORTRAIT.width) / 2.f) < 1);
    assert(fabsf(y - (viewport.height - PORTRAIT.height) / 2.f) < 1);
}

static void test_round_trip(void) {
    struct sc_phone3d phone;
    init_phone(&phone, PORTRAIT);
    assert_round_trip(&phone);

    phone.yaw = 0.9f;
    phone.pitch = -0.5f;
    assert_round_trip(&phone);

    init_phone(&phone, LANDSCAPE);
    assert_round_trip(&phone);

    phone.yaw = -0.7f;
    phone.pitch = 0.4f;
    assert_round_trip(&phone);
}

static void test_back_view(void) {
    struct sc_phone3d phone;
    init_phone(&phone, PORTRAIT);
    phone.yaw = PI;

    struct sc_size viewport = sc_phone3d_get_footprint(PORTRAIT);
    float x = viewport.width / 2.f;
    float y = viewport.height / 2.f;

    float u;
    float v;
    assert(!sc_phone3d_unproject(&phone, x, y, &u, &v));
    assert(sc_phone3d_hit(&phone, x, y) == SC_PHONE3D_BODY);
}

static void test_hit(void) {
    struct sc_phone3d phone;
    init_phone(&phone, PORTRAIT);

    struct sc_size viewport = sc_phone3d_get_footprint(PORTRAIT);
    assert(sc_phone3d_hit(&phone, 1, 1) == SC_PHONE3D_OUTSIDE);

    // the top bezel
    assert(sc_phone3d_hit(&phone, viewport.width / 2.f,
                          (viewport.height - PORTRAIT.height) / 2.f - 10)
            == SC_PHONE3D_BODY);

    // turned to show the right side, where the buttons are
    phone.yaw = -PI / 2;
    float volume_up = 0;
    float volume_down = 0;
    float power = 0;
    for (float y = 0; y < viewport.height; y += 4) {
        enum sc_phone3d_part part =
            sc_phone3d_hit(&phone, viewport.width / 2.f, y);
        if (part == SC_PHONE3D_VOLUME_UP) {
            volume_up = y;
        } else if (part == SC_PHONE3D_VOLUME_DOWN) {
            volume_down = y;
        } else if (part == SC_PHONE3D_POWER) {
            power = y;
        }
    }
    // from top to bottom: volume up, volume down, power
    assert(volume_up && volume_up < volume_down && volume_down < power);
}

static void test_rotated_views_fit_window(void) {
    const struct sc_size contents[] = {PORTRAIT, LANDSCAPE};
    for (int c = 0; c < 2; ++c) {
        struct sc_phone3d phone;
        init_phone(&phone, contents[c]);
        struct sc_size viewport = sc_phone3d_get_footprint(contents[c]);

        for (float yaw = -PI; yaw <= PI; yaw += 0.3f) {
            for (float pitch = -PI / 2; pitch <= PI / 2; pitch += 0.3f) {
                phone.yaw = yaw;
                phone.pitch = pitch;
                for (int corner = 0; corner < 4; ++corner) {
                    float x;
                    float y;
                    sc_phone3d_project(&phone, corner & 1, corner / 2, &x, &y);
                    assert(x >= 0 && x <= viewport.width);
                    assert(y >= 0 && y <= viewport.height);
                }
            }
        }
    }
}

static void test_footprint(void) {
    struct sc_size portrait = sc_phone3d_get_footprint(PORTRAIT);
    struct sc_size landscape = sc_phone3d_get_footprint(LANDSCAPE);
    assert(portrait.width > PORTRAIT.width);
    assert(portrait.height > PORTRAIT.height);
    assert(landscape.width == portrait.height);
    assert(landscape.height == portrait.width);
}

static void test_rotation(void) {
    struct sc_phone3d phone;
    init_phone(&phone, PORTRAIT);

    sc_phone3d_rotate(&phone, 100000, 100000);
    assert(fabsf(phone.yaw) <= PI + 0.001f);
    assert(fabsf(phone.pitch - PI / 2) < 0.001f);

    phone.yaw = 0.01f;
    phone.pitch = -0.01f;
    sc_phone3d_snap(&phone);
    assert(phone.yaw == 0 && phone.pitch == 0);
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;

    test_front_view_is_exact();
    test_round_trip();
    test_back_view();
    test_hit();
    test_footprint();
    test_rotated_views_fit_window();
    test_rotation();

    return 0;
}

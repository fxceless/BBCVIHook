#include "bbcvi.hpp"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed %s at %d\n", #x, __LINE__); std::exit(1); } } while (0)
static int calls;
static int32_t mock(uint64_t id, const uint64_t *args, uint32_t count, uint32_t flags, BbcviResult *r) {
    ++calls;
    CHECK(flags == 0);
    switch (id) {
    case BBCVI_GET_CAM_COORD:
        CHECK(count == 1 && args[0] == 11 && r);
        r->words[0] = 0xC00000003F800000ULL; // 1, -2
        r->words[1] = 0x000000003F000000ULL; // 0.5, 0
        break;
    case BBCVI_SET_ENTITY_COORDS:
        CHECK(count == 8 && args[0] == 55 && args[1] == 66);
        CHECK(args[2] == 0xC00000003F800000ULL && args[3] == 0x3F000000);
        CHECK(args[4] == 0xC0000000 && args[5] == 1 && !args[6] && !args[7]);
        break;
    case BBCVI_TASK_ENTER_VEHICLE:
        CHECK(count == 8 && args[0] == 55 && args[1] == 66 && args[2] == 7 && args[3] == 8);
        CHECK(args[4] == 500 && args[5] == 0xffffffff && args[6] == 0x3f800000 && args[7] == 9);
        break;
    case BBCVI_IS_MODEL_VALID:
        CHECK(count == 1 && args[0] == 0x582C0998B0981713ULL);
        r->words[0] = 1;
        break;
    case BBCVI_GET_CONTROL_NORMAL:
        CHECK(count == 2 && args[0] == 0 && args[1] == 0x1111);
        r->words[0] = 0x3F000000;
        break;
    default: return BBCVI_UNKNOWN_NATIVE;
    }
    return BBCVI_OK;
}

int main() {
    BbcviApi api{};
    api.invoke = mock;
    const bbcvi::Natives vi{&api};
    bbcvi::Vec4 pos{};
    CHECK(!vi.get_cam_coord(11, pos));
    CHECK(pos.x == 1.f && pos.y == -2.f && pos.z == .5f && pos.w == 0.f);
    CHECK(!vi.set_entity_coords({55,66}, pos, -2.f, true, false, 0.f));
    CHECK(!vi.task_enter_vehicle({55,66}, {7,8}, 500, -1, 1.f, 9));
    bool valid = false;
    CHECK(!vi.is_model_valid(0x582C0998B0981713ULL, valid) && valid);
    float axis = 0;
    CHECK(!vi.get_control_normal(0, 0x1111, axis) && axis == .5f);
    CHECK(calls == 5);
}

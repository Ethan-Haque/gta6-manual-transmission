#pragma once

#include "core/field_spec.hpp"
#include "input/keys.hpp"
#include "trans/gearbox.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct Bindings {
    std::vector<keys::Binding> shift_up;
    std::vector<keys::Binding> shift_down;
    std::vector<keys::Binding> neutral;
    std::vector<keys::Binding> clutch;
    std::vector<keys::Binding> engine_start;
    std::vector<keys::Binding> handbrake;  // Space and A are also the game's, which gets them too
    std::array<std::vector<keys::Binding>, 7> gears; // straight into a gear: reverse, then 1 to 6
    std::vector<keys::Binding> throttle;   // read only to tell a launch from a stall
    std::vector<keys::Binding> toggle_mod;
    std::vector<keys::Binding> toggle_panel;  // opens the developer pages
    std::vector<keys::Binding> open_menu;     // any of them
    std::vector<keys::Binding> open_menu_pad; // all of them together, buttons only
    std::vector<keys::Binding> open_dev_pad;  // the same, straight to the developer pages
    std::vector<keys::Binding> game_buttons;  // while held, the other buttons are the game's
};

// How to stop the engine driving the wheels in neutral or with the clutch in.
//   Auto:     the clutch field if mapped, else the input hook, else the throttle field, else power
//   Input:    scale the throttle the game reads from the pad (GameInput hook) by engagement
//   Clutch:   write clutch engagement to drivetrain.clutch
//   Throttle: scale drivetrain.throttle by clutch engagement
//   Power:    SET_VEHICLE_POWER_INCREASE-style multiplier native, set to the engagement
//   None:     do not cut drive
enum class DriveCut { Auto, Physics, Input, Clutch, Throttle, Power, None };
const char* drive_cut_name(DriveCut mode);

// Where each drivetrain value lives. Defaults are for Scarlett 1.0.2.1; the developer pages find them
// in other builds.
struct DrivetrainLayout {
    std::optional<FieldSpec> gear = FieldSpec{false, 16, 0xE0, ValueType::U8};
    std::optional<FieldSpec> next_gear = FieldSpec{false, 16, 0xDC, ValueType::U8};
    std::optional<FieldSpec> rpm;
    std::optional<FieldSpec> clutch;
    std::optional<FieldSpec> top_gear;
    std::optional<FieldSpec> throttle;
    bool clutch_inverted = false; // true: the game stores 0 = engaged, 1 = open
    DriveCut drive_cut = DriveCut::Auto;
    // Exact copies of the gear that change in the same frame. The game's gearbox reads one of
    // them and watching alone cannot tell which, so the gear is written to all of them.
    std::vector<FieldSpec> gear_copies;
    int reverse_gear_value = 0;   // what the game stores for reverse (RAGE titles use 0)
    float rpm_scale = 1.0f;       // multiply the game's RPM value by this to get 0..1
};

// Build-specific addresses. Defaults are for the Scarlett 1.0.2.1 image that the runners map,
// from the GTA6Master trainer (MIT). A new game build needs new values here.
struct GameAddresses {
    std::uint32_t image_timestamp = 0x6AF783D4;
    std::uint32_t image_size = 0x0B06D000;
    std::uint32_t vehicle_resolver_rva = 0x00D35050;    // fallback if its byte pattern is not found
    std::uint32_t component_index_table_rva = 0x0ABBDFF0;
    std::uint32_t component_count_rva = 0x0ABBDFE4;
    std::uint32_t component_data_table_rva = 0x0ABBE000;
    std::uint32_t entity_handle_offset = 0x9C;
    std::uint32_t gameinput_getter_rva = 0x059258A0; // returns the game's IGameInput
    std::uint32_t gameinput_global_rva = 0x09AB15E8; // where it keeps it
    std::uint32_t pad_effects_slot_rva = 0x065F1CF0;    // pointer to the function that gets the controller's effects
    std::uint32_t pad_effects_handler_rva = 0x00C16250; // that function
    std::uint32_t scan_entity_bytes = 0x2000;
    std::uint32_t scan_component_bytes = 0x1000;
};

struct NativeHashes {
    std::uint64_t player_ped = 0x2DFE46C8D8A0DAA1;        // invoke<Ped>(hash, 0)
    std::uint64_t vehicle_ped_is_in = 0xE5D157829F6B52FE; // GET_VEHICLE_PED_IS_USING(ped, false): also while climbing in or out
    std::uint64_t ped_in_vehicle_seat = 0x8F49AC9944BF22DD; // GET_PED_IN_VEHICLE_SEAT(veh, seat), -1 the driver's
    std::uint64_t last_ped_in_vehicle_seat = 0x011502588BA7C4E6; // GET_LAST_PED_IN_VEHICLE_SEAT(veh, seat): who left it last
    std::uint64_t seat_ped_is_using = 0xDDD5FF1AB18934A8; // GET_SEAT_PED_IS_USING(ped) -> i32
    std::uint64_t entity_exists = 0xD1F0E9882BD42914;
    std::uint64_t entity_speed = 0x5ACC207E04945AEF;      // GET_ENTITY_SPEED(entity) m/s
    std::uint64_t set_engine_on = 0x3465D18749B305EB;     // SET_VEHICLE_ENGINE_ON(veh, on, instantly, disableAutoStart)
    std::uint64_t power_multiplier = 0xAD41E5E73182066B;  // (veh, float) engine power; GTA6Master's "power increase"
    std::uint64_t set_handbrake = 0x3B1668EF6E41AE51;     // SET_VEHICLE_HANDBRAKE(veh, bool)
    // From GTA6Master's analysis; names are "likely" or "guess" there, so the engine test checks them.
    std::uint64_t speed_vector = 0x95BE623A0D24F67E;      // GET_ENTITY_SPEED_VECTOR(entity, relative)
    std::uint64_t forward_vector = 0xA44F6468DBED263F;    // GET_ENTITY_FORWARD_VECTOR(entity)
    std::uint64_t entity_coords = 0x6C660BB25792A0F9;     // GET_ENTITY_COORDS(entity, bool): in the world, unlike the vehicle object's
    std::uint64_t set_velocity = 0x91692E90E3664484;      // SET_ENTITY_VELOCITY(entity, Vector3)
    std::uint64_t in_air = 0xB68DFF497791C813;            // IS_ENTITY_IN_AIR(entity)
    std::uint64_t set_dynamic = 0x09931CBB0403BB8C;       // SET_ENTITY_DYNAMIC(entity, bool): true wakes its physics; never false, see trans::Waker
    std::uint64_t set_burnout = 0x59D3075D3CDA5945;       // SET_VEHICLE_BURNOUT(veh, bool)
    // From the VISE project's disassembly of 1.0.2.1.
    std::uint64_t screen_faded_out = 0x20D007B80AB8D37F;  // IS_SCREEN_FADED_OUT()
    std::uint64_t player_dead = 0x98670C68D163C034;       // IS_PLAYER_DEAD(player index)
    std::uint64_t estimated_max_speed = 0x6EAD60F401AD0CBB; // GET_VEHICLE_ESTIMATED_MAX_SPEED(veh) m/s
    std::uint64_t vehicle_class = 0xB9A1D69F41F0839E;     // GET_VEHICLE_CLASS(veh) 0..29
    std::uint64_t indicator_on = 0x72108D977846C5D0;      // (veh, side) -> bool: 1 left, 0 right; from ViceHook's list
    std::uint64_t entity_model = 0x6DEF2C9A2589560C;      // GET_ENTITY_MODEL(entity) -> u64
    // Named by VISE only; their arguments were read from the game's code.
    std::uint64_t phone_active = 0x7030AF245D52AA90;      // _IS_PED_MOBILE_PHONE_ACTIVE(ped)
    std::uint64_t phone_task = 0x7D0DA88AD501AD08;        // IS_PED_RUNNING_MOBILE_PHONE_TASK(ped, int)
    std::uint64_t phone_state = 0xA0567FFC02A30D36;       // _GET_MOBILE_PHONE_STATE_FOR_PED(ped)
    std::uint64_t exiting = 0x9FEA8FB799F9C643;           // IS_PED_EXITING_TRANSPORT(ped, veh) -> bool, see trans/getting_out.hpp
    // From VISE's list, for game/control_gate.hpp.
    std::uint64_t interior = 0xA89B909E4BE89767;          // GET_INTERIOR_FROM_ENTITY(entity) -> i32, 0 outside
    std::uint64_t gameplay_cam = 0xB7CB1BED799F158E;      // IS_GAMEPLAY_CAM_RENDERING()
    std::uint64_t cinematic_cam = 0xCE552407408387F8;     // IS_CINEMATIC_CAM_RENDERING()
    std::uint64_t frame_time = 0xEB31C3C7A18DFDD6;        // GET_FRAME_TIME() -> f32, in game time
    std::uint64_t script_time_scale = 0xAC6FA54338A21472; // _GET_SCRIPT_TIME_SCALE() -> f32
    std::uint64_t control_pressed = 0x6A8DA5B50C5DE432;   // IS_CONTROL_PRESSED(0, action) -> bool, see input/corner_signals.hpp
    // For trans/theft.hpp. The first has no known name: what it reads is in docs/reverse-engineering.md.
    std::uint64_t needs_keys = 0x4ED3FB8C7EAA94AF;        // (veh) -> bool: it has to be stolen before it starts
    std::uint64_t engine_running = 0xD33613CFE552CF8A;    // GET_IS_VEHICLE_ENGINE_RUNNING(veh), from VISE's list
};

// What the controller's buttons are called on the screen. Auto: as on the one that is connected.
enum class ButtonNames { Auto, Xbox, PlayStation };
const char* button_names_name(ButtonNames names);

// Looks of the gauge. Auto: by the kind of vehicle, see hud/look.hpp. Race and Minimal are only there to be picked.
enum class GaugeLook { Auto, Modern, Sport, Muscle, Classic, Eighties, Nineties, Offroad, Truck, Bike, Race, Minimal };
constexpr int kGaugeLooks = 12;
const char* gauge_look_name(GaugeLook look);

// Where the game shows the phone and its D-pad menus on a screen wider than 16:9: in the corner, or in that of the middle 16:9.
// Auto: as the runner does it, see platform::centred_menus.
enum class GameMenus { Auto, Edge, Centred };
const char* game_menus_name(GameMenus menus);

struct HudConfig {
    bool enabled = true;
    GaugeLook look = GaugeLook::Auto;
    float x = 0.86f;   // fraction of the game window, top-left of the HUD box
    float y = 0.78f;
    float scale = 1.0f;
    GameMenus game_menus = GameMenus::Auto; // the gauge makes room for them
    bool mph = false;
    bool shift_notice = true; // lights up the gauge after a shift: how well the revs matched
    bool inputs = false;      // the pedals and shift buttons beside the gauge, for videos
    float hdr_nits = 150.0f; // brightness of white on an HDR display
};

// The settings the keyboard and the controller each have for themselves.
struct Feel {
    bool auto_clutch{}, stalling{}, clutchless_shifts{}, launch_assist{}, lever_grind{}, straight_to_first{}, ignore_extra_tap{};
    bool reverse_to_first{}, start_with_gas{};
    float clutch_button_time{}, clutch_sync_time{}, stall_lurch{}, engine_inertia{}, flywheel{}, downshift_time{};

    bool operator==(const Feel&) const = default;
};

// The Linux version is brought up in steps: 1 only looks, 2 drives with a controller, 3 draws the gauge and menu,
// 4 adds keyboard, mouse wheel and rumble.
constexpr int kPengvinStages = 4;

struct Config {
    bool enabled = true;           // manual mode, as last set in the menu
    bool menu_hint_shown = false;  // the player was told how to open the menu
    bool lesson = true;            // tips on the first drive, see menu/lesson.hpp; off once it is over
    bool check_updates = true;     // ask GitHub once per start whether there is a new version
    std::string update_told;       // the version the player was told of last
    bool developer_tools = false;  // adds the mapping and diagnostics pages to the menu
    bool use_controller = true;
    ButtonNames button_names = ButtonNames::Auto;
    bool direct_clutch = true; // [engine] the pedal is the clutch; false: the game may slip it further
    bool slip_clutch = true;   // [engine] the clutch slips until the revs meet, instead of snapping
    float clutch_bite = 0.15f; // [engine] pedal travel before the clutch grips
    float clutch_sync_time = 0.2f; // [engine] seconds to pull a 2000 rpm mismatch together
    float flywheel = 1.0f;     // [engine] how hard a downshift without a blip hits, 1: as the game
    float downshift_time = 0.15f; // [engine] seconds the clutch takes to drag the revs up 2000 rpm after a downshift
    float drift_momentum = 0.5f; // [engine] how well revs and wheelspin last off the gas in a slide, 0: as the game
    float engine_inertia = 0.3f; // [engine] kg m2; heavier: a longer lurch, harder to stall
    float stall_lurch = 2.0f;  // [engine] how far the car jumps when the clutch is dropped without gas, 1: as in reality
    bool launch_assist = true; // [engine] with gas, the clutch slips as softly as the engine needs
    float rev_rise_time = 0.5f; // [engine] neutral or clutch in: idle to limiter at full throttle, seconds
    float rev_fall_time = 0.9f; // [engine] and back to idle
    bool per_car_engine = true; // [engine] every car has its own engine, clutch and lever, see trans/character.hpp
    bool real_gears = true;     // [engine] the gears of a real manual box instead of the game's
    float coast_sound = 0.5f;  // [engine] load the engine sound hears off the throttle, 0..1
    float engine_braking = 1.0f; // [engine] how hard the engine holds the car back off the gas, 0: as the game
    bool hold_gear = true;     // [engine] leave out the game's automatic shifts
    bool rollback = true;      // [engine] no automatic parking brake: the car rolls on hills
    bool burnout = true;       // [engine] brake + throttle at a standstill reach the game together
    bool key_throttle_ramp = true; // [engine] ease a throttle key in and out
    float clutch_button_time = 0.1f; // seconds for a released key to bring the clutch fully in
    float trigger_deadzone = 0.08f;
    float rumble = 0.3f; // strength of the clutch and engine in the controller, 0: off
    float trigger_effects = 1.0f; // the same in a DualSense's gas trigger, only on PengVIn. 0: the trigger is the game's
    float trigger_tyres = 0.0f;   // how much of that tells of spinning tyres and drifts. 0: nothing
    int pengvin_stage = kPengvinStages; // [pengvin] how much of the mod works there, see kPengvinStages
    // The settings named in Feel are those of the device in use; the other device's wait here.
    bool keyboard_active = false; // not saved
    Feel other_feel;
    Bindings bindings;
    trans::GearboxConfig gearbox;
    DrivetrainLayout drivetrain;
    GameAddresses game;
    NativeHashes natives;
    HudConfig hud;
};

// Where the game reads the keyboard itself (PengVIn), keys it needs in a car are no defaults, and mt.ini gets a
// [pengvin] section. Call before anything else here.
void use_native_keyboard(bool on = true);
[[nodiscard]] bool on_pengvin() noexcept; // after use_native_keyboard()
Config default_config();
Feel feel_of(const Config& config, bool keyboard);
void set_feel(Config& config, bool keyboard, const Feel& feel);

// How much is done for the player. The car itself, its engine's weight and how it stalls, is the same in all of them.
struct FeelPreset {
    const char* name;
    float clutch_sync_time, stall_lurch, engine_inertia, flywheel, downshift_time;
    bool launch_assist, clutchless_shifts, lever_grind, straight_to_first;

    [[nodiscard]] bool matches(const Feel& feel) const;
    void apply(Feel& feel) const;
};
const std::array<FeelPreset, 2>& feel_presets(); // Easy, which are the defaults, and Hardcore
// Puts the settings of this device in use.
void use_device(Config& config, bool keyboard);
std::vector<FieldSpec> parse_field_list(std::string_view text, std::vector<std::string>* warnings = nullptr);
std::string format_field_list(const std::vector<FieldSpec>& specs);
// Missing or invalid entries keep their defaults; problems are appended to `warnings`.
Config parse_config(std::string_view text, std::vector<std::string>* warnings = nullptr);
std::string serialize_config(const Config& config);

// MGR-PC on Recomp-Framework's win32 target: the game's settings and main() (see framework/win32/runtime/rt32.h).
//
// usage: MGRPC [game folder | METAL GEAR RISING REVENGEANCE.exe] [--image orig.exe]
//   game folder: the folder with METAL GEAR RISING REVENGEANCE.exe (or the exe in it). Default:
//                MGRPC_GAME_DIR, else the first Steam library (steamapps/libraryfolders.vdf) with the game installed
//   --image:     the executable to load; by default the game folder's own exe. Its SHA-256 must be MGR_PC_EXE_SHA256
//                (the release this build was translated from); MGRPC_ANY_EXE=1 skips the check
#include "rt32.h"
#include "mtl_render.h"
#include "exe_check.h"
#include "mods.h"
#include "pc_release.h"
#include "saves.h"
#include "shader_seed.h"
#include "steam_library.h"
#include <CoreFoundation/CoreFoundation.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

void rt_init(const char *image_path);
void pace_trace_start(void);   // src/pace_trace.c, test only
void rt_run(void);
extern char rt_cmdline[1024];

static int is_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static int is_game_dir(const char *dir) {
    char exe[1200];
    snprintf(exe, sizeof exe, "%s/%s", dir, "METAL GEAR RISING REVENGEANCE.exe");
    return is_file(exe);
}

// A game folder from the command line: the folder itself, or the game's exe in it
static void take_game_dir_argument(const char *argument) {
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", argument);
    size_t length = strlen(dir);
    if (length > 4 && !strcasecmp(dir + length - 4, ".exe")) {
        char *slash = strrchr(dir, '/');
        if (slash)
            *slash = 0;
    }
    if (is_game_dir(dir))
        snprintf(rt_game_dir, sizeof rt_game_dir, "%s", dir);
}

// Builds without MGR's prebuilt shaders (make game-shaders needs Apple's Metal Toolchain, and its output comes from the
// game's files so it can't ship): the game's own shaders go to <data dir>/shaders, which the runtime converts in the
// background from the first launch and packs into Metal source batches that macOS compiles once and caches, instead of
// converting each when the game first draws with it. MGRPC_NO_SHADER_SEED=1 turns it off.
__attribute__((weak)) extern const int rt_d3d9_shader_count;
static void prepare_shaders(void) {
    char library[1200];
    int has_prebuilt = &rt_d3d9_shader_count && rt_d3d9_shader_count > 0 &&
                       mtlr_bundle_resource("shaders.metallib", library, sizeof library);
    if ((has_prebuilt && !getenv("RT_D3DM_NO_PREBUILT")) || getenv("MGRPC_NO_SHADER_SEED"))
        return;
    char game_data[1200];
    snprintf(game_data, sizeof game_data, "%s/GameData", rt_game_dir);
    if (shader_seed(game_data, rt_data_dir) < 0)
        fprintf(stderr, "MGRPC: some game shaders could not be read; they are converted when first used\n");
}

// A startup problem the player has to fix: in the log, and in an alert when started from Finder (no terminal)
static void report_startup_error(const char *message) {
    fprintf(stderr, "MGRPC: %s\n", message);
    if (isatty(STDERR_FILENO))
        return;
    CFStringRef text = CFStringCreateWithCString(NULL, message, kCFStringEncodingUTF8);
    CFUserNotificationDisplayAlert(0, kCFUserNotificationStopAlertLevel, NULL, NULL, NULL,
                                   CFSTR("Metal Gear Rising (PC) can't start"), text, NULL, NULL, NULL, NULL);
    if (text)
        CFRelease(text);
}

// 1 when the image is the supported release (or the check is turned off), else explains why on stderr
static int image_is_supported(const char *image) {
    if (getenv("MGRPC_ANY_EXE") || exe_check_matches(image, MGR_PC_EXE_SHA256))
        return 1;
    char actual[65] = "unreadable";
    exe_check_sha256(image, actual, sizeof actual);
    char message[1600];
    snprintf(message, sizeof message,
             "%s is not the release of the game this app supports (SHA-256 %s, expected %s). Update the game in Steam "
             "or verify its files.",
             image, actual, MGR_PC_EXE_SHA256);
    report_startup_error(message);
    return 0;
}

static void find_game_dir(const char *home) {
    const char *from_environment = getenv("MGRPC_GAME_DIR");
    if (!rt_game_dir[0] && from_environment)
        snprintf(rt_game_dir, sizeof rt_game_dir, "%s", from_environment);
    if (rt_game_dir[0])
        return;
    // any Steam library (an external drive too), else the default library's place for the error message
    char steam[1100];
    snprintf(steam, sizeof steam, "%s/Library/Application Support/Steam", home);
    if (!steam_library_find_game_from(steam, MGR_PC_INSTALL_FOLDER, rt_game_dir, sizeof rt_game_dir))
        snprintf(rt_game_dir, sizeof rt_game_dir, "%s/steamapps/common/%s", steam, MGR_PC_INSTALL_FOLDER);
}

int main(int argc, char **argv) {
    const char *home = getenv("HOME");
    const char *image = NULL;
    rt_verbose = getenv("RT_VERBOSE") != NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--image") && i + 1 < argc)
            image = argv[++i];
        else if (argv[i][0] != '-' && !rt_game_dir[0])
            take_game_dir_argument(argv[i]);
    }
    rt_log_to_file("MGRPC-recomp");   // started from Finder or Steam: ~/Library/Logs/MGRPC-recomp.log
    find_game_dir(home);
    if (!is_game_dir(rt_game_dir)) {
        char message[1300];
        snprintf(message, sizeof message,
                 "METAL GEAR RISING REVENGEANCE.exe was not found in %s. Install the game with Steam, or pass its "
                 "folder.",
                 rt_game_dir);
        report_startup_error(message);
        return 1;
    }

    // an --image relative to where we were started (we change to the game folder below)
    char absolute_image[1200];
    if (image && image[0] != '/') {
        char cwd[1024];
        getcwd(cwd, sizeof cwd);
        snprintf(absolute_image, sizeof absolute_image, "%s/%s", cwd, image);
        image = absolute_image;
    }

    char game_exe[1200];
    if (!image) {   // the player's own exe, read in place
        snprintf(game_exe, sizeof game_exe, "%s/%s", rt_game_dir, MGR_PC_EXE);
        image = game_exe;
    }
    if (!image_is_supported(image))
        return 1;

    snprintf(rt_data_dir, sizeof rt_data_dir, "%s/Library/Application Support/mgr-pc-recomp", home);
    mkdir(rt_data_dir, 0755);
    rt_game = (RtGame32){
        .name = "MGR-PC",
        .exe = "METAL GEAR RISING REVENGEANCE.exe",
        .win_dir = "C:\\Games\\MGRPC",
        .docs_dir = "C:\\Users\\Player\\Documents",
        .image = "orig.exe",
        .steam_app_id = 235460,
        .features = RT_F_MOUSE_GRAB | RT_F_NO_APP_NAP | RT_F_METAL_HUD | RT_F_METAL_2_FRAMES |
                    RT_F_METAL_PIPELINE_ARCHIVE | RT_F_METAL_STATE_CACHE | RT_F_COM_DSOUND_DSHOW | RT_F_GUEST_MIMALLOC |
                    RT_F_CHDIR_GAME_DIR | RT_F_THREAD_QOS | RT_F_CENTER_WINDOW | RT_F_WM_CHAR | RT_F_SYSTEM_DLL_HANDLES,
        .features2 = RT_F2_METAL_DEPTH_CLEARS | RT_F2_METAL_CONSTANT_STREAMS | RT_F2_METAL_SHORT_PIPELINE_WAIT |
                     RT_F2_WIN32_KEY_LPARAM | RT_F2_STEAM_INTERFACES | RT_F2_FULLSCREEN_ON_DISPLAY |
                     RT_F2_CURSOR_ON_ACTIVATE | RT_F2_XAUDIO2_7_COM,
    };
    snprintf(rt_cmdline, sizeof rt_cmdline, "\"%s\\%s\"", rt_game.win_dir, rt_game.exe);
    if (chdir(rt_game_dir)) {
        perror("chdir");
        return 1;
    }
    saves_prepare(rt_data_dir, rt_game_dir, rt_game.steam_app_id);
    prepare_shaders();
    mods_setup();
    pace_trace_start();
    mtlr_init();   // the Direct3D 9 device on Metal: before rt_init, which maps the guest window
    rt_init(image);
    rt_run();
    return 0;
}

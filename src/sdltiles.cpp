#if defined(TILES)

#    include "sdltiles.h" // IWYU pragma: associated

#    include "android_ui/action_bar_io.h"
#    include "android_ui/action_bar_model.h"
#    include "avatar.h"
#    include "cata_tiles.h"
#    include "cata_utility.h"
#    include "catacharset.h"
#    include "color.h"
#    include "color_loader.h"
#    include "cuboid_rectangle.h"
#    include "cursesdef.h" // IWYU pragma: associated
#    include "cursesport.h"
#    include "debug.h"
#    include "dynamic_atlas.h"
#    include "filesystem.h"
#    include "font_loader.h"
#    include "game.h"
#    include "game_ui.h"
#    include "get_version.h"
#    include "hash_utils.h"
#    include "input.h"
#    include "json.h"
#    include "make_static.h"
#    include "map/mapbuffer.h"
#    include "mission.h"
#    include "mongroup.h"
#    include "npc.h"
#    include "options.h"
#    include "output.h"
#    include "overmap/note_label_utils.h"
#    include "overmap/overmap_label.h"
#    include "overmap/overmap_label_note.h"
#    include "overmap/overmap_location.h"
#    include "overmap/overmap_special.h"
#    include "overmap/overmap_ui.h"
#    include "overmap/overmapbuffer.h"
#    include "path_info.h"
#    include "point.h"
#    include "profile.h"
#    include "regional_settings.h"
#    include "rng.h"
#    include "runtime_handlers.h"
#    include "sdl/window_texture_cache.h"
#    include "sdl_font.h"
#    include "sdl_geometry.h"
#    include "sdl_utils.h"
#    include "sdl_wrappers.h"
#    include "sdlsound.h"
#    include "string_formatter.h"
#    include "ui_manager.h"
#    include "uistate.h"
#    include "wcwidth.h"
#    include "worldfactory.h"

#    include <algorithm>
#    include <array>
#    include <cassert>
#    include <climits>
#    include <cmath>
#    include <cstdint>
#    include <cstring>
#    include <exception>
#    include <fstream>
#    include <iterator>
#    include <limits>
#    include <map>
#    include <memory>
#    include <optional>
#    include <ranges>
#    include <set>
#    include <stack>
#    include <stdexcept>
#    include <type_traits>
#    include <unordered_map>
#    include <vector>

#if defined(__linux__)
#   include <cstdlib> // getenv()/setenv()
#endif

#if defined(_WIN32)
#   if 1 // HACK: Hack to prevent reordering of #include "platform_win.h" by IWYU
#       include "platform_win.h"
#   endif
#   include <shlwapi.h>
#endif

#if defined(__ANDROID__)
#include <jni.h>

#include "action.h"
#include "inventory.h"
#include "map/map.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_part.h"
#include "vehicle/vpart_position.h"
#include "worldfactory.h"
#endif

#define dbg(x) DebugLogFL((x),DC::SDL)

//***********************************
//Globals                           *
//***********************************

std::shared_ptr<cata_tiles> tilecontext;
std::shared_ptr<cata_tiles> overmap_tilecontext;
static Uint64 lastupdate = 0;
static uint32_t interval = 25;
static bool needupdate = false;
static bool clear_display_buffer_before_redraw = false;
static const std::string empty_string;

palette_array windowsPalette;

static Font_Ptr font;
static Font_Ptr map_font;
static Font_Ptr overmap_font;

static SDL_Window_Ptr window;
static SDL_Renderer_Ptr renderer;
static SDL_PixelFormat format = SDL_PIXELFORMAT_UNKNOWN;
static SDL_Texture_Ptr display_buffer;
static GeometryRenderer_Ptr geometry;
#if defined(__ANDROID__)
static SDL_Texture_Ptr touch_joystick;
static SDL_Texture_Ptr action_bar_icons; // 5x4 atlas of 64px icons, see action_bar::icon
#endif
static int WindowWidth;        //Width of the actual window, not the curses window
static int WindowHeight;       //Height of the actual window, not the curses window
// input from various input sources. Each input source sets the type and
// the actual input value (key pressed, mouse button clicked, ...)
// This value is finally returned by input_manager::get_input_event.
static input_event last_input;

static constexpr int ERR = -1;
static int inputdelay;         //How long getch will wait for a character to be typed
static Uint64 delaydpad =
    std::numeric_limits<Uint64>::max();     // Used for entering diagonal directions with d-pad.
static Uint64 dpad_delay =
    100;   // Delay in milliseconds between registering a d-pad event and processing it.
static bool dpad_continuous = false;  // Whether we're currently moving continuously with the dpad.
static int lastdpad = ERR;      // Keeps track of the last dpad press.
static int queued_dpad = ERR;   // Queued dpad press, for individual button presses.
int fontwidth;          //the width of the font, background is always this size
int fontheight;         //the height of the font, background is always this size
static int TERMINAL_WIDTH;
static int TERMINAL_HEIGHT;
bool fullscreen;
int scaling_factor;

static SDL_Joystick *joystick; // Only one joystick for now.

using cata_cursesport::curseline;
using cata_cursesport::cursecell;
static std::vector<curseline> oversized_framebuffer;
static std::vector<curseline> terminal_framebuffer;
static std::weak_ptr<void> winBuffer; //tracking last drawn window to fix the framebuffer
static int fontScaleBuffer; //tracking zoom levels to fix framebuffer w/tiles

namespace
{
// pixels of windows marked by cache_window_pixels()
window_texture_cache window_pixels;
} // namespace

//***********************************
//Non-curses, Window functions      *
//***********************************

static bool operator==( const cata_cursesport::WINDOW *const lhs, const catacurses::window &rhs )
{
    return lhs == rhs.get();
}

static void ClearScreen()
{
    SetRenderDrawColor( renderer, 0, 0, 0, 255 );
    RenderClear( renderer );
}

static void InitSDL()
{
    SDL_InitFlags init_flags = SDL_INIT_VIDEO | SDL_INIT_AUDIO;

    throwErrorIf( !SDL_Init( init_flags ), "SDL_Init failed" );
    throwErrorIf( !TTF_Init(), "TTF_Init failed" );
    printErrorIf( !SDL_InitSubSystem( SDL_INIT_JOYSTICK ), "Initializing joystick subsystem failed" );

    // SDL uses the OS's input delay; there is no API to query or set INPUT_DELAY directly.

    atexit( TTF_Quit );
    atexit( SDL_Quit );
}

static bool SetupRenderTarget()
{
    SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_NONE );
    display_buffer.reset( SDL_CreateTexture( renderer.get(), SDL_PIXELFORMAT_ARGB8888,
                          SDL_TEXTUREACCESS_TARGET, WindowWidth / scaling_factor, WindowHeight / scaling_factor ) );
    SDL_SetTextureScaleMode( display_buffer.get(), SDL_SCALEMODE_NEAREST );
    if( printErrorIf( !display_buffer, "Failed to create window buffer" ) ) {
        return false;
    }
    if( printErrorIf( !SDL_SetRenderTarget( renderer.get(), display_buffer.get() ),
                      "SDL_SetRenderTarget failed" ) ) {
        return false;
    }
    ClearScreen();

    return true;
}

//Registers, creates, and shows the Window!!
static void WinCreate()
{
    std::string version = string_format( "Cataclysm: Bright Nights - %s", getVersionString() );

    // Common flags used for fulscreen and for windowed
    int window_flags = 0;
    WindowWidth = TERMINAL_WIDTH * fontwidth * scaling_factor;
    WindowHeight = TERMINAL_HEIGHT * fontheight * scaling_factor;
    window_flags |= SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;

#if !defined(__ANDROID__)
    const auto screen_mode = get_option<std::string>( "FULLSCREEN" );
    const auto minimize = get_option<bool>( "MINIMIZE_ON_FOCUS_LOSS" );

    SDL_SetHint( SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, minimize ? "1" : "0" );

    if( screen_mode == "fullscreen" ) {
        window_flags |= SDL_WINDOW_FULLSCREEN;
        fullscreen = true;
    } else if( screen_mode == "windowedbl" ) {
        window_flags |= SDL_WINDOW_FULLSCREEN;
        fullscreen = true;
    } else if( screen_mode == "maximized" ) {
        window_flags |= SDL_WINDOW_MAXIMIZED;
    }
#endif

    int display = std::stoi( get_option<std::string>( "DISPLAY" ) );
    {
        int display_count = 0;
        SDL_DisplayID *displays = SDL_GetDisplays( &display_count );
        if( display < 0 || display >= display_count || !displays ) {
            display = 0;
        }
        SDL_free( displays );
    }

#if defined(__ANDROID__)
    // Bugfix for red screen on Samsung S3/Mali
    // https://forums.libsdl.org/viewtopic.php?t=11445
    SDL_GL_SetAttribute( SDL_GL_RED_SIZE, 5 );
    SDL_GL_SetAttribute( SDL_GL_GREEN_SIZE, 6 );
    SDL_GL_SetAttribute( SDL_GL_BLUE_SIZE, 5 );

    // Fix Back button crash on Android 9
#if defined(SDL_HINT_ANDROID_TRAP_BACK_BUTTON )
    const bool trap_back_button = get_option<bool>( "ANDROID_TRAP_BACK_BUTTON" );
    SDL_SetHint( SDL_HINT_ANDROID_TRAP_BACK_BUTTON, trap_back_button ? "1" : "0" );
#endif

    // Prevent mouse|touch input confusion
    SDL_SetHint( SDL_HINT_MOUSE_TOUCH_EVENTS, "0" );
    SDL_SetHint( SDL_HINT_TOUCH_MOUSE_EVENTS, "0" );
#endif

    ::window.reset( SDL_CreateWindow( version.c_str(), WindowWidth, WindowHeight, window_flags ) );
    throwErrorIf( !::window, "SDL_CreateWindow failed" );
    SDL_SetWindowPosition( ::window.get(), SDL_WINDOWPOS_CENTERED_DISPLAY( display ),
                           SDL_WINDOWPOS_CENTERED_DISPLAY( display ) );
    SDL_StartTextInput( ::window.get() );

#if !defined(__ANDROID__)
    // On Android SDL seems janky in windowed mode so we're fullscreen all the time.
    // Fullscreen mode is now modified so it obeys terminal width/height, rather than
    // overwriting it with this calculation.
    if( fullscreen || ( window_flags & SDL_WINDOW_MAXIMIZED ) ) {
        SDL_GetWindowSize( ::window.get(), &WindowWidth, &WindowHeight );
        // Ignore previous values, use the whole window, but nothing more.
        TERMINAL_WIDTH = WindowWidth / fontwidth / scaling_factor;
        TERMINAL_HEIGHT = WindowHeight / fontheight / scaling_factor;
    }
#endif
    // Initialize framebuffer caches
    reinitialize_framebuffer();

    format = SDL_GetWindowPixelFormat( ::window.get() );
    throwErrorIf( format == SDL_PIXELFORMAT_UNKNOWN, "SDL_GetWindowPixelFormat failed" );

    int renderer_id = -1;
#if !defined(__ANDROID__)
    bool software_renderer = get_option<std::string>( "RENDERER" ).empty();
    std::string renderer_name;
    if( software_renderer ) {
        renderer_name = "software";
    } else {
        renderer_name = get_option<std::string>( "RENDERER" );
    }

    const int numRenderDrivers = SDL_GetNumRenderDrivers();
    for( int i = 0; i < numRenderDrivers; i++ ) {
        const char *name = SDL_GetRenderDriver( i );
        if( name && renderer_name == name ) {
            renderer_id = i;
            DebugLog( DL::Info, DC::Main ) << "Active renderer: " << i << "/" << name;
            break;
        }
    }
#else
    bool software_renderer = get_option<bool>( "SOFTWARE_RENDERING" );
#endif

    if( !software_renderer ) {
        dbg( DL::Info ) << "Attempting to initialize accelerated SDL renderer.";

        const char *renderer_driver = renderer_id >= 0 ? SDL_GetRenderDriver( renderer_id ) : nullptr;
        renderer.reset( SDL_CreateRenderer( ::window.get(), renderer_driver ) );
        if( printErrorIf( !renderer,
                          "Failed to initialize accelerated renderer, falling back to software rendering" ) ) {
            software_renderer = true;
        } else {
            dbg( DL::Info ) << "Initialized SDL with Renderer: " << SDL_GetRendererName( renderer.get() );
            if( get_option<bool>( "VSYNC" ) ) {
                SDL_SetRenderVSync( renderer.get(), 1 );
            }
            if( !SetupRenderTarget() ) {
                dbg( DL::Error ) << "Failed to initialize display buffer under accelerated rendering, "
                                 "falling back to software rendering.";
                software_renderer = true;
                display_buffer.reset();
                renderer.reset();
            }
        }
    }

    if( software_renderer ) {
        renderer.reset( SDL_CreateRenderer( ::window.get(), "software" ) );
        throwErrorIf( !renderer, "Failed to initialize software renderer" );
        throwErrorIf( !SetupRenderTarget(),
                      "Failed to initialize display buffer under software rendering, unable to continue." );
    }

    SDL_SetWindowMinimumSize( ::window.get(), fontwidth * FULL_SCREEN_WIDTH * scaling_factor,
                              fontheight * FULL_SCREEN_HEIGHT * scaling_factor );

#if defined(__ANDROID__)
    // TODO: Not too sure why this works to make fullscreen on Android behave. :/
    if( fullscreen || ( window_flags & SDL_WINDOW_MAXIMIZED ) ) {
        SDL_GetWindowSize( ::window.get(), &WindowWidth, &WindowHeight );
    }

    // Load virtual joystick texture
    touch_joystick = CreateTextureFromSurface( renderer, load_image( "android/joystick.png" ) );

    // Load the action bar icon atlas. Without it the bar still works, with text labels only.
    try {
        action_bar_icons = CreateTextureFromSurface( renderer, load_image( "android/actionbar_icons.png" ) );
        SetTextureBlendMode( action_bar_icons, SDL_BLENDMODE_BLEND );
    } catch( const std::exception &err ) {
        std::cerr << "Could not load action bar icons: " << err.what() << std::endl;
        action_bar_icons.reset();
    }
#endif

    ClearScreen();

    // Errors here are ignored, worst case: the option does not work as expected,
    // but that won't crash
    if( get_option<std::string>( "HIDE_CURSOR" ) != "show" && SDL_CursorVisible() ) {
        SDL_HideCursor();
    } else {
        SDL_ShowCursor();
    }

    // Initialize joysticks.
    int numjoy = 0;
    SDL_JoystickID *joystick_ids = SDL_GetJoysticks( &numjoy );

    if( get_option<bool>( "ENABLE_JOYSTICK" ) && numjoy >= 1 ) {
        if( numjoy > 1 ) {
            dbg( DL::Warn ) << "You have more than one gamepads/joysticks plugged in, "
                            "only the first will be used.";
        }
        joystick = SDL_OpenJoystick( joystick_ids[0] );
        printErrorIf( joystick == nullptr, "SDL_OpenJoystick failed" );
        if( joystick ) {
            SDL_SetJoystickEventsEnabled( true );
        }
    } else {
        joystick = nullptr;
    }
    SDL_free( joystick_ids );

    // Set up audio mixer.
    init_sound();

    dbg( DL::Info ) << "USE_COLOR_MODULATED_TEXTURES is set to " <<
                    get_option<bool>( "USE_COLOR_MODULATED_TEXTURES" );
    //initialize the alternate rectangle texture for replacing SDL_RenderFillRect
    if( get_option<bool>( "USE_COLOR_MODULATED_TEXTURES" ) && !software_renderer ) {
        geometry = std::make_unique<ColorModulatedGeometryRenderer>( renderer );
    } else {
        geometry = std::make_unique<DefaultGeometryRenderer>();
    }
}

static void WinDestroy()
{
#if defined(__ANDROID__)
    touch_joystick.reset();
    action_bar_icons.reset();
#endif

    shutdown_sound();
    tilecontext.reset();

    if( joystick ) {
        SDL_CloseJoystick( joystick );

        joystick = nullptr;
    }
    geometry.reset();
    format = SDL_PIXELFORMAT_UNKNOWN;
    window_pixels.clear();
    display_buffer.reset();
    renderer.reset();
    ::window.reset();
}

/// Converts a color from colorscheme to SDL_Color.
inline const SDL_Color &color_as_sdl( const unsigned char color )
{
    return windowsPalette[color];
}

#if defined(__ANDROID__)
void draw_terminal_size_preview();
void draw_quick_shortcuts();
void draw_virtual_joystick();
void draw_radial_menu();
void draw_action_bar();
float action_bar_reserved_height( bool include_shortcuts );
float android_get_display_density();

static bool quick_shortcuts_enabled = true;

// For previewing the terminal size with a transparent rectangle overlay when user is adjusting it in the settings
static int preview_terminal_width = -1;
static int preview_terminal_height = -1;
static Uint64 preview_terminal_change_time = 0;

extern "C" {

    static bool visible_display_frame_dirty = false;
    static bool has_visible_display_frame = false;
    static SDL_Rect visible_display_frame;

    JNIEXPORT void JNICALL Java_org_libsdl_app_SDLActivity_onNativeVisibleDisplayFrameChanged(
        JNIEnv *env, jclass jcls, jint left, jint top, jint right, jint bottom )
    {
        ( void )env; // unused
        ( void )jcls; // unused
        has_visible_display_frame = true;
        visible_display_frame_dirty = true;
        visible_display_frame.x = left;
        visible_display_frame.y = top;
        visible_display_frame.w = right - left;
        visible_display_frame.h = bottom - top;
    }

} // "C"

SDL_FRect get_android_render_rect( float DisplayBufferWidth, float DisplayBufferHeight )
{
    // If the display buffer aspect ratio is wider than the display,
    // draw it at the top of the screen so it doesn't get covered up
    // by the virtual keyboard. Otherwise just center it.
    SDL_FRect dstrect;
    float DisplayBufferAspect = DisplayBufferWidth / static_cast<float>( DisplayBufferHeight );
    float WindowHeightLessShortcuts = static_cast<float>( WindowHeight );
    if( !get_option<bool>( "ANDROID_ACTIONBAR_OVERLAP" ) && get_option<bool>( "ANDROID_ACTIONBAR_ENABLED" ) &&
        quick_shortcuts_enabled ) {
        // the action bar sits on top of the shortcuts, so reserve everything from the bar down
        WindowHeightLessShortcuts -= action_bar_reserved_height( true );
    } else if( !get_option<bool>( "ANDROID_SHORTCUT_OVERLAP" ) && quick_shortcuts_enabled ) {
        WindowHeightLessShortcuts -= get_option<int>( "ANDROID_SHORTCUT_HEIGHT" );
    }
    float WindowAspect = WindowWidth / static_cast<float>( WindowHeightLessShortcuts );
    if( WindowAspect < DisplayBufferAspect ) {
        dstrect.x = 0;
        dstrect.y = 0;
        dstrect.w = WindowWidth;
        dstrect.h = WindowWidth / DisplayBufferAspect;
    } else {
        dstrect.x = 0.5f * ( WindowWidth - ( WindowHeightLessShortcuts * DisplayBufferAspect ) );
        dstrect.y = 0;
        dstrect.w = WindowHeightLessShortcuts * DisplayBufferAspect;
        dstrect.h = WindowHeightLessShortcuts;
    }

    // Make sure the destination rectangle fits within the visible area
    if( get_option<bool>( "ANDROID_KEYBOARD_SCREEN_SCALE" ) && has_visible_display_frame ) {
        int vdf_right = visible_display_frame.x + visible_display_frame.w;
        int vdf_bottom = visible_display_frame.y + visible_display_frame.h;
        if( vdf_right < dstrect.x + dstrect.w ) {
            dstrect.w = vdf_right - dstrect.x;
        }
        if( vdf_bottom < dstrect.y + dstrect.h ) {
            dstrect.h = vdf_bottom - dstrect.y;
        }
    }
    return dstrect;
}

#endif

void refresh_display()
{
    needupdate = false;
    lastupdate = SDL_GetTicks();

    if( test_mode ) {
        return;
    }

    // Select default target (the window), copy rendered buffer
    // there, present it, select the buffer as target again.
    SetRenderTarget( renderer, nullptr );
    ClearScreen();
#if defined(__ANDROID__)
    SDL_FRect dstrect = get_android_render_rect( TERMINAL_WIDTH * fontwidth,
                        TERMINAL_HEIGHT * fontheight );
    RenderCopy( renderer, display_buffer, nullptr, &dstrect );
#else
    RenderCopy( renderer, display_buffer, nullptr, nullptr );
#endif
#if defined(__ANDROID__)
    draw_terminal_size_preview();
    draw_quick_shortcuts();
    draw_virtual_joystick();
    draw_action_bar();
    draw_radial_menu();
#endif
    SDL_RenderPresent( renderer.get() );
    SetRenderTarget( renderer, display_buffer );
}

// only update if the set interval has elapsed
static void try_sdl_update()
{
    Uint64 now = SDL_GetTicks();
    if( now - lastupdate >= interval ) {
        refresh_display();
    } else {
        needupdate = true;
    }
}

//for resetting the render target after updating texture caches in cata_tiles.cpp
void set_displaybuffer_rendertarget()
{
    SetRenderTarget( renderer, display_buffer );
}

static void invalidate_framebuffer( std::vector<curseline> &framebuffer, point p, int width,
                                    int height )
{
    for( int j = 0, fby = p.y; j < height; j++, fby++ ) {
        std::fill_n( framebuffer[fby].chars.begin() + p.x, width, cursecell( "" ) );
    }
}

static void invalidate_framebuffer( std::vector<curseline> &framebuffer )
{
    for( curseline &i : framebuffer ) {
        std::fill_n( i.chars.begin(), i.chars.size(), cursecell( "" ) );
    }
}

void reinitialize_framebuffer( const bool force_invalidate )
{
    static int prev_height = -1;
    static int prev_width = -1;
    //Re-initialize the framebuffer with new values.
    const auto new_height = std::max( { TERMINAL_HEIGHT, OVERMAP_WINDOW_HEIGHT, TERRAIN_WINDOW_HEIGHT } );
    const auto new_width = std::max( { TERMINAL_WIDTH, OVERMAP_WINDOW_WIDTH, TERRAIN_WINDOW_WIDTH } );
    if( new_height != prev_height || new_width != prev_width ) {
        prev_height = new_height;
        prev_width = new_width;
        oversized_framebuffer.resize( new_height );
        for( int i = 0; i < new_height; i++ ) {
            oversized_framebuffer[i].chars.assign( new_width, cursecell( "" ) );
        }
        terminal_framebuffer.resize( new_height );
        for( int i = 0; i < new_height; i++ ) {
            terminal_framebuffer[i].chars.assign( new_width, cursecell( "" ) );
        }
    } else if( force_invalidate ) {
        invalidate_framebuffer( oversized_framebuffer );
        invalidate_framebuffer( terminal_framebuffer );
    }
    if( force_invalidate ) {
        window_pixels.clear();
    }
}

static void invalidate_framebuffer_proportion( cata_cursesport::WINDOW *win )
{
    const int oversized_width = std::max( TERMX, std::max( OVERMAP_WINDOW_WIDTH,
                                          TERRAIN_WINDOW_WIDTH ) );
    const int oversized_height = std::max( TERMY, std::max( OVERMAP_WINDOW_HEIGHT,
                                           TERRAIN_WINDOW_HEIGHT ) );

    // check if the framebuffers/windows have been prepared yet
    if( oversized_height == 0 || oversized_width == 0 ) {
        return;
    }
    if( !g || win == nullptr ) {
        return;
    }
    if( win == g->w_overmap || win == g->w_terrain ) {
        return;
    }

    // track the dimensions for conversion
    const point termpixel( win->pos.x * font->width, win->pos.y * font->height );
    const int termpixel_x2 = termpixel.x + win->width * font->width - 1;
    const int termpixel_y2 = termpixel.y + win->height * font->height - 1;

    if( map_font != nullptr && map_font->width != 0 && map_font->height != 0 ) {
        const int mapfont_x = termpixel.x / map_font->width;
        const int mapfont_y = termpixel.y / map_font->height;
        const int mapfont_x2 = std::min( termpixel_x2 / map_font->width, oversized_width - 1 );
        const int mapfont_y2 = std::min( termpixel_y2 / map_font->height, oversized_height - 1 );
        const int mapfont_width = mapfont_x2 - mapfont_x + 1;
        const int mapfont_height = mapfont_y2 - mapfont_y + 1;
        invalidate_framebuffer( oversized_framebuffer, point( mapfont_x, mapfont_y ), mapfont_width,
                                mapfont_height );
    }

    if( overmap_font != nullptr && overmap_font->width != 0 && overmap_font->height != 0 ) {
        const int overmapfont_x = termpixel.x / overmap_font->width;
        const int overmapfont_y = termpixel.y / overmap_font->height;
        const int overmapfont_x2 = std::min( termpixel_x2 / overmap_font->width, oversized_width - 1 );
        const int overmapfont_y2 = std::min( termpixel_y2 / overmap_font->height,
                                             oversized_height - 1 );
        const int overmapfont_width = overmapfont_x2 - overmapfont_x + 1;
        const int overmapfont_height = overmapfont_y2 - overmapfont_y + 1;
        invalidate_framebuffer( oversized_framebuffer, point( overmapfont_x, overmapfont_y ),
                                overmapfont_width,
                                overmapfont_height );
    }
}

// clear the framebuffer when werase is called on certain windows that don't use the main terminal font
void cata_cursesport::handle_additional_window_clear( WINDOW *win )
{
    if( !g ) {
        return;
    }
    if( win == g->w_terrain || win == g->w_overmap ) {
        invalidate_framebuffer( oversized_framebuffer );
    }
}

void clear_window_area( const catacurses::window &win_ )
{
    cata_cursesport::WINDOW *const win = win_.get<cata_cursesport::WINDOW>();
    geometry->rect( renderer, point( win->pos.x * fontwidth, win->pos.y * fontheight ),
                    win->width * fontwidth, win->height * fontheight, color_as_sdl( catacurses::black ) );
}

static std::optional<std::pair<tripoint_abs_omt, std::string>> get_mission_arrow(
            const inclusive_cuboid<tripoint_abs_omt> &overmap_area, const tripoint_abs_omt &center )
{
    const auto *mission = get_avatar().get_active_mission();
    const bool custom_waypoint_valid = get_avatar().get_custom_mission_target() !=
                                       overmap::invalid_tripoint;
    if( mission == nullptr && !custom_waypoint_valid ) {
        return std::nullopt;
    }
    if( ( mission == nullptr || !mission->has_target() ) && !custom_waypoint_valid ) {
        return std::nullopt;
    }
    tripoint_abs_omt mission_target = custom_waypoint_valid
                                      ? get_avatar().get_custom_mission_target()
                                      : get_avatar().get_active_mission_target();  // Safe here because mission is non-null

    std::string mission_arrow_variant;
    if( overmap_area.contains( mission_target ) ) {
        mission_arrow_variant = "mission_cursor";
        return std::make_pair( mission_target, mission_arrow_variant );
    }

    inclusive_rectangle<point_abs_omt> area_flat( overmap_area.p_min.xy(), overmap_area.p_max.xy() );
    if( area_flat.contains( mission_target.xy() ) ) {
        int area_z = center.z();
        if( mission_target.z() > area_z ) {
            mission_arrow_variant = "mission_arrow_up";
        } else {
            mission_arrow_variant = "mission_arrow_down";
        }
        return std::make_pair( tripoint_abs_omt( mission_target.xy(), area_z ), mission_arrow_variant );
    }

    const std::vector<tripoint_abs_omt> traj = line_to( center,
            tripoint_abs_omt( mission_target.xy(), center.z() ) );

    if( traj.empty() ) {
        debugmsg( "Failed to gen overmap mission trajectory %s %s",
                  center.to_string(), mission_target.to_string() );
        return std::nullopt;
    }

    tripoint_abs_omt arr_pos = traj[0];
    for( auto it = traj.rbegin(); it != traj.rend(); it++ ) {
        if( overmap_area.contains( *it ) ) {
            arr_pos = *it;
            break;
        }
    }

    const int north_border_y = ( overmap_area.p_max.y() - overmap_area.p_min.y() ) / 3;
    const int south_border_y = north_border_y * 2;
    const int west_border_x = ( overmap_area.p_max.x() - overmap_area.p_min.x() ) / 3;
    const int east_border_x = west_border_x * 2;

    tripoint_abs_omt north_pmax( overmap_area.p_max );
    north_pmax.y() = overmap_area.p_min.y() + north_border_y;
    tripoint_abs_omt south_pmin( overmap_area.p_min );
    south_pmin.y() += south_border_y;
    tripoint_abs_omt west_pmax( overmap_area.p_max );
    west_pmax.x() = overmap_area.p_min.x() + west_border_x;
    tripoint_abs_omt east_pmin( overmap_area.p_min );
    east_pmin.x() += east_border_x;

    const inclusive_cuboid<tripoint_abs_omt> north_sector( overmap_area.p_min, north_pmax );
    const inclusive_cuboid<tripoint_abs_omt> south_sector( south_pmin, overmap_area.p_max );
    const inclusive_cuboid<tripoint_abs_omt> west_sector( overmap_area.p_min, west_pmax );
    const inclusive_cuboid<tripoint_abs_omt> east_sector( east_pmin, overmap_area.p_max );

    mission_arrow_variant = "mission_arrow_";
    if( north_sector.contains( arr_pos ) ) {
        mission_arrow_variant += 'n';
    } else if( south_sector.contains( arr_pos ) ) {
        mission_arrow_variant += 's';
    }
    if( west_sector.contains( arr_pos ) ) {
        mission_arrow_variant += 'w';
    } else if( east_sector.contains( arr_pos ) ) {
        mission_arrow_variant += 'e';
    }

    return std::make_pair( tripoint_abs_omt( arr_pos ), mission_arrow_variant );
}

std::string cata_tiles::get_omt_id_rotation_and_subtile(
    const tripoint_abs_omt &omp, int &rota, int &subtile )
{
    auto oter_at = []( const tripoint_abs_omt & p ) {
        const oter_id &cur_ter = ACTIVE_OVERMAP_BUFFER.ter( p );

        if( !uistate.overmap_show_forest_trails &&
            is_ot_match( "forest_trail", cur_ter, ot_match_type::type ) ) {
            return oter_id( "forest" );
        }

        return cur_ter;
    };

    oter_id ot_id = oter_at( omp );
    const oter_t &ot = *ot_id;
    oter_type_id ot_type_id = ot.get_type_id();
    const oter_type_t &ot_type = *ot_type_id;

    if( ot_type.has_connections() ) {
        // This would be for connected terrain

        // get terrain neighborhood
        const oter_type_id neighborhood[4] = {
            oter_at( omp + point_south )->get_type_id(),
            oter_at( omp + point_east )->get_type_id(),
            oter_at( omp + point_west )->get_type_id(),
            oter_at( omp + point_north )->get_type_id()
        };

        char val = 0;

        // populate connection information
        for( int i = 0; i < 4; ++i ) {
            if( ot_type.connects_to( neighborhood[i] ) ) {
                val += 1 << i;
            }
        }

        get_rotation_and_subtile( val, rota, subtile );
    } else {
        // 'Regular', nonlinear terrain only needs to worry about rotation, not
        // subtile
        ot.get_rotation_and_subtile( rota, subtile );
    }

    return ot_type_id.id().str();
}

static point draw_string( Font &font,
                          const SDL_Renderer_Ptr &renderer,
                          const GeometryRenderer_Ptr &geometry,
                          const std::string &str,
                          point p,
                          const unsigned char color )
{
    const char *cstr = str.c_str();
    int len = str.length();
    while( len > 0 ) {
        const uint32_t ch32 = UTF8_getch( &cstr, &len );
        const std::string ch = utf32_to_utf8( ch32 );
        font.OutputChar( renderer, geometry, ch, p, color );
        p.x += mk_wcwidth( ch32 ) * font.width;
    }
    return p;
}

void draw_sdl_text_outlined( const sdl_text_outline_options &opts )
{
    if( !font || !renderer || opts.text.empty() ) { return; }

    const auto outline_thickness = std::max( 0, opts.outline_thickness );
    for( auto y = -outline_thickness; y <= outline_thickness; ++y ) {
        for( auto x = -outline_thickness; x <= outline_thickness; ++x ) {
            if( x != 0 || y != 0 ) {
                draw_string( *font, renderer, geometry, opts.text, opts.pos_pixel + point( x, y ),
                             static_cast<unsigned char>( opts.outline_color ) );
            }
        }
    }
    draw_string( *font, renderer, geometry, opts.text, opts.pos_pixel,
                 static_cast<unsigned char>( opts.text_color ) );
}

void cata_tiles::draw_om( point dest, const tripoint_abs_omt &center_abs_omt, bool blink )
{
    if( !g ) {
        return;
    }

#if defined(__ANDROID__)
    // Attempted bugfix for Google Play crash - prevent divide-by-zero if no tile
    // width/height specified
    if( tile_width == 0 || tile_height == 0 ) {
        return;
    }
#endif

    int width = OVERMAP_WINDOW_TERM_WIDTH * font->width;
    int height = OVERMAP_WINDOW_TERM_HEIGHT * font->height;

    {
        //set clipping to prevent drawing over stuff we shouldn't
        SDL_Rect clipRect = { dest.x, dest.y, width, height };
        printErrorIf( !SDL_SetRenderClipRect( renderer.get(), &clipRect ),
                      "SDL_SetRenderClipRect failed" );

        //fill render area with black to prevent artifacts where no new pixels are drawn
        geometry->rect( renderer, point{ clipRect.x, clipRect.y }, clipRect.w, clipRect.h, SDL_Color() );
    }

    point s;
    get_window_tile_counts( width, height, s.x, s.y );

    op = point( dest.x * fontwidth, dest.y * fontheight );
    // Rounding up to include incomplete tiles at the bottom/right edges
    screentile_width = divide_round_up( width, tile_width );
    screentile_height = divide_round_up( height, tile_height );

    const int min_col = 0;
    const int max_col = s.x;
    const int min_row = 0;
    const int max_row = s.y;
    int height_3d = 0;
    avatar &you = get_avatar();
    const tripoint_abs_omt avatar_pos = you.abs_omt_pos();
    const tripoint_abs_omt corner_NW = center_abs_omt - point( max_col / 2, max_row / 2 );
    const tripoint_abs_omt corner_SE = corner_NW + point( max_col - 1, max_row - 1 );
    const inclusive_cuboid<tripoint_abs_omt> overmap_area( corner_NW, corner_SE );
    // Debug vision allows seeing everything
    const bool has_debug_vision = you.has_trait( trait_id( "DEBUG_NIGHTVISION" ) );
    // sight_points is hoisted for speed reasons.
    const int sight_points = !has_debug_vision ?
                             you.overmap_sight_range( g->light_level( you.bub_pos().z() ) ) :
                             100;
    const bool showhordes = uistate.overmap_show_hordes;
    const bool viewing_weather = ( ( uistate.overmap_debug_weather || uistate.overmap_visible_weather )
                                   && center_abs_omt.z() >= 0 );
    o = corner_NW.xy().reinterpret_as<point_bub_ms>();

    const auto global_omt_to_draw_position = []( const tripoint_abs_omt & omp ) {
        // z position is hardcoded to 0 because the things this will be used to draw should not be skipped
        return tripoint_bub_ms( omp.x(), omp.y(), 0 );
    };
    const auto has_player_label = [&]( const tripoint_abs_omt & pos ) -> bool {
        const auto player_label = overmap_label_note::extract_label( ACTIVE_OVERMAP_BUFFER.note( pos ) );
        return player_label.has_value() && !player_label->empty();
    };
    const auto has_map_label = [&]( const tripoint_abs_omt & pos ) -> bool {
        if( const auto player_label = overmap_label_note::extract_label( ACTIVE_OVERMAP_BUFFER.note( pos ) );
            player_label.has_value() && !player_label->empty() )
        {
            return true;
        }

        const auto &terrain = ACTIVE_OVERMAP_BUFFER.ter( pos );
        if( const auto static_label = overmap_labels::get_label( terrain->get_type_id() );
            static_label.has_value() && !static_label->empty() )
        {
            return true;
        }

        return false;
    };

    // Cache display_oter substitution strings for the active region.
    const regional_settings &active_region_settings = ACTIVE_OVERMAP_BUFFER.get_settings(
                center_abs_omt );
    const bool om_has_display_oter = !active_region_settings.display_oter.is_empty();
    const std::string om_default_oter_str = active_region_settings.default_oter.str();
    const std::string om_display_oter_str = om_has_display_oter
                                            ? active_region_settings.display_oter.str()
                                            : std::string{};

    for( int row = min_row; row < max_row; row++ ) {
        for( int col = min_col; col < max_col; col++ ) {
            const tripoint_abs_omt omp = corner_NW + point( col, row );

            const bool see = has_debug_vision || ACTIVE_OVERMAP_BUFFER.seen( omp );
            const bool los = see && you.overmap_los( omp, sight_points );
            // the full string from the ter_id including _north etc.
            TILE_CATEGORY category = TILE_CATEGORY::C_OVERMAP_TERRAIN;
            std::string id;
            int rotation = 0;
            int subtile = -1;

            if( viewing_weather ) {
                const tripoint_abs_omt omp_sky( omp.xy(), OVERMAP_HEIGHT );
                if( uistate.overmap_debug_weather ||
                    you.overmap_los( omp_sky, sight_points * 2 ) ) {
                    id = overmap_ui::get_weather_at_point( omp_sky.xy() ).c_str();
                    category = TILE_CATEGORY::C_OVERMAP_WEATHER;
                }
            }
            if( id.empty() ) {
                if( see ) {
                    id = get_omt_id_rotation_and_subtile( omp, rotation, subtile );
                    if( om_has_display_oter && id == om_default_oter_str ) {
                        id = om_display_oter_str;
                    }
                } else {
                    id = "unknown_terrain";
                }
            }

            if( overmap_transparency && category != TILE_CATEGORY::C_OVERMAP_WEATHER ) {
                int z_offset = 0;
                while( id == "open_air" ) {
                    z_offset++;
                    const tripoint_abs_omt lower_omp = omp + tripoint( 0, 0, -z_offset );
                    const bool lower_see = has_debug_vision || ACTIVE_OVERMAP_BUFFER.seen( lower_omp );
                    if( !lower_see ) {
                        //actually really strange situation when above overmap is explored, but below one isn't
                        //so let's account for this just in case, drawing highest seen tile
                        z_offset--;
                        break;
                    }
                    id = get_omt_id_rotation_and_subtile( lower_omp, rotation, subtile );
                }
                draw_om_tile_recursively( omp + tripoint( 0, 0, -z_offset ), id, rotation, subtile, z_offset );
            } else {
                const lit_level ll = ACTIVE_OVERMAP_BUFFER.is_explored( omp ) ? lit_level::LOW : lit_level::LIT;

                auto [bgCol, fgCol] = get_overmap_color( ACTIVE_OVERMAP_BUFFER, omp );

                // light level is now used for choosing between grayscale filter and normal lit tiles.
                const tile_search_params tile { id, category, "overmap_terrain", subtile, rotation };
                draw_from_id_string( tile, omp.reinterpret_as<tripoint_bub_ms>(), bgCol, fgCol,
                                     ll, false, 0, false,
                                     height_3d );
            }

            if( blink && uistate.overmap_highlighted_omts.contains( omp ) ) {
                if( tile_iso ) {
                    const tile_search_params tile {"highlight", C_NONE, empty_string, 0, 0};
                    draw_from_id_string( tile, omp.reinterpret_as<tripoint_bub_ms>(), std::nullopt, std::nullopt,
                                         lit_level::LIT, false, 0, false );
                } else {
                    SDL_Color c = curses_color_to_SDL( c_pink );
                    c.a = c.a >> 1;
                    auto p = player_to_screen( omp.reinterpret_as<tripoint_bub_ms>().xy() );
                    draw_color_at( c, point_bub_ms( p ), SDL_BLENDMODE_BLEND );
                }
            }

            if( see ) {
                if( blink && uistate.overmap_debug_mongroup ) {
                    const std::vector<mongroup *> mgroups = ACTIVE_OVERMAP_BUFFER.monsters_at( omp );
                    if( !mgroups.empty() ) {
                        const auto horde_it = std::ranges::find_if( mgroups, []( const mongroup * mgp ) {
                            return mgp != nullptr && mgp->horde;
                        } );
                        const mongroup *chosen = horde_it != mgroups.end() ? *horde_it : mgroups.front();
                        if( chosen != nullptr ) {
                            const tile_search_params tile { chosen->type->defaultMonster.str(), C_NONE, empty_string, 0, 0 };
                            draw_from_id_string( tile, omp.reinterpret_as<tripoint_bub_ms>(), std::nullopt, std::nullopt,
                                                 lit_level::LIT, false, 0, false );
                        }
                    }
                }
                const auto fallback_horde_id = [&]( const tripoint_abs_omt & pos ) -> std::string {
                    const auto groups = ACTIVE_OVERMAP_BUFFER.monsters_at( pos );
                    const auto horde_it = std::ranges::find_if( groups, []( const mongroup * mgp )
                    {
                        return mgp != nullptr && mgp->horde && mgp->type.is_valid();
                    } );
                    if( horde_it == groups.end() )
                    {
                        return "mon_zombie";
                    }

                    const mongroup *mgp = *horde_it;
                    const MonsterGroup &group = mgp->type.obj();
                    const auto default_id = group.defaultMonster.is_valid()
                    ? group.defaultMonster.str()
                    : std::string( "mon_zombie" );
                    if( group.monsters.empty() )
                    {
                        return default_id;
                    }

                    const auto best_entry = std::ranges::max_element( group.monsters, []( const auto & lhs,
                            const auto & rhs )
                    {
                        return lhs.frequency < rhs.frequency;
                    } );
                    if( best_entry == group.monsters.end() )
                    {
                        return default_id;
                    }
                    return best_entry->name.is_valid() ? best_entry->name.str() : default_id;
                };

                const int horde_size = ACTIVE_OVERMAP_BUFFER.get_horde_size( omp );
                if( showhordes && los && horde_size >= HORDE_VISIBILITY_SIZE ) {
                    // Prefer overmap horde sprites; fall back to a zombie monster sprite if missing.
                    const int clamped_size = std::clamp( horde_size, 1, 90 );
                    const std::string horde_id = string_format( "overmap_horde_%d", clamped_size );
                    if( find_tile_with_season( horde_id ) ) {
                        const tile_search_params tile { horde_id, C_NONE, empty_string, 0, 0 };
                        draw_from_id_string(
                            tile, omp.reinterpret_as<tripoint_bub_ms>(), std::nullopt, std::nullopt, lit_level::LIT, false, 0,
                            false );
                    } else {
                        auto fallback_id = fallback_horde_id( omp );
                        if( !find_tile_with_season( fallback_id ) ) {
                            const auto groups = ACTIVE_OVERMAP_BUFFER.monsters_at( omp );
                            const auto horde_it = std::ranges::find_if( groups, []( const mongroup * mgp ) {
                                return mgp != nullptr && mgp->horde && mgp->type.is_valid();
                            } );
                            if( horde_it != groups.end() && ( *horde_it ) != nullptr ) {
                                const MonsterGroup &group = ( *horde_it )->type.obj();
                                if( group.defaultMonster.is_valid() ) {
                                    fallback_id = group.defaultMonster.str();
                                }
                            }
                            if( !find_tile_with_season( fallback_id ) ) {
                                fallback_id = "mon_zombie";
                            }
                        }
                        const tile_search_params tile { fallback_id, C_NONE, empty_string, 0, 0 };
                        draw_from_id_string(
                            tile, omp.reinterpret_as<tripoint_bub_ms>(), std::nullopt, std::nullopt, lit_level::LIT, false, 0,
                            false );
                    }
                }
            }

            if( uistate.place_terrain || uistate.place_special ) {
                // Highlight areas that already have been generated
                // TODO: fix point types
                if( ACTIVE_MAPBUFFER.lookup_submap( project_to<coords::sm>( omp ) ) ) {
                    const tile_search_params tile {"highlight", C_NONE, empty_string, 0, 0};
                    draw_from_id_string(
                        tile, omp.reinterpret_as<tripoint_bub_ms>(), std::nullopt, std::nullopt,
                        lit_level::LIT, false, 0, false );
                }
            }

            if( blink && ACTIVE_OVERMAP_BUFFER.has_vehicle( omp ) ) {
                const std::string tile_id = find_tile_looks_like( "overmap_remembered_vehicle", C_OVERMAP_NOTE )
                                            ? "overmap_remembered_vehicle"
                                            : "note_c_cyan";
                const tile_search_params tile { tile_id, C_OVERMAP_NOTE, "overmap_note", 0, 0 };
                draw_from_id_string(
                    tile, omp.reinterpret_as<tripoint_bub_ms>(), std::nullopt, std::nullopt,
                    lit_level::LIT, false, 0, false );
            }

            if( blink && uistate.overmap_show_map_notes && ACTIVE_OVERMAP_BUFFER.has_note( omp ) &&
                !has_map_label( omp ) ) {

                nc_color ter_color = c_black;
                std::string ter_sym = " ";
                // Display notes in all situations, even when not seen
                std::tie( ter_sym, ter_color, std::ignore ) =
                    overmap_ui::get_note_display_info( ACTIVE_OVERMAP_BUFFER.note( omp ) );

                bool drew_note_sprite = false;
                const std::optional<std::string> note_sprite =
                    overmap_ui::get_note_sprite_id( ACTIVE_OVERMAP_BUFFER.note( omp ) );
                if( note_sprite ) {
                    const tile_search_params sprite_tile { *note_sprite, C_NONE, empty_string, 0, 0 };
                    drew_note_sprite = draw_from_id_string(
                                           sprite_tile, omp.reinterpret_as<tripoint_bub_ms>(), std::nullopt, std::nullopt,
                                           lit_level::LIT, false, 0, false );
                }
                if( !drew_note_sprite ) {
                    std::string note_name = "note_" + ter_sym + "_" + string_from_color( ter_color );
                    const tile_search_params tile { note_name, C_OVERMAP_NOTE, "overmap_note", 0, 0 };
                    draw_from_id_string(
                        tile, omp.reinterpret_as<tripoint_bub_ms>(), std::nullopt, std::nullopt,
                        lit_level::LIT, false, 0, false );
                }
            }
        }
    }

    if( uistate.place_terrain ) {
        const oter_str_id &terrain_id = uistate.place_terrain->id;
        const oter_t &terrain = *terrain_id;
        std::string id = terrain.get_type_id().str();
        int rotation;
        int subtile;
        terrain.get_rotation_and_subtile( rotation, subtile );
        const tile_search_params tile { id, C_NONE, empty_string, subtile, rotation };
        draw_from_id_string(
            tile, global_omt_to_draw_position( center_abs_omt ), std::nullopt, std::nullopt,
            lit_level::LOW, true, 0, false );
    }
    if( uistate.place_special ) {
        for( const overmap_special_terrain &s_ter : uistate.place_special->preview_terrains() ) {
            if( s_ter.p.z() == 0 ) {
                const point_rel_omt rp( om_direction::rotate( s_ter.p.xy(), uistate.omedit_rotation ) );
                oter_id rotated_id = s_ter.terrain->get_rotated( uistate.omedit_rotation );
                const oter_t &terrain = *rotated_id;
                std::string id = terrain.get_type_id().str();
                int rotation;
                int subtile;
                terrain.get_rotation_and_subtile( rotation, subtile );

                const tile_search_params tile { id, C_OVERMAP_TERRAIN, "overmap_terrain", 0, rotation };
                draw_from_id_string(
                    tile, global_omt_to_draw_position( center_abs_omt + rp ), std::nullopt, std::nullopt,
                    lit_level::LOW, true, 0, false );
            }
        }
    }

    auto npcs_near_player = ACTIVE_OVERMAP_BUFFER.get_npcs_near_player( sight_points );

    // draw nearby seen npcs
    for( const shared_ptr_fast<npc> &guy : npcs_near_player ) {
        const tripoint_abs_omt &guy_loc = guy->abs_omt_pos();
        if( guy_loc.z() == center_abs_omt.z() && ( has_debug_vision ||
                ACTIVE_OVERMAP_BUFFER.seen( guy_loc ) ) ) {
            draw_entity_with_overlays( *guy, global_omt_to_draw_position( guy_loc ), lit_level::LIT,
                                       height_3d );
        }
    }

    if( you.abs_omt_pos().z() == center_abs_omt.z() ) {
        draw_entity_with_overlays( you, global_omt_to_draw_position( avatar_pos ),
                                   lit_level::LIT, height_3d );
    }

    {
        const tile_search_params tile { "cursor", C_NONE, empty_string, 0, 0 };
        draw_from_id_string(
            tile, global_omt_to_draw_position( center_abs_omt ), std::nullopt, std::nullopt,
            lit_level::LIT, false, 0, false );
    }

    if( blink ) {
        // Draw path for auto-travel
        for( const tripoint_abs_omt &pos : you.omt_path ) {
            const char *id;
            if( pos.z() == center_abs_omt.z() ) {
                id = "overmap_path";
            } else if( pos.z() > center_abs_omt.z() ) {
                id = "overmap_path_above";
            } else {
                id = "overmap_path_below";
            }
            const tile_search_params tile { id, C_NONE, empty_string, 0, 0 };
            draw_from_id_string(
                tile, global_omt_to_draw_position( pos ), std::nullopt, std::nullopt,
                lit_level::LIT, false, 0, false );
        }

        // reduce the area where the map cursor is drawn so it doesn't get cut off
        inclusive_cuboid<tripoint_abs_omt> map_cursor_area = overmap_area;
        map_cursor_area.p_max.y()--;
        const std::optional<std::pair<tripoint_abs_omt, std::string>> mission_arrow =
                    get_mission_arrow( map_cursor_area, center_abs_omt );
        if( mission_arrow ) {
            const tile_search_params tile { mission_arrow->second, C_NONE, empty_string, 0, 0 };
            draw_from_id_string(
                tile, global_omt_to_draw_position( mission_arrow->first ), std::nullopt, std::nullopt,
                lit_level::LIT, false, 0, false );
        }
    }

    if( !viewing_weather && uistate.overmap_show_city_labels ) {
        const auto abs_sm_to_draw_label = [&]( const tripoint_abs_sm & city_pos, const int label_length ) {
            const auto tile_draw_pos = global_omt_to_draw_position( project_to<coords::omt>
                                       ( city_pos ) ) - o;
            point draw_point( tile_draw_pos.x() * tile_width + dest.x,
                              tile_draw_pos.y() * tile_height + dest.y );
            // center text on the tile
            draw_point += point( ( tile_width - label_length * fontwidth ) / 2,
                                 ( tile_height - fontheight ) / 2 );
            return draw_point;
        };

        // draws a black rectangle behind a label for visibility and legibility
        const auto label_bg = [&]( const tripoint_abs_sm & pos, const std::string & name ) {
            const int name_length = utf8_width( name );
            const point draw_pos = abs_sm_to_draw_label( pos, name_length );
            const SDL_Rect clipRect = { draw_pos.x, draw_pos.y, name_length * fontwidth, fontheight };

            geometry->rect( renderer, point{ clipRect.x, clipRect.y }, clipRect.w, clipRect.h, SDL_Color() );

            draw_string( *font, renderer, geometry, name, draw_pos, 11 );
        };

        const auto abs_omt_to_draw_label = [&]( const tripoint_abs_omt & omt_pos, const int label_length ) {
            const auto tile_draw_pos = global_omt_to_draw_position( omt_pos ) - o;
            auto draw_point = point( tile_draw_pos.x() * tile_width + dest.x,
                                     tile_draw_pos.y() * tile_height + dest.y );
            draw_point += point( ( tile_width - label_length * fontwidth ) / 2,
                                 ( tile_height - fontheight ) / 2 );
            return draw_point;
        };

        const auto label_bg_omt = [&]( const tripoint_abs_omt & pos, const std::string & name ) {
            const auto name_length = utf8_width( name );
            const auto draw_pos = abs_omt_to_draw_label( pos, name_length );
            const auto clip_rect = SDL_Rect{
                .x = draw_pos.x,
                .y = draw_pos.y,
                .w = name_length * fontwidth,
                .h = fontheight
            };

            geometry->rect( renderer, point{ clip_rect.x, clip_rect.y }, clip_rect.w, clip_rect.h,
                            SDL_Color() );

            draw_string( *font, renderer, geometry, name, draw_pos, 11 );
        };

        // the tiles on the overmap are overmap tiles, so we need to use
        // coordinate conversions to make sure we're in the right place.
        const int radius = coords::project_to<coords::sm>( tripoint_abs_omt( std::min( max_col, max_row ),
                           0, 0 ) ).x() / 2;

        for( const city_reference &city : ACTIVE_OVERMAP_BUFFER.get_cities_near(
                 coords::project_to<coords::sm>( center_abs_omt ), radius ) ) {
            const tripoint_abs_omt city_center = coords::project_to<coords::omt>( city.abs_sm_pos );
            if( ACTIVE_OVERMAP_BUFFER.seen( city_center ) && overmap_area.contains( city_center ) &&
                !has_player_label( city_center ) ) {
                label_bg( city.abs_sm_pos, city.city->name );
            }
        }

        for( int row = min_row; row < max_row; row++ ) {
            for( int col = min_col; col < max_col; col++ ) {
                const tripoint_abs_omt omt_pos = corner_NW + point( col, row );
                if( !ACTIVE_OVERMAP_BUFFER.seen( omt_pos ) ) {
                    continue;
                }
                auto label_text = std::optional<std::string> {};
                if( const auto player_label =
                        overmap_label_note::extract_label( ACTIVE_OVERMAP_BUFFER.note( omt_pos ) );
                    player_label.has_value() ) {
                    label_text = *player_label;
                } else {
                    const auto &terrain = ACTIVE_OVERMAP_BUFFER.ter( omt_pos );
                    if( const auto static_label = overmap_labels::get_label( terrain->get_type_id() );
                        static_label.has_value() ) {
                        label_text = _( *static_label );
                    }
                }
                if( !label_text.has_value() || label_text->empty() ) {
                    continue;
                }
                if( overmap_area.contains( omt_pos ) ) {
                    label_bg_omt( omt_pos, *label_text );
                }
            }
        }
    }

    std::vector<std::pair<nc_color, std::string>> notes_window_text;

    if( uistate.overmap_show_map_notes ) {
        const std::string &note_text = ACTIVE_OVERMAP_BUFFER.note( center_abs_omt );
        if( !note_text.empty() && !overmap_label_note::is_label_only( note_text ) ) {
            const std::tuple<char, nc_color, size_t> note_info = overmap_ui::get_note_display_info(
                        note_text );
            const size_t pos = std::get<2>( note_info );
            if( pos != std::string::npos ) {
                const auto display_note_text =
                    note_label_utils::strip_label_commands( note_text.substr( pos ) );
                if( !display_note_text.empty() ) {
                    notes_window_text.emplace_back( std::get<1>( note_info ), display_note_text );
                }
            }
            if( ACTIVE_OVERMAP_BUFFER.is_marked_dangerous( center_abs_omt ) ) {
                notes_window_text.emplace_back( c_red, _( "DANGEROUS AREA!" ) );
            }
        }
    }

    if( has_debug_vision || ACTIVE_OVERMAP_BUFFER.seen( center_abs_omt ) ) {
        for( const auto &npc : npcs_near_player ) {
            if( !npc->marked_for_death && npc->abs_omt_pos() == center_abs_omt ) {
                notes_window_text.emplace_back( npc->basic_symbol_color(), npc->name );
            }
        }
    }

    for( auto &v : ACTIVE_OVERMAP_BUFFER.get_vehicle( center_abs_omt ) ) {
        notes_window_text.emplace_back( c_white, v.name );
    }

    if( !notes_window_text.empty() ) {
        constexpr int padding = 2;

        const auto draw_note_text = [&]( point  draw_pos, const std::string & name,
        nc_color & color ) {
            char note_fg_color = color == c_yellow ? 11 :
                                 cata_cursesport::colorpairs[color.to_color_pair_index()].FG;
            return draw_string( *font, renderer, geometry, name, draw_pos, note_fg_color );
        };

        // Find screen coordinates to the right of the center tile
        auto center_sm = coords::project_to<coords::sm>( tripoint_abs_omt( center_abs_omt.x() + 1,
                         center_abs_omt.y(), center_abs_omt.z() ) );
        const auto tile_draw_pos = global_omt_to_draw_position( project_to<coords::omt>
                                   ( center_sm ) ) - o;
        point draw_point( tile_draw_pos.x() * tile_width + dest.x,
                          tile_draw_pos.y() * tile_height + dest.y );
        draw_point += point( padding, padding );

        // Draw notes header. Very simple label at the moment
        nc_color header_color = c_white;
        const std::string header_string = _( "-- Notes: --" );
        SDL_Rect header_background_rect = {
            draw_point.x - padding,
            draw_point.y - padding,
            fontwidth * utf8_width( header_string ) + padding * 2,
            fontheight + padding * 2
        };
        geometry->rect( renderer, point{ header_background_rect.x, header_background_rect.y },
                        header_background_rect.w, header_background_rect.h, SDL_Color{ 0, 0, 0, 175 } );
        draw_note_text( draw_point, header_string, header_color );
        draw_point.y += fontheight + padding * 2;

        const int starting_x = draw_point.x;

        for( auto &line : notes_window_text ) {
            const auto color_segments = split_by_color( line.second );
            std::stack<nc_color> color_stack;
            nc_color default_color = std::get<0>( line );
            color_stack.push( default_color );
            std::vector<std::tuple<nc_color, std::string>> colored_lines;

            draw_point.x = starting_x;

            int line_length = 0;
            for( auto seg : color_segments ) {
                if( seg.empty() ) {
                    continue;
                }

                if( seg[0] == '<' ) {
                    const color_tag_parse_result::tag_type type = update_color_stack(
                                color_stack, seg, report_color_error::no );
                    if( type != color_tag_parse_result::non_color_tag ) {
                        seg = rm_prefix( seg );
                    }
                }

                nc_color &color = color_stack.empty() ? default_color : color_stack.top();
                colored_lines.emplace_back( color, seg );
                line_length += utf8_width( seg );
            }

            // Draw background first for the whole line
            SDL_Rect background_rect = {
                draw_point.x - padding,
                draw_point.y - padding,
                fontwidth *line_length + padding * 2,
                fontheight + padding * 2
            };
            geometry->rect( renderer, point{ background_rect.x, background_rect.y },
                            background_rect.w, background_rect.h, SDL_Color{ 0, 0, 0, 175 } );

            // Draw colored text segments
            for( auto &colored_line : colored_lines ) {
                std::string &text = std::get<1>( colored_line );
                draw_point.x = draw_note_text( draw_point, text, std::get<0>( colored_line ) ).x;
            }

            draw_point.y += fontheight + padding;
        }
    }

    printErrorIf( !SDL_SetRenderClipRect( renderer.get(), nullptr ),
                  "SDL_SetRenderClipRect failed" );
}

static bool draw_window( Font_Ptr &font, const catacurses::window &w, point offset )
{
    if( scaling_factor > 1 ) {
        SDL_SetRenderLogicalPresentation( renderer.get(), WindowWidth / scaling_factor,
                                          WindowHeight / scaling_factor, SDL_LOGICAL_PRESENTATION_STRETCH );
    }

    cata_cursesport::WINDOW *const win = w.get<cata_cursesport::WINDOW>();
    //Keeping track of the last drawn window
    const cata_cursesport::WINDOW *winBuffer = static_cast<cata_cursesport::WINDOW *>
            ( ::winBuffer.lock().get() );
    if( !fontScaleBuffer ) {
        fontScaleBuffer = tilecontext->get_tile_width();
    }
    const int fontScale = tilecontext->get_tile_width();
    //This creates a problem when map_font is different from the regular font
    //Specifically when showing the overmap
    //And in some instances of screen change, i.e. inventory.
    bool oldWinCompatible = false;

    // clear the oversized buffer proportionally
    invalidate_framebuffer_proportion( win );

    // use the oversize buffer when dealing with windows that can have a different font than the main text font
    bool use_oversized_framebuffer = g && ( w == g->w_terrain || w == g->w_overmap );

    std::vector<curseline> &framebuffer = use_oversized_framebuffer ? oversized_framebuffer :
                                          terminal_framebuffer;

    /*
    Let's try to keep track of different windows.
    A number of windows are coexisting on the screen, so don't have to interfere.

    g->w_terrain, g->w_minimap, g->w_HP, g->w_status, g->w_status2, g->w_messages,
     g->w_location, and g->w_minimap, can be buffered if either of them was
     the previous window.

    g->w_overmap and g->w_omlegend are likewise.

    Everything else works on strict equality because there aren't yet IDs for some of them.
    */
    if( g && ( w == g->w_terrain || w == g->w_minimap ) ) {
        if( winBuffer == g->w_terrain || winBuffer == g->w_minimap ) {
            oldWinCompatible = true;
        }
    } else if( g && ( w == g->w_overmap || w == g->w_omlegend ) ) {
        if( winBuffer == g->w_overmap || winBuffer == g->w_omlegend ) {
            oldWinCompatible = true;
        }
    } else {
        if( win == winBuffer ) {
            oldWinCompatible = true;
        }
    }

    const auto paint = curses_paint{
        .renderer = renderer, .geometry = geometry, .font = *font,
        .ascii_lines = get_option<bool>( "USE_DRAW_ASCII_LINES_ROUTINE" ),
    };
    bool update = false;
    for( int j = 0; j < win->height; j++ ) {
        if( !win->line[j].touched ) {
            continue;
        }

        const int fby = win->pos.y + j;
        if( fby >= static_cast<int>( framebuffer.size() ) ) {
            // prevent indexing outside the frame buffer. This might happen for some parts of the window. FIX #28953.
            break;
        }

        update = true;
        win->line[j].touched = false;
        for( int i = 0; i < win->width; i++ ) {
            const int fbx = win->pos.x + i;
            if( fbx >= static_cast<int>( framebuffer[fby].chars.size() ) ) {
                // prevent indexing outside the frame buffer. This might happen for some parts of the window.
                break;
            }

            const cursecell &cell = win->line[j].chars[i];

            const int drawx = offset.x + i * font->width;
            const int drawy = offset.y + j * font->height;
            if( drawx + font->width > WindowWidth || drawy + font->height > WindowHeight ) {
                // Outside of the display area, would not render anyway
                continue;
            }

            // Avoid redrawing an unchanged tile by checking the framebuffer cache
            // TODO: handle caching when drawing normal windows over graphical tiles
            cursecell &oldcell = framebuffer[fby].chars[fbx];

            if( oldWinCompatible && cell == oldcell && fontScale == fontScaleBuffer ) {
                continue;
            }
            oldcell = cell;

            draw_curses_cell( paint, cell, point( drawx, drawy ) );
        }
    }
    win->draw = false; //We drew the window, mark it as so
    //Keeping track of last drawn window and tilemode zoom level
    ::winBuffer = w.weak_ptr();
    fontScaleBuffer = tilecontext->get_tile_width();

    return update;
}

static bool draw_window( Font_Ptr &font, const catacurses::window &w )
{
    cata_cursesport::WINDOW *const win = w.get<cata_cursesport::WINDOW>();
    // Use global font sizes here to make this independent of the
    // font used for this window.
    return draw_window( font, w, point( win->pos.x * ::fontwidth, win->pos.y * ::fontheight ) );
}

void cata_cursesport::curses_drawwindow( const catacurses::window &w )
{
    if( clear_display_buffer_before_redraw ) {
        clear_display_buffer_before_redraw = false;
        SetRenderTarget( renderer, display_buffer );
        ClearScreen();
    }

    if( scaling_factor > 1 ) {
        SDL_SetRenderLogicalPresentation( renderer.get(), WindowWidth / scaling_factor,
                                          WindowHeight / scaling_factor, SDL_LOGICAL_PRESENTATION_STRETCH );
    }
    WINDOW *const win = w.get<WINDOW>();
    bool update = false;
    if( g && w == g->w_terrain && use_tiles ) {
        // color blocks overlay; drawn on top of tiles and on top of overlay strings (if any).
        color_block_overlay_container color_blocks;

        // Strings with colors do be drawn with map_font on top of tiles.
        std::multimap<point, formatted_text> overlay_strings;

        // game::w_terrain can be drawn by the tilecontext.
        // skip the normal drawing code for it.
        tilecontext->draw(
            point( win->pos.x * fontwidth, win->pos.y * fontheight ),
            g->ter_view_p,
            TERRAIN_WINDOW_TERM_WIDTH * font->width,
            TERRAIN_WINDOW_TERM_HEIGHT * font->height,
            overlay_strings,
            color_blocks );

        // color blocks overlay
        if( !color_blocks.second.empty() ) {
            SDL_BlendMode blend_mode;
            GetRenderDrawBlendMode( renderer, blend_mode ); // save the current blend mode
            SetRenderDrawBlendMode( renderer, color_blocks.first ); // set the new blend mode
            for( const auto &e : color_blocks.second ) {
                geometry->rect( renderer, e.first, tilecontext->get_tile_width(),
                                tilecontext->get_tile_height(), e.second );
            }
            SetRenderDrawBlendMode( renderer, blend_mode ); // set the old blend mode
        }

        // overlay strings
        point prev_coord;
        int x_offset = 0;
        int alignment_offset = 0;
        for( const auto &iter : overlay_strings ) {
            const point coord = iter.first;
            const formatted_text ft = iter.second;
            const utf8_wrapper text( ft.text );

            // Strings at equal coords are displayed sequentially.
            if( coord != prev_coord ) {
                x_offset = 0;
            }

            // Calculate length of all strings in sequence to align them.
            if( x_offset == 0 ) {
                int full_text_length = 0;
                const auto range = overlay_strings.equal_range( coord );
                for( auto ri = range.first; ri != range.second; ++ri ) {
                    utf8_wrapper rt( ri->second.text );
                    full_text_length += rt.display_width();
                }

                alignment_offset = 0;
                if( ft.alignment == text_alignment::center ) {
                    alignment_offset = full_text_length / 2;
                } else if( ft.alignment == text_alignment::right ) {
                    alignment_offset = full_text_length - 1;
                }
            }

            int width = 0;
            for( size_t i = 0; i < text.size(); ++i ) {
                const int x0 = win->pos.x * fontwidth;
                const int y0 = win->pos.y * fontheight;
                const int x = x0 + ( x_offset - alignment_offset + width ) * map_font->width + coord.x;
                const int y = y0 + coord.y;

                // Clip to window bounds.
                if( x < x0 || x > x0 + ( TERRAIN_WINDOW_TERM_WIDTH - 1 ) * font->width
                    || y < y0 || y > y0 + ( TERRAIN_WINDOW_TERM_HEIGHT - 1 ) * font->height ) {
                    continue;
                }

                const uint32_t ch = text.at( i );
                const auto glyph = utf32_to_utf8( ch );
                const bool outlined_white = ft.color == catacurses::white ||
                                            ft.color == catacurses::white + 8;

                if( outlined_white ) {
                    static constexpr std::array<point, 4> outline_offsets = {
                        point_east,
                        point_north,
                        point_west,
                        point_south,
                    };
                    for( const point &offset : outline_offsets ) {
                        map_font->OutputChar( renderer, geometry, glyph,
                                              point( x + offset.x, y + offset.y ),
                                              catacurses::black );
                    }
                }

                map_font->OutputChar( renderer, geometry, glyph, point( x, y ), ft.color );
                width += mk_wcwidth( ch );
            }

            prev_coord = coord;
            x_offset = width;
        }

        invalidate_framebuffer( terminal_framebuffer, win->pos,
                                TERRAIN_WINDOW_TERM_WIDTH, TERRAIN_WINDOW_TERM_HEIGHT );

        update = true;
    } else if( g && w == g->w_terrain && map_font ) {
        // When the terrain updates, predraw a black space around its edge
        // to keep various former interface elements from showing through the gaps

        //calculate width differences between map_font and font
        int partial_width = std::max( TERRAIN_WINDOW_TERM_WIDTH * fontwidth - TERRAIN_WINDOW_WIDTH *
                                      map_font->width, 0 );
        int partial_height = std::max( TERRAIN_WINDOW_TERM_HEIGHT * fontheight - TERRAIN_WINDOW_HEIGHT *
                                       map_font->height, 0 );
        //Gap between terrain and lower window edge
        if( partial_height > 0 ) {
            geometry->rect( renderer, point( win->pos.x * map_font->width,
                                             ( win->pos.y + TERRAIN_WINDOW_HEIGHT ) * map_font->height ),
                            TERRAIN_WINDOW_WIDTH * map_font->width + partial_width, partial_height,
                            color_as_sdl( catacurses::black ) );
        }
        //Gap between terrain and sidebar
        if( partial_width > 0 ) {
            geometry->rect( renderer, point( ( win->pos.x + TERRAIN_WINDOW_WIDTH ) * map_font->width,
                                             win->pos.y * map_font->height ),
                            partial_width,
                            TERRAIN_WINDOW_HEIGHT * map_font->height + partial_height,
                            color_as_sdl( catacurses::black ) );
        }
        // Special font for the terrain window
        update = draw_window( map_font, w );
    } else if( g && w == g->w_overmap && use_tiles && use_tiles_overmap ) {
        overmap_tilecontext->draw_om( win->pos, overmap_ui::redraw_info.center,
                                      overmap_ui::redraw_info.blink );
        update = true;
    } else if( g && w == g->w_overmap && overmap_font ) {
        // Special font for the terrain window
        update = draw_window( overmap_font, w );
    } else if( g && w == g->w_pixel_minimap && pixel_minimap_option ) {
        // ensure the space the minimap covers is "dirtied".
        // this is necessary when it's the only part of the sidebar being drawn
        // TODO: Figure out how to properly make the minimap code do whatever it is this does
        draw_window( font, w );

        // Make sure the entire minimap window is black before drawing.
        clear_window_area( w );
        tilecontext->draw_minimap(
            point( win->pos.x * fontwidth, win->pos.y * fontheight ),
            tripoint_bub_ms( g->u.bub_pos().xy(), g->ter_view_p.z() ),
            win->width * font->width, win->height * font->height );
        update = true;

    } else if( win->cache_pixels ) {
        // present only when a line was touched, as draw_window() does
        update = std::ranges::any_of( win->line, &curseline::touched );
        invalidate_framebuffer_proportion( win );
        window_pixels.draw( {
            .renderer = renderer, .geometry = geometry, .font = *font,
            .ascii_lines = get_option<bool>( "USE_DRAW_ASCII_LINES_ROUTINE" ),
        }, *win, point( win->pos.x * fontwidth, win->pos.y * fontheight ) );
        // other windows skip cells that the framebuffer says are already on screen
        for( int j = 0; j < win->height && win->pos.y + j < static_cast<int>( terminal_framebuffer.size() );
             j++ ) {
            win->line[j].touched = false;
            auto &row = terminal_framebuffer[win->pos.y + j].chars;
            for( int i = 0; i < win->width && win->pos.x + i < static_cast<int>( row.size() ); i++ ) {
                row[win->pos.x + i] = win->line[j].chars[i];
            }
        }
        win->draw = false;
        // record the last drawn window, as draw_window() does
        ::winBuffer = w.weak_ptr();
    } else {
        // Either not using tiles (tilecontext) or not the w_terrain window.
        update = draw_window( font, w );
    }
    if( update ) {
        needupdate = true;
    }
}

auto cache_window_pixels( const catacurses::window &w ) -> void
{
    w.get<cata_cursesport::WINDOW>()->cache_pixels = true;
}

static int alt_buffer = 0;
static bool alt_down = false;

static void begin_alt_code()
{
    alt_buffer = 0;
    alt_down = true;
}

static bool add_alt_code( char c )
{
    if( alt_down ) {
        if( c >= '0' && c <= '9' ) {
            alt_buffer = alt_buffer * 10 + ( c - '0' );
        }

        // Hardcoded alt-tab check. TODO: Handle alt keys properly
        if( c == '\t' ) {
            return true;
        }
    }
    return false;
}

static int end_alt_code()
{
    alt_down = false;
    return alt_buffer;
}

static int HandleDPad()
{
    // Check if we have a gamepad d-pad event.
    if( SDL_GetJoystickHat( joystick, 0 ) != SDL_HAT_CENTERED ) {
        // When someone tries to press a diagonal, they likely will
        // press a single direction first. Wait a few milliseconds to
        // give them time to press both of the buttons for the diagonal.
        int button = SDL_GetJoystickHat( joystick, 0 );
        int lc = ERR;
        if( button == SDL_HAT_LEFT ) {
            lc = JOY_LEFT;
        } else if( button == SDL_HAT_DOWN ) {
            lc = JOY_DOWN;
        } else if( button == SDL_HAT_RIGHT ) {
            lc = JOY_RIGHT;
        } else if( button == SDL_HAT_UP ) {
            lc = JOY_UP;
        } else if( button == SDL_HAT_LEFTUP ) {
            lc = JOY_LEFTUP;
        } else if( button == SDL_HAT_LEFTDOWN ) {
            lc = JOY_LEFTDOWN;
        } else if( button == SDL_HAT_RIGHTUP ) {
            lc = JOY_RIGHTUP;
        } else if( button == SDL_HAT_RIGHTDOWN ) {
            lc = JOY_RIGHTDOWN;
        }

        if( delaydpad == std::numeric_limits<Uint64>::max() ) {
            delaydpad = SDL_GetTicks() + dpad_delay;
            queued_dpad = lc;
        }

        // Okay it seems we're ready to process.
        if( SDL_GetTicks() > delaydpad ) {

            if( lc != ERR ) {
                if( dpad_continuous && ( lc & lastdpad ) == 0 ) {
                    // Continuous movement should only work in the same or similar directions.
                    dpad_continuous = false;
                    lastdpad = lc;
                    return 0;
                }

                last_input = input_event( lc, input_event_t::gamepad );
                lastdpad = lc;
                queued_dpad = ERR;

                if( !dpad_continuous ) {
                    delaydpad = SDL_GetTicks() + 200;
                    dpad_continuous = true;
                } else {
                    delaydpad = SDL_GetTicks() + 60;
                }
                return 1;
            }
        }
    } else {
        dpad_continuous = false;
        delaydpad = std::numeric_limits<Uint64>::max();

        // If we didn't hold it down for a while, just
        // fire the last registered press.
        if( queued_dpad != ERR ) {
            last_input = input_event( queued_dpad, input_event_t::gamepad );
            queued_dpad = ERR;
            return 1;
        }
    }

    return 0;
}

static SDL_Keycode sdl_keycode_opposite_arrow( SDL_Keycode key )
{
    switch( key ) {
        case SDLK_UP:
            return SDLK_DOWN;
        case SDLK_DOWN:
            return SDLK_UP;
        case SDLK_LEFT:
            return SDLK_RIGHT;
        case SDLK_RIGHT:
            return SDLK_LEFT;
    }
    return 0;
}

static bool sdl_keycode_is_arrow( SDL_Keycode key )
{
    return static_cast<bool>( sdl_keycode_opposite_arrow( key ) );
}

static int arrow_combo_to_numpad( SDL_Keycode mod, SDL_Keycode key )
{
    if( ( mod == SDLK_UP    && key == SDLK_RIGHT ) ||
        ( mod == SDLK_RIGHT && key == SDLK_UP ) ) {
        return KEY_NUM( 9 );
    }
    if( ( mod == SDLK_UP    && key == SDLK_UP ) ) {
        return KEY_NUM( 8 );
    }
    if( ( mod == SDLK_UP    && key == SDLK_LEFT ) ||
        ( mod == SDLK_LEFT  && key == SDLK_UP ) ) {
        return KEY_NUM( 7 );
    }
    if( ( mod == SDLK_RIGHT && key == SDLK_RIGHT ) ) {
        return KEY_NUM( 6 );
    }
    if( mod == sdl_keycode_opposite_arrow( key ) ) {
        return KEY_NUM( 5 );
    }
    if( ( mod == SDLK_LEFT  && key == SDLK_LEFT ) ) {
        return KEY_NUM( 4 );
    }
    if( ( mod == SDLK_DOWN  && key == SDLK_RIGHT ) ||
        ( mod == SDLK_RIGHT && key == SDLK_DOWN ) ) {
        return KEY_NUM( 3 );
    }
    if( ( mod == SDLK_DOWN  && key == SDLK_DOWN ) ) {
        return KEY_NUM( 2 );
    }
    if( ( mod == SDLK_DOWN  && key == SDLK_LEFT ) ||
        ( mod == SDLK_LEFT  && key == SDLK_DOWN ) ) {
        return KEY_NUM( 1 );
    }
    return 0;
}

static int arrow_combo_modifier = 0;

static int handle_arrow_combo( SDL_Keycode key )
{
    if( !arrow_combo_modifier ) {
        arrow_combo_modifier = key;
        return 0;
    }
    return arrow_combo_to_numpad( arrow_combo_modifier, key );
}

static void end_arrow_combo()
{
    arrow_combo_modifier = 0;
}

/**
 * Translate SDL key codes to key identifiers used by ncurses, this
 * allows the input_manager to only consider those.
 * @return 0 if the input can not be translated (unknown key?),
 * -1 when a ALT+number sequence has been started,
 * or something that a call to ncurses getch would return.
 */
static int sdl_keysym_to_curses( const SDL_Keycode sym, const SDL_Keymod mod )
{
    if( sym >= SDLK_KP_1 && sym <= SDLK_KP_0 ) {
        return 0;
    }

    const std::string diag_mode = get_option<std::string>( "DIAG_MOVE_WITH_MODIFIERS_MODE" );

    if( diag_mode == "mode1" ) {
        if( mod & SDL_KMOD_CTRL && sdl_keycode_is_arrow( sym ) ) {
            return handle_arrow_combo( sym );
        } else {
            end_arrow_combo();
        }
    }

    if( diag_mode == "mode2" ) {
        //Shift + Cursor Arrow (diagonal clockwise)
        if( mod & SDL_KMOD_SHIFT ) {
            switch( sym ) {
                case SDLK_LEFT:
                    return inp_mngr.get_first_char_for_action( "LEFTUP" );
                case SDLK_RIGHT:
                    return inp_mngr.get_first_char_for_action( "RIGHTDOWN" );
                case SDLK_UP:
                    return inp_mngr.get_first_char_for_action( "RIGHTUP" );
                case SDLK_DOWN:
                    return inp_mngr.get_first_char_for_action( "LEFTDOWN" );
            }
        }
        //Ctrl + Cursor Arrow (diagonal counter-clockwise)
        if( mod & SDL_KMOD_CTRL ) {
            switch( sym ) {
                case SDLK_LEFT:
                    return inp_mngr.get_first_char_for_action( "LEFTDOWN" );
                case SDLK_RIGHT:
                    return inp_mngr.get_first_char_for_action( "RIGHTUP" );
                case SDLK_UP:
                    return inp_mngr.get_first_char_for_action( "LEFTUP" );
                case SDLK_DOWN:
                    return inp_mngr.get_first_char_for_action( "RIGHTDOWN" );
            }
        }
    }

    if( diag_mode == "mode3" ) {
        //Shift + Cursor Left/RightArrow
        if( mod & SDL_KMOD_SHIFT ) {
            switch( sym ) {
                case SDLK_LEFT:
                    return inp_mngr.get_first_char_for_action( "LEFTUP" );
                case SDLK_RIGHT:
                    return inp_mngr.get_first_char_for_action( "RIGHTUP" );
            }
        }
        //Ctrl + Cursor Left/Right Arrow
        if( mod & SDL_KMOD_CTRL ) {
            switch( sym ) {
                case SDLK_LEFT:
                    return inp_mngr.get_first_char_for_action( "LEFTDOWN" );
                case SDLK_RIGHT:
                    return inp_mngr.get_first_char_for_action( "RIGHTDOWN" );
            }
        }
    }

    if( mod & SDL_KMOD_CTRL && sym >= 'a' && sym <= 'z' ) {
        // ASCII ctrl codes, ^A through ^Z.
        return sym - 'a' + '\1';
    }
    switch( sym ) {
        // This is special: allow entering a Unicode character with ALT+number
        case SDLK_RALT:
        case SDLK_LALT:
            begin_alt_code();
            return -1;
        // The following are simple translations:
        case SDLK_KP_ENTER:
        case SDLK_RETURN:
        case SDLK_RETURN2:
            return '\n';
        case SDLK_BACKSPACE:
        case SDLK_KP_BACKSPACE:
            return KEY_BACKSPACE;
        case SDLK_DELETE:
            return KEY_DC;
        case SDLK_ESCAPE:
            return KEY_ESCAPE;
        case SDLK_TAB:
            if( mod & SDL_KMOD_SHIFT ) {
                return KEY_BTAB;
            }
            return '\t';
        case SDLK_LEFT:
            return KEY_LEFT;
        case SDLK_RIGHT:
            return KEY_RIGHT;
        case SDLK_UP:
            return KEY_UP;
        case SDLK_DOWN:
            return KEY_DOWN;
        case SDLK_PAGEUP:
            return KEY_PPAGE;
        case SDLK_PAGEDOWN:
            return KEY_NPAGE;
        case SDLK_HOME:
            return KEY_HOME;
        case SDLK_END:
            return KEY_END;
        case SDLK_F1:
            return KEY_F( 1 );
        case SDLK_F2:
            return KEY_F( 2 );
        case SDLK_F3:
            return KEY_F( 3 );
        case SDLK_F4:
            return KEY_F( 4 );
        case SDLK_F5:
            return KEY_F( 5 );
        case SDLK_F6:
            return KEY_F( 6 );
        case SDLK_F7:
            return KEY_F( 7 );
        case SDLK_F8:
            return KEY_F( 8 );
        case SDLK_F9:
            return KEY_F( 9 );
        case SDLK_F10:
            return KEY_F( 10 );
        case SDLK_F11:
            return KEY_F( 11 );
        case SDLK_F12:
            return KEY_F( 12 );
        case SDLK_F13:
            return KEY_F( 13 );
        case SDLK_F14:
            return KEY_F( 14 );
        case SDLK_F15:
            return KEY_F( 15 );
        // Every other key is ignored as there is no curses constant for it.
        // TODO: add more if you find more.
        default:
            return 0;
    }
}

bool handle_resize( int w, int h )
{
    if( ( w != WindowWidth ) || ( h != WindowHeight ) ) {
        WindowWidth = w;
        WindowHeight = h;
        TERMINAL_WIDTH = WindowWidth / fontwidth / scaling_factor;
        TERMINAL_HEIGHT = WindowHeight / fontheight / scaling_factor;
        reinitialize_framebuffer( true );
        catacurses::stdscr = catacurses::newwin( TERMINAL_HEIGHT, TERMINAL_WIDTH, point_zero );
        throwErrorIf( !SetupRenderTarget(), "SetupRenderTarget failed" );
        game_ui::init_ui();
        ui_manager::screen_resized();
        return true;
    }
    return false;
}

void resize_term( const int cell_w, const int cell_h )
{
    int w = cell_w * fontwidth * scaling_factor;
    int h = cell_h * fontheight * scaling_factor;
    SDL_SetWindowSize( window.get(), w, h );
    SDL_GetWindowSize( window.get(), &w, &h );
    handle_resize( w, h );
}

void toggle_fullscreen_window()
{
    static int restore_win_w = get_option<int>( "TERMINAL_X" ) * fontwidth * scaling_factor;
    static int restore_win_h = get_option<int>( "TERMINAL_Y" ) * fontheight * scaling_factor;

    if( fullscreen ) {
        if( printErrorIf( !SDL_SetWindowFullscreen( window.get(), false ),
                          "SDL_SetWindowFullscreen failed" ) ) {
            return;
        }
        SDL_RestoreWindow( window.get() );
        SDL_SetWindowSize( window.get(), restore_win_w, restore_win_h );
        SDL_SetWindowMinimumSize( window.get(), fontwidth * FULL_SCREEN_WIDTH * scaling_factor,
                                  fontheight * FULL_SCREEN_HEIGHT * scaling_factor );
    } else {
        restore_win_w = WindowWidth;
        restore_win_h = WindowHeight;
        SDL_SetWindowFullscreenMode( window.get(), nullptr );
        if( printErrorIf( !SDL_SetWindowFullscreen( window.get(), true ),
                          "SDL_SetWindowFullscreen failed" ) ) {
            return;
        }
    }
    int nw = 0;
    int nh = 0;
    SDL_GetWindowSize( window.get(), &nw, &nh );
    handle_resize( nw, nh );
    fullscreen = !fullscreen;
}

#if defined(__ANDROID__)
static float finger_down_x = -1.0f; // in pixels
static float finger_down_y = -1.0f; // in pixels
static float finger_curr_x = -1.0f; // in pixels
static float finger_curr_y = -1.0f; // in pixels
static float second_finger_down_x = -1.0f; // in pixels
static float second_finger_down_y = -1.0f; // in pixels
static float second_finger_curr_x = -1.0f; // in pixels
static float second_finger_curr_y = -1.0f; // in pixels
// when did the first finger start touching the screen? 0 if not touching, otherwise the time in milliseconds.
static Uint64 finger_down_time = 0;
// the last time we repeated input for a finger hold, 0 if not touching, otherwise the time in milliseconds.
static Uint64 finger_repeat_time = 0;
// the last time a single tap was detected. used for double-tap detection.
static Uint64 last_tap_time = 0;
// when did the hardware back button start being pressed? 0 if not touching, otherwise the time in milliseconds.
static Uint64 ac_back_down_time = 0;
// has a second finger touched the screen while the first was touching?
static bool is_two_finger_touch = false;
// did this touch start on a quick shortcut?
static bool is_quick_shortcut_touch = false;
// did this touch start on the radial menu button (or while the radial menu was open)?
static bool is_radial_touch = false;
// did this touch start on the bottom action bar (or while its MORE menu was open)?
static bool is_action_bar_touch = false;
static bool quick_shortcuts_toggle_handled = false;
// the current finger repeat delay - will be somewhere between the min/max values depending on user input
Uint64 finger_repeat_delay = 500;
// should we make sure the sdl surface is visible? set to true whenever the SDL window is shown.
static bool needs_sdl_surface_visibility_refresh = true;

// Quick shortcuts container: maps the touch input context category (std::string) to a std::list of input_events.
using quick_shortcuts_t = std::list<input_event>;
std::map<std::string, quick_shortcuts_t> quick_shortcuts_map;

// A copy of the last known input_context from the input manager. It's important this is a copy, as there are times
// the input manager has an empty input_context (eg. when player is moving over slow objects) and we don't want our
// quick shortcuts to disappear momentarily.
input_context touch_input_context;

std::string get_quick_shortcut_name( const std::string &category )
{
    if( category == "DEFAULTMODE" &&
        g->check_zone( zone_type_id( "NO_AUTO_PICKUP" ), g->u.bub_pos() ) &&
        get_option<bool>( "ANDROID_SHORTCUT_ZONE" ) ) {
        return "DEFAULTMODE____SHORTCUTS";
    }
    return category;
}

float android_get_display_density()
{
    JNIEnv *env = static_cast< JNIEnv *>( SDL_GetAndroidJNIEnv() );
    jobject activity = static_cast<jobject>( SDL_GetAndroidActivity() );
    jclass clazz( env->GetObjectClass( activity ) );
    jmethodID method_id = env->GetMethodID( clazz, "getDisplayDensity", "()F" );
    jfloat ans = env->CallFloatMethod( activity, method_id );
    env->DeleteLocalRef( activity );
    env->DeleteLocalRef( clazz );
    return ans;
}

// given the active quick shortcuts, returns the dimensions of each quick shortcut button.
void get_quick_shortcut_dimensions( quick_shortcuts_t &qsl, float &border, float &width,
                                    float &height )
{
    const float shortcut_dimensions_authored_density = 3.0f; // 480p xxhdpi
    float screen_density_scale = android_get_display_density() / shortcut_dimensions_authored_density;
    border = std::floor( screen_density_scale * get_option<int>( "ANDROID_SHORTCUT_BORDER" ) );
    width = std::floor( screen_density_scale * get_option<int>( "ANDROID_SHORTCUT_WIDTH_MAX" ) );
    float min_width = std::floor( screen_density_scale * std::min(
                                      get_option<int>( "ANDROID_SHORTCUT_WIDTH_MIN" ),
                                      get_option<int>( "ANDROID_SHORTCUT_WIDTH_MAX" ) ) );
    float usable_window_width = WindowWidth * get_option<int>( "ANDROID_SHORTCUT_SCREEN_PERCENTAGE" ) *
                                0.01f;
    if( width * qsl.size() > usable_window_width ) {
        width *= usable_window_width / ( width * qsl.size() );
        if( width < min_width ) {
            width = min_width;
        }
    }
    width = std::floor( width );
    height = std::floor( screen_density_scale * get_option<int>( "ANDROID_SHORTCUT_HEIGHT" ) );
}

// Returns the quick shortcut (if any) under the finger's current position, or finger down position if down == true
input_event *get_quick_shortcut_under_finger( bool down = false )
{

    if( !quick_shortcuts_enabled ) {
        return nullptr;
    }

    quick_shortcuts_t &qsl = quick_shortcuts_map[get_quick_shortcut_name(
                                 touch_input_context.get_category() )];

    float border, width, height;
    get_quick_shortcut_dimensions( qsl, border, width, height );

    float finger_y = down ? finger_down_y : finger_curr_y;
    if( finger_y < WindowHeight - height ) {
        return nullptr;
    }

    int i = 0;
    bool shortcut_right = get_option<std::string>( "ANDROID_SHORTCUT_POSITION" ) == "right";
    float finger_x = down ? finger_down_x : finger_curr_x;
    for( std::list<input_event>::iterator it = qsl.begin(); it != qsl.end(); ++it ) {
        if( ( i + 1 ) * width > WindowWidth * get_option<int>( "ANDROID_SHORTCUT_SCREEN_PERCENTAGE" ) *
            0.01f ) {
            continue;
        }
        i++;
        if( shortcut_right ) {
            if( finger_x > WindowWidth - ( i * width ) ) {
                return &( *it );
            }
        } else {
            if( finger_x < i * width ) {
                return &( *it );
            }
        }
    }

    return nullptr;
}

// when pre-populating a quick shortcut list with defaults, ignore these actions (since they're all handleable by native touch operations)
bool ignore_action_for_quick_shortcuts( const std::string &action )
{
    return ( action == "UP"
             || action == "DOWN"
             || action == "LEFT"
             || action == "RIGHT"
             || action == "LEFTUP"
             || action == "LEFTDOWN"
             || action == "RIGHTUP"
             || action == "RIGHTDOWN"
             || action == "QUIT"
             || action == "CONFIRM"
             || action == "MOVE_SINGLE_ITEM" // maps to ENTER
             || action == "MOVE_ARMOR" // maps to ENTER
             || action == "ANY_INPUT"
             || action ==
             "DELETE_TEMPLATE" // strictly we shouldn't have this one, but I don't like seeing the "d" on the main menu by default. :)
           );
}

// Adds a quick shortcut to a quick_shortcut list, setting shortcut_last_used_action_counter accordingly.
void add_quick_shortcut( quick_shortcuts_t &qsl, input_event &event, bool back,
                         bool reset_shortcut_last_used_action_counter )
{
    if( reset_shortcut_last_used_action_counter ) {
        event.shortcut_last_used_action_counter =
            g->get_user_action_counter();    // only used for DEFAULTMODE
    }
    if( back ) {
        qsl.push_back( event );
    } else {
        qsl.push_front( event );
    }
}

// Given a quick shortcut list and a specific key, move that key to the front or back of the list.
void reorder_quick_shortcut( quick_shortcuts_t &qsl, int key, bool back )
{
    for( const auto &event : qsl ) {
        if( event.get_first_input() == key ) {
            input_event event_copy = event;
            qsl.remove( event );
            add_quick_shortcut( qsl, event_copy, back, false );
            break;
        }
    }
}

void reorder_quick_shortcuts( quick_shortcuts_t &qsl )
{
    // Do some manual reordering to make transitions between input contexts more consistent
    // Desired order of keys: < > BACKTAB TAB PPAGE NPAGE . . . . ?
    bool shortcut_right = get_option<std::string>( "ANDROID_SHORTCUT_POSITION" ) == "right";
    if( shortcut_right ) {
        reorder_quick_shortcut( qsl, KEY_PPAGE, false ); // paging control
        reorder_quick_shortcut( qsl, KEY_NPAGE, false );
        reorder_quick_shortcut( qsl, KEY_BTAB, false ); // secondary tabs after that
        reorder_quick_shortcut( qsl, '\t', false );
        reorder_quick_shortcut( qsl, '<', false ); // tabs next
        reorder_quick_shortcut( qsl, '>', false );
        reorder_quick_shortcut( qsl, '?', false ); // help at the start
    } else {
        reorder_quick_shortcut( qsl, KEY_NPAGE, false );
        reorder_quick_shortcut( qsl, KEY_PPAGE, false ); // paging control
        reorder_quick_shortcut( qsl, '\t', false );
        reorder_quick_shortcut( qsl, KEY_BTAB, false ); // secondary tabs after that
        reorder_quick_shortcut( qsl, '>', false );
        reorder_quick_shortcut( qsl, '<', false ); // tabs next
        reorder_quick_shortcut( qsl, '?', false ); // help at the start
    }
}

int choose_best_key_for_action( const std::string &action, const std::string &category )
{
    const std::vector<input_event> &events = inp_mngr.get_input_for_action( action, category );
    int best_key = -1;
    for( const auto &events_event : events ) {
        if( events_event.type == input_event_t::keyboard && events_event.sequence.size() == 1 ) {
            bool is_ascii_char = isprint( events_event.sequence.front() ) &&
                                 events_event.sequence.front() < 0xFF;
            bool is_best_ascii_char = best_key >= 0 && isprint( best_key ) && best_key < 0xFF;
            if( best_key < 0 || ( is_ascii_char && !is_best_ascii_char ) ) {
                best_key = events_event.sequence.front();
            }
        }
    }
    return best_key;
}

bool add_key_to_quick_shortcuts( int key, const std::string &category, bool back )
{
    if( key > 0 ) {
        quick_shortcuts_t &qsl = quick_shortcuts_map[get_quick_shortcut_name( category )];
        input_event event = input_event( key, input_event_t::keyboard );
        quick_shortcuts_t::iterator it = std::find( qsl.begin(), qsl.end(), event );
        if( it != qsl.end() ) { // already exists
            ( *it ).shortcut_last_used_action_counter =
                g->get_user_action_counter(); // make sure we refresh shortcut usage
        } else {
            add_quick_shortcut( qsl, event, back,
                                true ); // doesn't exist, add it to the shortcuts and refresh shortcut usage
            return true;
        }
    }
    return false;
}
bool add_best_key_for_action_to_quick_shortcuts( std::string action_str,
        const std::string &category, bool back )
{
    int best_key = choose_best_key_for_action( action_str, category );
    return add_key_to_quick_shortcuts( best_key, category, back );
}

bool add_best_key_for_action_to_quick_shortcuts( action_id action, const std::string &category,
        bool back )
{
    return add_best_key_for_action_to_quick_shortcuts( action_ident( action ), category, back );
}

void remove_action_from_quick_shortcuts( std::string action_str, const std::string &category )
{
    quick_shortcuts_t &qsl = quick_shortcuts_map[get_quick_shortcut_name( category )];
    const std::vector<input_event> &events = inp_mngr.get_input_for_action( action_str, category );
    for( const auto &event : events ) {
        qsl.remove( event );
    }
}

void remove_action_from_quick_shortcuts( action_id action, const std::string &category )
{
    remove_action_from_quick_shortcuts( action_ident( action ), category );
}

// Returns true if an expired action was removed
bool remove_expired_actions_from_quick_shortcuts( const std::string &category )
{
    int remove_turns = get_option<int>( "ANDROID_SHORTCUT_REMOVE_TURNS" );
    if( remove_turns <= 0 ) {
        return false;
    }

    // This should only ever be used on "DEFAULTMODE" category for gameplay shortcuts
    if( category != "DEFAULTMODE" ) {
        return false;
    }

    bool ret = false;
    quick_shortcuts_t &qsl = quick_shortcuts_map[get_quick_shortcut_name( category )];
    quick_shortcuts_t::iterator it = qsl.begin();
    while( it != qsl.end() ) {
        if( g->get_user_action_counter() - ( *it ).shortcut_last_used_action_counter > remove_turns ) {
            it = qsl.erase( it );
            ret = true;
        } else {
            ++it;
        }
    }
    return ret;
}

void remove_stale_inventory_quick_shortcuts()
{
    if( get_option<bool>( "ANDROID_INVENTORY_AUTOADD" ) ) {
        quick_shortcuts_t &qsl = quick_shortcuts_map["INVENTORY"];
        quick_shortcuts_t::iterator it = qsl.begin();
        bool in_inventory;
        int key;
        bool valid;
        while( it != qsl.end() ) {
            key = ( *it ).get_first_input();
            valid = inv_chars.valid( key );
            in_inventory = false;
            if( valid ) {
                in_inventory = g->u.inv_invlet_to_position( key ) != INT_MIN;
                if( !in_inventory ) {
                    // We couldn't find this item in the inventory, let's check worn items
                    for( const auto &item : g->u.worn ) {
                        if( item->invlet == key ) {
                            in_inventory = true;
                            break;
                        }
                    }
                }
                if( !in_inventory ) {
                    // We couldn't find it in worn items either, check weapon held
                    if( g->u.primary_weapon().invlet == key ) {
                        in_inventory = true;
                    }
                }
            }
            if( valid && !in_inventory ) {
                it = qsl.erase( it );
            } else {
                ++it;
            }
        }
    }
}

// Draw preview of terminal size when adjusting values
void draw_terminal_size_preview()
{
    bool preview_terminal_dirty = preview_terminal_width != get_option<int>( "TERMINAL_X" ) * fontwidth
                                  ||
                                  preview_terminal_height != get_option<int>( "TERMINAL_Y" ) * fontheight;
    if( preview_terminal_dirty ||
        ( preview_terminal_change_time > 0 && SDL_GetTicks() - preview_terminal_change_time < 1000 ) ) {
        if( preview_terminal_dirty ) {
            preview_terminal_width = get_option<int>( "TERMINAL_X" ) * fontwidth;
            preview_terminal_height = get_option<int>( "TERMINAL_Y" ) * fontheight;
            preview_terminal_change_time = SDL_GetTicks();
        }
        SetRenderDrawColor( renderer, 255, 255, 255, 255 );
        SDL_FRect previewrect = get_android_render_rect( preview_terminal_width, preview_terminal_height );
        SDL_RenderRect( renderer.get(), &previewrect );
        SetRenderDrawColor( renderer, 0, 0, 0, 255 );
    }
}

// Draw quick shortcuts on top of the game view
void draw_quick_shortcuts()
{

    if( !quick_shortcuts_enabled ||
        SDL_TextInputActive( ::window.get() ) ||
        ( get_option<bool>( "ANDROID_HIDE_HOLDS" ) && !is_quick_shortcut_touch && !is_radial_touch &&
          !is_action_bar_touch &&
          finger_down_time > 0 &&
          SDL_GetTicks() - finger_down_time >= static_cast<Uint64>(
              get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) ) { // player is swipe + holding in a direction
        return;
    }

    bool shortcut_right = get_option<std::string>( "ANDROID_SHORTCUT_POSITION" ) == "right";
    std::string &category = touch_input_context.get_category();
    bool is_default_mode = category == "DEFAULTMODE";
    quick_shortcuts_t &qsl = quick_shortcuts_map[get_quick_shortcut_name( category )];
    if( qsl.empty() || !touch_input_context.get_registered_manual_keys().empty() ) {
        if( category == "DEFAULTMODE" ) {
            const std::string default_gameplay_shortcuts =
                get_option<std::string>( "ANDROID_SHORTCUT_DEFAULTS" );
            for( const auto &c : default_gameplay_shortcuts ) {
                add_key_to_quick_shortcuts( c, category, true );
            }
        } else {
            // This is an empty quick-shortcuts list, let's pre-populate it as best we can from the input context

            // For manual key lists, force-clear them each time since there's no point allowing custom bindings anyway
            if( !touch_input_context.get_registered_manual_keys().empty() ) {
                qsl.clear();
            }

            // First process registered actions
            std::vector<std::string> &registered_actions = touch_input_context.get_registered_actions();
            for( std::vector<std::string>::iterator it = registered_actions.begin();
                 it != registered_actions.end(); ++it ) {
                std::string &action = *it;
                if( ignore_action_for_quick_shortcuts( action ) ) {
                    continue;
                }

                add_best_key_for_action_to_quick_shortcuts( action, category, !shortcut_right );
            }

            // Then process manual keys
            std::vector<input_context::manual_key> &registered_manual_keys =
                touch_input_context.get_registered_manual_keys();
            for( const auto &manual_key : registered_manual_keys ) {
                input_event event( manual_key.key, input_event_t::keyboard );
                add_quick_shortcut( qsl, event, !shortcut_right, true );
            }
        }
    }

    // Only reorder quick shortcuts for non-gameplay lists that are likely to have navigational menu stuff
    if( !is_default_mode ) {
        reorder_quick_shortcuts( qsl );
    }

    float border, width, height;
    get_quick_shortcut_dimensions( qsl, border, width, height );
    input_event *hovered_quick_shortcut = get_quick_shortcut_under_finger();
    SDL_FRect rect;
    bool hovered, show_hint;
    int i = 0;
    for( std::list<input_event>::iterator it = qsl.begin(); it != qsl.end(); ++it ) {
        if( ( i + 1 ) * width > WindowWidth * get_option<int>( "ANDROID_SHORTCUT_SCREEN_PERCENTAGE" ) *
            0.01f ) {
            continue;
        }
        input_event &event = *it;
        std::string text = event.text;
        int key = event.get_first_input();
        float default_text_scale = std::floor( 0.75f * ( height /
                                               font->height ) ); // default for single character strings
        float text_scale = default_text_scale;
        if( text.empty() || text == " " ) {
            text = inp_mngr.get_keyname( key, event.type );
            text_scale = std::min( text_scale, 0.75f * ( width / ( font->width * utf8_width( text ) ) ) );
        }
        hovered = is_quick_shortcut_touch && hovered_quick_shortcut == &event;
        show_hint = hovered &&
                    SDL_GetTicks() - finger_down_time > static_cast<uint32_t>
                    ( get_option<int>( "ANDROID_INITIAL_DELAY" ) );
        std::string hint_text;
        if( show_hint ) {
            if( touch_input_context.get_category() == "INVENTORY" && inv_chars.valid( key ) ) {
                // Special case for inventory items - show the inventory item name as help text
                hint_text = g->u.inv_find_item( g->u.inv_invlet_to_position( key ) ).display_name();
                if( hint_text == "none" ) {
                    // We couldn't find this item in the inventory, let's check worn items
                    for( const auto &item : g->u.worn ) {
                        if( item->invlet == key ) {
                            hint_text = item->display_name();
                            break;
                        }
                    }
                }
                if( hint_text == "none" ) {
                    // We couldn't find it in worn items either, must be weapon held
                    if( g->u.primary_weapon().invlet == key ) {
                        hint_text = g->u.primary_weapon().display_name();
                    }
                }
            } else {
                // All other screens - try and show the action name, either from registered actions or manually registered keys
                hint_text = touch_input_context.get_action_name( touch_input_context.input_to_action( event ) );
                if( hint_text == "ERROR" ) {
                    hint_text = touch_input_context.get_action_name_for_manual_key( key );
                }
            }
            if( hint_text == "ERROR" || hint_text == "none" || hint_text.empty() ) {
                show_hint = false;
            }
        }
        if( shortcut_right )
            rect = { WindowWidth - ( ( i + 1 ) * width + border ), ( WindowHeight - height ), ( width - border * 2 ), ( height ) };
        else
            rect = { ( i * width + border ), ( WindowHeight - height ), ( width - border * 2 ), ( height ) };
        if( hovered ) {
            SetRenderDrawColor( renderer, 0, 0, 0, 255 );
        } else {
            SetRenderDrawColor( renderer, 0, 0, 0,
                                get_option<int>( "ANDROID_SHORTCUT_OPACITY_BG" ) * 0.01f * 255.0f );
        }
        SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_BLEND );
        RenderFillRect( renderer, &rect );
        if( hovered ) {
            // draw a second button hovering above the first one
            if( shortcut_right )
                rect = { WindowWidth - ( ( i + 1 ) * width + border ), ( WindowHeight - height * 2.2f ), ( width - border * 2 ), ( height ) };
            else
                rect = { ( i * width + border ), ( WindowHeight - height * 2.2f ), ( width - border * 2 ), ( height ) };
            SetRenderDrawColor( renderer, 0, 0, 196, 255 );
            RenderFillRect( renderer, &rect );

            if( show_hint ) {
                // draw a backdrop for the hint text
                rect = { 0, ( ( WindowHeight - height ) * 0.5f ), static_cast<float>( WindowWidth ), ( height ) };
                SetRenderDrawColor( renderer, 0, 0, 0,
                                    get_option<int>( "ANDROID_SHORTCUT_OPACITY_BG" ) * 0.01f * 255.0f );
                RenderFillRect( renderer, &rect );
            }
        }
        SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_NONE );
        SDL_SetRenderScale( renderer.get(), text_scale, text_scale );
        int text_x, text_y;
        if( shortcut_right ) {
            text_x = ( WindowWidth - ( i + 0.5f ) * width - ( font->width * utf8_width(
                           text ) ) * text_scale * 0.5f ) / text_scale;
        } else {
            text_x = ( ( i + 0.5f ) * width - ( font->width * utf8_width( text ) ) * text_scale * 0.5f ) /
                     text_scale;
        }
        // TODO use draw_string instead
        text_y = ( WindowHeight - ( height + font->height * text_scale ) * 0.5f ) / text_scale;
        font->OutputChar( renderer, geometry, text, point( text_x + 1, text_y + 1 ), 0,
                          get_option<int>( "ANDROID_SHORTCUT_OPACITY_SHADOW" ) * 0.01f );
        font->OutputChar( renderer, geometry, text, point( text_x, text_y ),
                          get_option<int>( "ANDROID_SHORTCUT_COLOR" ),
                          get_option<int>( "ANDROID_SHORTCUT_OPACITY_FG" ) * 0.01f );
        if( hovered ) {
            // draw a second button hovering above the first one
            font->OutputChar( renderer, geometry, text,
                              point( text_x, text_y - ( height * 1.2f / text_scale ) ),
                              get_option<int>( "ANDROID_SHORTCUT_COLOR" ) );
            if( show_hint ) {
                // draw hint text
                text_scale = default_text_scale;
                hint_text = text + " " + hint_text;
                hint_text = remove_color_tags( hint_text );
                const float safe_margin = 0.9f;
                int hint_length = utf8_width( hint_text );
                if( WindowWidth * safe_margin < font->width * text_scale * hint_length ) {
                    text_scale *= ( WindowWidth * safe_margin ) / ( font->width * text_scale *
                                  hint_length );    // scale to fit comfortably
                }
                SDL_SetRenderScale( renderer.get(), text_scale, text_scale );
                text_x = ( WindowWidth - ( ( font->width  * hint_length ) * text_scale ) ) * 0.5f / text_scale;
                text_y = ( WindowHeight - font->height * text_scale ) * 0.5f / text_scale;
                font->OutputChar( renderer, geometry, hint_text, point( text_x + 1, text_y + 1 ), 0,
                                  get_option<int>( "ANDROID_SHORTCUT_OPACITY_SHADOW" ) * 0.01f );
                font->OutputChar( renderer, geometry, hint_text, point( text_x, text_y ),
                                  get_option<int>( "ANDROID_SHORTCUT_COLOR" ),
                                  get_option<int>( "ANDROID_SHORTCUT_OPACITY_FG" ) * 0.01f );
            }
        }
        SDL_SetRenderScale( renderer.get(), 1.0f, 1.0f );
        i++;
        if( ( i + 1 ) * width > WindowWidth ) {
            break;
        }
    }
}

void draw_virtual_joystick()
{

    // Bail out if we don't need to draw the joystick
    if( !get_option<bool>( "ANDROID_SHOW_VIRTUAL_JOYSTICK" ) ||
        finger_down_time <= 0 ||
        SDL_GetTicks() - finger_down_time <= static_cast<uint32_t>
        ( get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ||
        is_quick_shortcut_touch ||
        is_radial_touch ||
        is_action_bar_touch ||
        is_two_finger_touch ) {
        return;
    }

    SDL_SetTextureAlphaMod( touch_joystick.get(),
                            get_option<int>( "ANDROID_VIRTUAL_JOYSTICK_OPACITY" ) * 0.01f * 255.0f );

    float longest_window_edge = std::max( WindowWidth, WindowHeight );

    SDL_FRect dstrect;

    // Draw deadzone range
    dstrect.w = dstrect.h = ( get_option<float>( "ANDROID_DEADZONE_RANGE" ) ) * longest_window_edge * 2;
    dstrect.x = finger_down_x - dstrect.w / 2;
    dstrect.y = finger_down_y - dstrect.h / 2;
    RenderCopy( renderer, touch_joystick, nullptr, &dstrect );

    // Draw repeat delay range
    dstrect.w = dstrect.h = ( get_option<float>( "ANDROID_DEADZONE_RANGE" ) +
                              get_option<float>( "ANDROID_REPEAT_DELAY_RANGE" ) ) * longest_window_edge * 2;
    dstrect.x = finger_down_x - dstrect.w / 2;
    dstrect.y = finger_down_y - dstrect.h / 2;
    RenderCopy( renderer, touch_joystick, nullptr, &dstrect );

    // Draw current touch position (50% size of repeat delay range)
    dstrect.w = dstrect.h = dstrect.w / 2;
    dstrect.x = finger_down_x + ( finger_curr_x - finger_down_x ) / 2 - dstrect.w / 2;
    dstrect.y = finger_down_y + ( finger_curr_y - finger_down_y ) / 2 - dstrect.h / 2;
    RenderCopy( renderer, touch_joystick, nullptr, &dstrect );

}

float clmp( float value, float low, float high )
{
    return ( value < low ) ? low : ( ( value > high ) ? high : value );
}
float lerp( float t, float a, float b )
{
    return ( 1.0f - t ) * a + t * b;
}

void update_finger_repeat_delay()
{
    float delta_x = finger_curr_x - finger_down_x;
    float delta_y = finger_curr_y - finger_down_y;
    float dist = std::sqrt( delta_x * delta_x + delta_y * delta_y );
    float longest_window_edge = std::max( WindowWidth, WindowHeight );
    float t = clmp( ( dist - ( get_option<float>( "ANDROID_DEADZONE_RANGE" ) * longest_window_edge ) ) /
                    std::max( 0.01f, ( get_option<float>( "ANDROID_REPEAT_DELAY_RANGE" ) ) * longest_window_edge ),
                    0.0f, 1.0f );
    finger_repeat_delay = lerp( std::pow( t, get_option<float>( "ANDROID_SENSITIVITY_POWER" ) ),
                                static_cast<Uint64>( std::max( get_option<int>( "ANDROID_REPEAT_DELAY_MIN" ),
                                        get_option<int>( "ANDROID_REPEAT_DELAY_MAX" ) ) ),
                                static_cast<Uint64>( std::min( get_option<int>( "ANDROID_REPEAT_DELAY_MIN" ),
                                        get_option<int>( "ANDROID_REPEAT_DELAY_MAX" ) ) ) );
}

// TODO: Is there a better way to detect when string entry is allowed?
// ANY_INPUT seems close but is abused by code everywhere.
// Had a look through and think I've got all the cases but can't be 100% sure.
bool is_string_input( input_context &ctx )
{
    std::string &category = ctx.get_category();
    return category == "STRING_INPUT"
           || category == "HELP_KEYBINDINGS"
           || category == "NEW_CHAR_DESCRIPTION"
           || category == "WORLDGEN_CONFIRM_DIALOG";
}

int get_key_event_from_string( const std::string &str )
{
    if( !str.empty() ) {
        return str[0];
    }
    return -1;
}
// This function is triggered on finger up events, OR by a repeating timer for touch hold events.
void handle_finger_input( Uint64 ticks )
{

    float delta_x = finger_curr_x - finger_down_x;
    float delta_y = finger_curr_y - finger_down_y;
    float dist = std::sqrt( delta_x * delta_x + delta_y * delta_y ); // in pixel space
    bool handle_diagonals = touch_input_context.is_action_registered( "LEFTUP" );
    bool is_default_mode = touch_input_context.get_category() == "DEFAULTMODE";
    if( dist > ( get_option<float>( "ANDROID_DEADZONE_RANGE" ) * std::max( WindowWidth,
                 WindowHeight ) ) ) {
        if( !handle_diagonals ) {
            if( delta_x >= 0 && delta_y >= 0 ) {
                last_input = input_event( delta_x > delta_y ? KEY_RIGHT : KEY_DOWN, input_event_t::keyboard );
            } else if( delta_x < 0 && delta_y >= 0 ) {
                last_input = input_event( -delta_x > delta_y ? KEY_LEFT : KEY_DOWN, input_event_t::keyboard );
            } else if( delta_x >= 0 && delta_y < 0 ) {
                last_input = input_event( delta_x > -delta_y ? KEY_RIGHT : KEY_UP, input_event_t::keyboard );
            } else if( delta_x < 0 && delta_y < 0 ) {
                last_input = input_event( -delta_x > -delta_y ? KEY_LEFT : KEY_UP, input_event_t::keyboard );
            }
        } else {
            if( delta_x > 0 ) {
                if( std::abs( delta_y ) < delta_x * 0.5f ) {
                    // swipe right
                    last_input = input_event( KEY_RIGHT, input_event_t::keyboard );
                } else if( std::abs( delta_y ) < delta_x * 2.0f ) {
                    if( delta_y < 0 ) {
                        // swipe up-right
                        last_input = input_event( JOY_RIGHTUP, input_event_t::gamepad );
                    } else {
                        // swipe down-right
                        last_input = input_event( JOY_RIGHTDOWN, input_event_t::gamepad );
                    }
                } else {
                    if( delta_y < 0 ) {
                        // swipe up
                        last_input = input_event( KEY_UP, input_event_t::keyboard );
                    } else {
                        // swipe down
                        last_input = input_event( KEY_DOWN, input_event_t::keyboard );
                    }
                }
            } else {
                if( std::abs( delta_y ) < -delta_x * 0.5f ) {
                    // swipe left
                    last_input = input_event( KEY_LEFT, input_event_t::keyboard );
                } else if( std::abs( delta_y ) < -delta_x * 2.0f ) {
                    if( delta_y < 0 ) {
                        // swipe up-left
                        last_input = input_event( JOY_LEFTUP, input_event_t::gamepad );

                    } else {
                        // swipe down-left
                        last_input = input_event( JOY_LEFTDOWN, input_event_t::gamepad );
                    }
                } else {
                    if( delta_y < 0 ) {
                        // swipe up
                        last_input = input_event( KEY_UP, input_event_t::keyboard );
                    } else {
                        // swipe down
                        last_input = input_event( KEY_DOWN, input_event_t::keyboard );
                    }
                }
            }
        }
    } else {
        if( ticks - finger_down_time >= static_cast<uint32_t>
            ( get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) {
            // Single tap (repeat) - held, so always treat this as a tap
            // We only allow repeats for waiting, not confirming in menus as that's a bit silly
            if( is_default_mode ) {
                last_input = input_event( get_key_event_from_string( get_option<std::string>( "ANDROID_TAP_KEY" ) ),
                                          input_event_t::keyboard );
            }
        } else {
            if( last_tap_time > 0 &&
                ticks - last_tap_time < static_cast<Uint64>( get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) {
                // Double tap
                last_input = input_event( is_default_mode ? KEY_ESCAPE : KEY_ESCAPE, input_event_t::keyboard );
                last_tap_time = 0;
            } else {
                // First tap detected, waiting to decide whether it's a single or a double tap input
                last_tap_time = ticks;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Radial action menu: press and hold the ACT button, slide to an action, release.
// Releasing on "More" switches to the second ring and keeps the menu open, so
// the next tap picks from it. Releasing in the centre (or far outside) cancels.
// Each action is run through the player's own keybinding for that action.
// ---------------------------------------------------------------------------
void android_vibrate();

struct radial_slot {
    const char *label;
    const char *action; // action id; nullptr means the "More" ring toggle
};

static const radial_slot radial_main_ring[8] = {
    { "Examine", "examine" },
    { "Pickup", "pickup" },
    { "Open", "open" },
    { "Fire", "fire" },
    { "Reload", "reload_weapon" },
    { "Pass", "pause" },
    { "Inv", "inventory" },
    { "More", nullptr }
};

static const radial_slot radial_sub_ring[8] = {
    { "Craft", "craft" },
    { "Eat", "eat" },
    { "Wear", "wear" },
    { "Wield", "wield" },
    { "Apply", "apply" },
    { "Throw", "throw" },
    { "Smash", "smash" },
    { "Map", "map" }
};

static bool radial_open = false; // is the ring on screen?
static bool radial_sub = false; // showing the second ring?
static int radial_selected = -1; // slot under the finger, -1 for none

struct radial_metrics_t {
    float ring_r;
    float slot_w;
    float slot_h;
    float btn;
    float cx; // centre of the ACT button and of the ring
    float cy;
    float dead; // inside this radius nothing is selected
    float limit; // outside this radius nothing is selected
};

static radial_metrics_t get_radial_metrics()
{
    radial_metrics_t m;
    const float s = android_get_display_density() / 3.0f;
    m.ring_r = 150.0f * s;
    m.slot_w = 88.0f * s;
    m.slot_h = 52.0f * s;
    m.btn = 76.0f * s;
    const float bar_h = std::floor( s * get_option<int>( "ANDROID_SHORTCUT_HEIGHT" ) );
    const float margin_x = m.ring_r + m.slot_w * 0.5f;
    const float margin_y = m.ring_r + m.slot_h * 0.5f;
    m.cx = static_cast<float>( WindowWidth ) - ( margin_x + 12.0f * s );
    m.cy = static_cast<float>( WindowHeight ) - bar_h - action_bar_reserved_height( false ) -
           ( margin_y + 12.0f * s );
    m.cx = std::max( m.cx, margin_x );
    m.cy = std::max( m.cy, margin_y );
    m.dead = 0.4f * m.ring_r;
    m.limit = m.ring_r + m.slot_w;
    return m;
}

static void radial_slot_pos( int i, const radial_metrics_t &m, float &x, float &y )
{
    const float pi = 3.14159265f;
    const float ang = -pi * 0.5f + i * ( pi / 4.0f ); // slot 0 is straight up, then clockwise
    x = m.cx + m.ring_r * std::cos( ang );
    y = m.cy + m.ring_r * std::sin( ang );
}

static bool radial_available()
{
    return quick_shortcuts_enabled && touch_input_context.get_category() == "DEFAULTMODE" &&
           !SDL_TextInputActive( ::window.get() );
}

// which slot (0-7, clockwise from the top) is at this position, -1 for the centre or outside the ring
static int radial_slot_at( float x, float y )
{
    const radial_metrics_t m = get_radial_metrics();
    const float dx = x - m.cx;
    const float dy = y - m.cy;
    const float dist = std::sqrt( dx * dx + dy * dy );
    if( dist < m.dead || dist > m.limit ) {
        return -1;
    }
    const float pi = 3.14159265f;
    float rel = std::atan2( dy, dx ) + pi * 0.5f; // 0 is straight up, increasing clockwise
    while( rel < 0.0f ) {
        rel += 2.0f * pi;
    }
    return static_cast<int>( ( rel + pi / 8.0f ) / ( pi / 4.0f ) ) % 8;
}

static void radial_update_selection( float x, float y )
{
    const int sel = radial_slot_at( x, y );
    if( sel != radial_selected ) {
        radial_selected = sel;
        if( sel >= 0 ) {
            android_vibrate(); // haptic tick for each slice the thumb passes over
        }
    }
}

static bool radial_button_hit( float x, float y )
{
    const radial_metrics_t m = get_radial_metrics();
    const float half = m.btn * 0.75f; // a bit bigger than what is drawn, easier to hit
    return std::abs( x - m.cx ) <= half && std::abs( y - m.cy ) <= half;
}

static void radial_close()
{
    radial_open = false;
    radial_sub = false;
    radial_selected = -1;
}

static void radial_open_ring()
{
    radial_open = true;
    radial_sub = false;
    radial_selected = -1;
    android_vibrate();
}

// Does a touch starting here belong to the radial menu? While the ring is open, every touch does.
static bool radial_touch_begins( float x, float y )
{
    if( !radial_available() ) {
        if( radial_open ) {
            radial_close();
        }
        return false;
    }
    if( radial_open ) {
        radial_update_selection( x, y );
        return true;
    }
    return radial_button_hit( x, y );
}

static void radial_on_release()
{
    if( !radial_open ) {
        return; // let go before the ring opened, nothing happens
    }
    radial_update_selection( finger_curr_x, finger_curr_y );
    const int sel = radial_selected;
    if( sel < 0 ) {
        radial_close();
        return;
    }
    const radial_slot &slot = ( radial_sub ? radial_sub_ring : radial_main_ring )[sel];
    if( slot.action == nullptr ) {
        radial_sub = !radial_sub; // "More": switch rings and keep the menu open for the next tap
        radial_selected = -1;
        return;
    }
    const int key = choose_best_key_for_action( slot.action, "DEFAULTMODE" );
    if( key > 0 ) {
        last_input = input_event( key, input_event_t::keyboard );
    }
    radial_close();
}

static void draw_radial_text( const std::string &text, float cx, float cy, float max_w, float max_h )
{
    float scale = std::max( 1.0f, std::floor( 0.6f * max_h / font->height ) );
    scale = std::min( scale, 0.9f * max_w / ( font->width * utf8_width( text ) ) );
    SDL_SetRenderScale( renderer.get(), scale, scale );
    const int x = ( cx - ( font->width * utf8_width( text ) ) * scale * 0.5f ) / scale;
    const int y = ( cy - font->height * scale * 0.5f ) / scale;
    font->OutputChar( renderer, geometry, text, point( x + 1, y + 1 ), 0,
                      get_option<int>( "ANDROID_SHORTCUT_OPACITY_SHADOW" ) * 0.01f );
    font->OutputChar( renderer, geometry, text, point( x, y ),
                      get_option<int>( "ANDROID_SHORTCUT_COLOR" ),
                      get_option<int>( "ANDROID_SHORTCUT_OPACITY_FG" ) * 0.01f );
    SDL_SetRenderScale( renderer.get(), 1.0f, 1.0f );
}

void draw_radial_menu()
{
    if( !radial_available() ) {
        if( radial_open ) {
            radial_close();
        }
        return;
    }

    const radial_metrics_t m = get_radial_metrics();
    SDL_FRect rect;
    SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_BLEND );

    if( radial_open ) {
        // dim the game behind the ring
        rect = { 0.0f, 0.0f, static_cast<float>( WindowWidth ), static_cast<float>( WindowHeight ) };
        SetRenderDrawColor( renderer, 0, 0, 0, 110 );
        RenderFillRect( renderer, &rect );
    }

    // the ACT button itself
    rect = { m.cx - m.btn * 0.5f, m.cy - m.btn * 0.5f, m.btn, m.btn };
    if( is_radial_touch || radial_open ) {
        SetRenderDrawColor( renderer, 0, 0, 196, 255 );
    } else {
        SetRenderDrawColor( renderer, 0, 0, 0,
                            get_option<int>( "ANDROID_SHORTCUT_OPACITY_BG" ) * 0.01f * 255.0f );
    }
    RenderFillRect( renderer, &rect );

    const radial_slot *ring = radial_sub ? radial_sub_ring : radial_main_ring;
    if( radial_open ) {
        for( int i = 0; i < 8; i++ ) {
            float sx, sy;
            radial_slot_pos( i, m, sx, sy );
            rect = { sx - m.slot_w * 0.5f, sy - m.slot_h * 0.5f, m.slot_w, m.slot_h };
            if( i == radial_selected ) {
                SetRenderDrawColor( renderer, 0, 0, 196, 255 );
            } else {
                SetRenderDrawColor( renderer, 0, 0, 0, 225 );
            }
            RenderFillRect( renderer, &rect );
        }
    }
    SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_NONE );

    draw_radial_text( "ACT", m.cx, m.cy, m.btn, m.btn * 0.7f );
    if( radial_open ) {
        for( int i = 0; i < 8; i++ ) {
            float sx, sy;
            radial_slot_pos( i, m, sx, sy );
            draw_radial_text( ring[i].label, sx, sy, m.slot_w, m.slot_h );
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Bottom HUD action bar. The platform independent parts (action catalogue, customisation,
// layout maths, hit testing) live in src/android_ui/action_bar_model.*, persistence in
// src/android_ui/action_bar_io.*. This section only draws the bar and routes touches to it.
// ---------------------------------------------------------------------------------------------
namespace
{

struct action_bar_state_t {
    action_bar::config cfg;
    bool loaded = false;
    bool menu_open = false;
    bool edit_mode = false;
    float scroll = 0.0f;
    std::string selected; // action id picked in edit mode
    // the touch currently being tracked
    int press_bar = -1;
    action_bar::menu_hit press_hit;
    float press_y = 0.0f;
    float scroll_at_press = 0.0f;
    bool dragged = false;
};

action_bar_state_t ab;

struct ab_tile {
    std::string id;
    action_bar::slot_state state;
};

constexpr std::array<SDL_Color, 20> ab_icon_tint = { {
        { 120, 200, 90, 255 }, { 190, 140, 255, 255 }, { 235, 170, 60, 255 }, { 90, 160, 235, 255 },
        { 225, 80, 70, 255 }, { 240, 140, 40, 255 }, { 205, 205, 205, 255 }, { 110, 180, 230, 255 },
        { 90, 200, 190, 255 }, { 230, 200, 120, 255 }, { 160, 220, 240, 255 }, { 235, 110, 90, 255 },
        { 205, 205, 205, 255 }, { 150, 150, 240, 255 }, { 235, 120, 120, 255 }, { 235, 235, 235, 255 },
        { 225, 225, 225, 255 }, { 245, 245, 245, 255 }, { 245, 245, 245, 255 }, { 245, 245, 245, 255 }
    }
};

auto ab_config() -> action_bar::config &
{
    if( !ab.loaded ) {
        ab.cfg = action_bar::load_config();
        ab.loaded = true;
    }
    return ab.cfg;
}

auto ab_save() -> void
{
    action_bar::save_config( ab.cfg );
}

auto ab_enabled() -> bool
{
    return get_option<bool>( "ANDROID_ACTIONBAR_ENABLED" );
}

auto ab_available() -> bool
{
    return ab_enabled() && quick_shortcuts_enabled &&
           touch_input_context.get_category() == "DEFAULTMODE" &&
           !SDL_TextInputActive( ::window.get() );
}

auto ab_screen() -> action_bar::screen_metrics
{
    const float dp = android_get_display_density();
    const float shortcut_px = quick_shortcuts_enabled ?
                              std::floor( dp / 3.0f * get_option<int>( "ANDROID_SHORTCUT_HEIGHT" ) ) : 0.0f;
    return { .width = static_cast<float>( WindowWidth ), .height = static_cast<float>( WindowHeight ),
             .px_per_dp = dp, .bottom_reserved = shortcut_px };
}

auto ab_style() -> action_bar::style
{
    const std::string al = get_option<std::string>( "ANDROID_ACTIONBAR_ALIGN" );
    return { .size_pct = get_option<int>( "ANDROID_ACTIONBAR_SIZE" ),
             .horizontal = al == "left" ? action_bar::align::left :
             al == "right" ? action_bar::align::right : action_bar::align::center,
             .offset_px = get_option<int>( "ANDROID_ACTIONBAR_OFFSET" ) * android_get_display_density() };
}

/// Actions listed in the MORE menu: pinned ones that did not fit on the bar first, then the
/// MORE ones. In edit mode every action is listed (bar, more, off) so it can be moved around.
auto ab_tiles( size_t visible_main, bool edit ) -> std::vector<ab_tile>
{
    using action_bar::slot_state;
    const action_bar::config &cfg = ab_config();
    std::vector<ab_tile> out;
    const auto main_ids = action_bar::ids_in_state( cfg, slot_state::main_bar );
    if( edit ) {
        for( const slot_state st : { slot_state::main_bar, slot_state::more_menu, slot_state::disabled } ) {
            for( const std::string &id : action_bar::ids_in_state( cfg, st ) ) {
                out.push_back( { id, st } );
            }
        }
        return out;
    }
    for( size_t i = visible_main; i < main_ids.size(); i++ ) {
        out.push_back( { main_ids[i], slot_state::main_bar } );
    }
    for( const std::string &id : action_bar::ids_in_state( cfg, slot_state::more_menu ) ) {
        out.push_back( { id, slot_state::more_menu } );
    }
    return out;
}

struct ab_layouts {
    action_bar::bar_layout bar;
    std::vector<std::string> main_ids;
    std::vector<ab_tile> tiles;
    action_bar::menu_layout menu; // only meaningful while the menu is open
};

auto ab_compute() -> ab_layouts
{
    ab_layouts out;
    const action_bar::screen_metrics scr = ab_screen();
    const action_bar::style st = ab_style();
    out.main_ids = action_bar::ids_in_state( ab_config(), action_bar::slot_state::main_bar );
    out.bar = action_bar::compute_bar_layout( scr, st, out.main_ids.size() );
    if( ab.menu_open ) {
        out.tiles = ab_tiles( out.bar.visible_main, ab.edit_mode );
        out.menu = action_bar::compute_menu_layout( scr, st, out.bar, out.tiles.size(), ab.edit_mode );
        ab.scroll = action_bar::clamp_scroll( out.menu, ab.scroll );
    }
    return out;
}

auto ab_close_menu() -> void
{
    ab.menu_open = false;
    ab.edit_mode = false;
    ab.scroll = 0.0f;
    ab.selected.clear();
}

auto ab_alpha( int pct ) -> Uint8
{
    return static_cast<Uint8>( std::clamp( pct, 0, 100 ) * 255 / 100 );
}

auto ab_fill( const action_bar::rect &r, Uint8 red, Uint8 green, Uint8 blue, Uint8 alpha ) -> void
{
    const SDL_FRect rect = { r.x, r.y, r.w, r.h };
    SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_BLEND );
    SetRenderDrawColor( renderer, red, green, blue, alpha );
    RenderFillRect( renderer, &rect );
}

auto ab_text( const std::string &text, float cx, float cy, float max_w, float max_h,
              float max_scale = 1000.0f ) -> void
{
    if( text.empty() ) {
        return;
    }
    const float btn_opacity = get_option<int>( "ANDROID_ACTIONBAR_OPACITY_BTN" ) * 0.01f;
    float scale = std::min( { max_h / font->height, max_w / ( font->width * utf8_width( text ) ), max_scale } );
    scale = std::max( scale, 0.3f );
    SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_NONE );
    SDL_SetRenderScale( renderer.get(), scale, scale );
    const int x = ( cx - ( font->width * utf8_width( text ) ) * scale * 0.5f ) / scale;
    const int y = ( cy - font->height * scale * 0.5f ) / scale;
    font->OutputChar( renderer, geometry, text, point( x + 1, y + 1 ), 0,
                      get_option<int>( "ANDROID_SHORTCUT_OPACITY_SHADOW" ) * 0.01f * btn_opacity );
    font->OutputChar( renderer, geometry, text, point( x, y ), get_option<int>( "ANDROID_SHORTCUT_COLOR" ),
                      get_option<int>( "ANDROID_SHORTCUT_OPACITY_FG" ) * 0.01f * btn_opacity );
    SDL_SetRenderScale( renderer.get(), 1.0f, 1.0f );
}

auto ab_icon( int icon_index, const action_bar::rect &box, float opacity ) -> void
{
    if( !action_bar_icons || icon_index < 0 ) {
        return;
    }
    const float cell = 64.0f;
    const SDL_FRect src = { ( icon_index % action_bar::icon::atlas_cols ) * cell,
                            ( icon_index / action_bar::icon::atlas_cols ) * cell, cell, cell
                          };
    const float side = std::min( box.w, box.h );
    const SDL_FRect dst = { box.x + ( box.w - side ) * 0.5f, box.y + ( box.h - side ) * 0.5f, side, side };
    const SDL_Color &c = ab_icon_tint[static_cast<size_t>( icon_index )];
    SetTextureColorMod( action_bar_icons, c.r, c.g, c.b );
    SDL_SetTextureAlphaMod( action_bar_icons.get(), static_cast<Uint8>( 255.0f * opacity ) );
    RenderCopy( renderer, action_bar_icons, &src, &dst );
}

auto ab_key_hint( const std::string &action_id ) -> std::string
{
    if( action_id.empty() || !get_option<bool>( "ANDROID_ACTIONBAR_SHOW_KEYS" ) ) {
        return std::string();
    }
    const int key = choose_best_key_for_action( action_id, "DEFAULTMODE" );
    return key > 0 ? inp_mngr.get_keyname( key, input_event_t::keyboard ) : std::string();
}

struct ab_button_style {
    bool pressed = false;
    bool selected = false;
    bool dimmed = false;
};

/// A bar button: icon on top, short label below, key hint in the top right corner.
auto ab_draw_bar_button( const action_bar::rect &r, const action_bar::action_def &def,
                         const ab_button_style &bs ) -> void
{
    const int btn_pct = get_option<int>( "ANDROID_ACTIONBAR_OPACITY_BTN" );
    const float opacity = btn_pct * 0.01f * ( bs.dimmed ? 0.45f : 1.0f );
    if( bs.pressed || bs.selected ) {
        ab_fill( r, 0, 0, 196, 255 );
    } else {
        ab_fill( r, 34, 38, 48, ab_alpha( btn_pct ) );
    }
    const float pad = r.h * 0.08f;
    if( def.icon >= 0 ) {
        ab_icon( def.icon, { r.x + r.w * 0.2f, r.y + pad, r.w * 0.6f, r.h * 0.55f }, opacity );
        ab_text( def.label, r.x + r.w * 0.5f, r.y + r.h * 0.80f, r.w * 0.94f, r.h * 0.24f );
    } else {
        ab_text( def.label, r.x + r.w * 0.5f, r.y + r.h * 0.5f, r.w * 0.90f, r.h * 0.32f );
    }
    const std::string hint = ab_key_hint( def.action_id );
    if( !hint.empty() ) {
        ab_text( "[" + hint + "]", r.x + r.w * 0.5f, r.y + r.h * 0.93f, r.w * 0.9f, r.h * 0.16f, 0.9f );
    }
}

/// A wide MORE menu tile: icon at the left, label at the right.
auto ab_draw_tile( const action_bar::rect &r, const ab_tile &tile, const ab_button_style &bs ) -> void
{
    const action_bar::action_def *def = action_bar::find_def( tile.id );
    if( def == nullptr ) {
        return;
    }
    const int btn_pct = get_option<int>( "ANDROID_ACTIONBAR_OPACITY_BTN" );
    const bool no_key = choose_best_key_for_action( tile.id, "DEFAULTMODE" ) <= 0;
    const bool dim = bs.dimmed || no_key;
    if( bs.pressed || bs.selected ) {
        ab_fill( r, 0, 0, 196, 255 );
    } else {
        ab_fill( r, 34, 38, 48, ab_alpha( std::max( btn_pct, 60 ) ) );
    }
    const float opacity = dim ? 0.45f : 1.0f;
    float text_x = r.x + r.w * 0.5f;
    float text_w = r.w * 0.9f;
    if( def->icon >= 0 ) {
        ab_icon( def->icon, { r.x + r.h * 0.12f, r.y + r.h * 0.12f, r.h * 0.76f, r.h * 0.76f }, opacity );
        text_x = r.x + r.h + ( r.w - r.h ) * 0.5f;
        text_w = ( r.w - r.h ) * 0.92f;
    }
    ab_text( def->label, text_x, r.y + r.h * ( ab.edit_mode ? 0.36f : 0.42f ), text_w, r.h * 0.34f );
    const std::string hint = ab_key_hint( tile.id );
    std::string sub = hint.empty() ? std::string() : "[" + hint + "]";
    if( ab.edit_mode ) {
        const std::string tag = tile.state == action_bar::slot_state::main_bar ? "BAR" :
                                tile.state == action_bar::slot_state::more_menu ? "MENU" : "OFF";
        sub = tag + ( sub.empty() ? "" : " " + sub );
    }
    ab_text( sub, text_x, r.y + r.h * 0.74f, text_w, r.h * 0.22f, 0.9f );
}

auto ab_draw_header_button( const action_bar::rect &r, int icon_index, bool active ) -> void
{
    ab_fill( r, active ? 0 : 52, active ? 0 : 56, active ? 196 : 68, 255 );
    const float inset = r.w * 0.2f;
    ab_icon( icon_index, { r.x + inset, r.y + inset, r.w - 2.0f * inset, r.h - 2.0f * inset }, 1.0f );
}

auto ab_fire_action( const std::string &action_id ) -> void
{
    // Reuse the game's own keybinding for the action so no logic is duplicated and the
    // action goes through exactly the same handler as a key press.
    const int key = choose_best_key_for_action( action_id, "DEFAULTMODE" );
    if( key > 0 ) {
        last_input = input_event( key, input_event_t::keyboard );
        android_vibrate();
    }
}

auto ab_edit_tool( int tool ) -> void
{
    using action_bar::slot_state;
    action_bar::config &cfg = ab_config();
    bool changed = false;
    switch( tool ) {
        case 0:
            changed = !ab.selected.empty() && action_bar::set_state( cfg, ab.selected, slot_state::main_bar );
            break;
        case 1:
            changed = !ab.selected.empty() && action_bar::set_state( cfg, ab.selected, slot_state::more_menu );
            break;
        case 2:
            changed = !ab.selected.empty() && action_bar::set_state( cfg, ab.selected, slot_state::disabled );
            break;
        case 3:
            changed = !ab.selected.empty() && action_bar::move_entry( cfg, ab.selected, -1 );
            break;
        case 4:
            changed = !ab.selected.empty() && action_bar::move_entry( cfg, ab.selected, 1 );
            break;
        case 5:
            cfg = action_bar::default_config();
            ab.selected.clear();
            changed = true;
            break;
        default:
            break;
    }
    if( changed ) {
        ab_save();
    }
}

} // namespace

bool action_bar_menu_is_open()
{
    return ab.menu_open;
}

/// Height in pixels that the bar takes up at the bottom of the screen, 0 when it is turned off.
/// Used to keep the game view and the radial menu clear of it.
float action_bar_reserved_height( bool include_shortcuts )
{
    if( !ab_enabled() ) {
        return 0.0f;
    }
    const action_bar::screen_metrics scr = ab_screen();
    const action_bar::bar_layout bl = action_bar::compute_bar_layout( scr, ab_style(), 1 );
    return include_shortcuts ? scr.height - bl.bar.y : scr.height - scr.bottom_reserved - bl.bar.y;
}

void draw_action_bar()
{
    if( !ab_available() ) {
        if( ab.menu_open ) {
            ab_close_menu();
        }
        return;
    }
    const ab_layouts lay = ab_compute();

    if( ab.menu_open ) {
        // dim the game behind the menu; everything outside the panel is inert while it is open
        ab_fill( { 0.0f, 0.0f, static_cast<float>( WindowWidth ), static_cast<float>( WindowHeight ) },
                 0, 0, 0, 130 );
    }

    // the bar
    ab_fill( lay.bar.bar, 0, 0, 0, ab_alpha( get_option<int>( "ANDROID_ACTIONBAR_OPACITY_BG" ) ) );
    for( size_t i = 0; i < lay.bar.buttons.size(); i++ ) {
        const action_bar::action_def *def = action_bar::find_def( lay.main_ids[i] );
        if( def == nullptr ) {
            continue;
        }
        const bool pressed = is_action_bar_touch && !ab.menu_open && ab.press_bar == static_cast<int>( i );
        ab_draw_bar_button( lay.bar.buttons[i], *def, { .pressed = pressed } );
    }
    const bool more_pressed = ab.menu_open ||
                              ( is_action_bar_touch && ab.press_bar == action_bar::more_button_hit );
    ab_draw_bar_button( lay.bar.more_button, { "", "MORE", action_bar::icon::more }, { .pressed = more_pressed } );

    if( !ab.menu_open ) {
        return;
    }

    // the MORE menu
    const action_bar::menu_layout &ml = lay.menu;
    ab_fill( ml.panel, 14, 16, 22, 242 );
    action_bar::rect title_box = { ml.panel.x + 8.0f, ml.panel.y, ml.gear_button.x - ml.panel.x - 8.0f,
                                   ml.close_button.h + 8.0f };
    ab_text( ab.edit_mode ? "CUSTOMIZE" : "ACTIONS", title_box.x + title_box.w * 0.5f,
             title_box.y + title_box.h * 0.5f, title_box.w * 0.9f, title_box.h * 0.45f );
    ab_draw_header_button( ml.gear_button, action_bar::icon::gear, ab.edit_mode );
    ab_draw_header_button( ml.close_button, action_bar::icon::close, false );

    if( ab.edit_mode ) {
        static const std::array<const char *, action_bar::edit_tool_count> tool_labels = { {
                "Bar", "Menu", "Off", "", "", "Reset"
            }
        };
        static const std::array<int, action_bar::edit_tool_count> tool_icons = { {
                -1, -1, -1, action_bar::icon::left, action_bar::icon::right, -1
            }
        };
        const bool has_sel = !ab.selected.empty();
        for( size_t i = 0; i < ml.tool_buttons.size(); i++ ) {
            const action_bar::rect &t = ml.tool_buttons[i];
            const bool pressed = is_action_bar_touch && ab.press_hit.kind == action_bar::hit_kind::tool &&
                                 ab.press_hit.index == static_cast<int>( i );
            const bool usable = i == 5 || has_sel;
            ab_fill( t, pressed ? 0 : 52, pressed ? 0 : 56, pressed ? 196 : 68, usable ? 255 : 110 );
            if( tool_icons[i] >= 0 ) {
                ab_icon( tool_icons[i], { t.x + t.w * 0.25f, t.y + t.h * 0.25f, t.w * 0.5f, t.h * 0.5f },
                         usable ? 1.0f : 0.4f );
            } else {
                ab_text( tool_labels[i], t.x + t.w * 0.5f, t.y + t.h * 0.5f, t.w * 0.9f, t.h * 0.4f );
            }
        }
    }

    // tiles, clipped to the scrollable viewport
    const SDL_Rect clip = { static_cast<int>( ml.viewport.x ), static_cast<int>( ml.viewport.y ),
                            static_cast<int>( ml.viewport.w ), static_cast<int>( ml.viewport.h )
                          };
    SDL_SetRenderClipRect( renderer.get(), &clip );
    for( size_t i = 0; i < ml.tiles.size() && i < lay.tiles.size(); i++ ) {
        action_bar::rect r = ml.tiles[i];
        r.x += ml.viewport.x;
        r.y += ml.viewport.y - ab.scroll;
        if( r.y + r.h < ml.viewport.y || r.y > ml.viewport.y + ml.viewport.h ) {
            continue; // scrolled out of view
        }
        const bool pressed = is_action_bar_touch && !ab.dragged &&
                             ab.press_hit.kind == action_bar::hit_kind::tile &&
                             ab.press_hit.index == static_cast<int>( i );
        ab_draw_tile( r, lay.tiles[i], { .pressed = pressed, .selected = ab.edit_mode &&
                                         lay.tiles[i].id == ab.selected,
                                         .dimmed = lay.tiles[i].state == action_bar::slot_state::disabled
                                       } );
    }
    if( ml.max_scroll > 0.0f ) {
        const float track = ml.viewport.h;
        const float thumb_h = std::max( 24.0f, track * track / ml.content_height );
        const float thumb_y = ml.viewport.y + ( track - thumb_h ) * ( ab.scroll / ml.max_scroll );
        ab_fill( { ml.viewport.x + ml.viewport.w - 5.0f, thumb_y, 3.0f, thumb_h }, 200, 200, 200, 150 );
    }
    SDL_SetRenderClipRect( renderer.get(), nullptr );
}

// Called on FINGER_DOWN. Returns true if the touch belongs to the action bar or its menu, so the
// game's own touch handling (movement joystick, taps, shortcuts) ignores it.
bool action_bar_touch_begins( float x, float y )
{
    if( !ab_available() ) {
        if( ab.menu_open ) {
            ab_close_menu();
        }
        return false;
    }
    const ab_layouts lay = ab_compute();
    ab.press_bar = -1;
    ab.press_hit = {};
    ab.dragged = false;
    ab.press_y = y;
    ab.scroll_at_press = ab.scroll;
    if( ab.menu_open ) {
        ab.press_hit = action_bar::hit_test_menu( lay.menu, ab.scroll, x, y );
        return true; // modal: every touch is ours while the menu is open
    }
    ab.press_bar = action_bar::hit_test_bar( lay.bar, x, y );
    // touches on the bar's backdrop between the buttons are swallowed too, so they never walk the player
    return ab.press_bar != -1 || lay.bar.bar.contains( x, y );
}

void action_bar_on_motion( float /*x*/, float y )
{
    if( !ab.menu_open ) {
        return;
    }
    const float threshold = 8.0f * android_get_display_density();
    const bool in_list = ab.press_hit.kind == action_bar::hit_kind::tile ||
                         ab.press_hit.kind == action_bar::hit_kind::none;
    if( in_list && std::abs( ab.press_y - y ) > threshold ) {
        ab.dragged = true;
    }
    if( ab.dragged ) {
        const ab_layouts lay = ab_compute();
        ab.scroll = action_bar::clamp_scroll( lay.menu, ab.scroll_at_press + ( ab.press_y - y ) );
    }
}

// Called on FINGER_UP for a touch that action_bar_touch_begins() claimed.
void action_bar_on_release( float x, float y )
{
    if( !ab_available() ) {
        ab_close_menu();
        return;
    }
    const ab_layouts lay = ab_compute();
    if( !ab.menu_open ) {
        const int now = action_bar::hit_test_bar( lay.bar, x, y );
        if( now == -1 || now != ab.press_bar ) {
            return; // finger slid off the button it started on: cancel
        }
        if( now == action_bar::more_button_hit ) {
            ab.menu_open = true;
            ab.edit_mode = false;
            ab.scroll = 0.0f;
            android_vibrate();
        } else if( static_cast<size_t>( now ) < lay.main_ids.size() ) {
            ab_fire_action( lay.main_ids[static_cast<size_t>( now )] );
        }
        return;
    }
    if( ab.dragged ) {
        return; // that was a scroll, not a tap
    }
    const action_bar::menu_hit hit = action_bar::hit_test_menu( lay.menu, ab.scroll, x, y );
    if( !( hit == ab.press_hit ) ) {
        return;
    }
    switch( hit.kind ) {
        case action_bar::hit_kind::outside:
        case action_bar::hit_kind::close:
            ab_close_menu();
            break;
        case action_bar::hit_kind::gear:
            ab.edit_mode = !ab.edit_mode;
            ab.selected.clear();
            ab.scroll = 0.0f;
            break;
        case action_bar::hit_kind::tool:
            ab_edit_tool( hit.index );
            break;
        case action_bar::hit_kind::tile:
            if( static_cast<size_t>( hit.index ) < lay.tiles.size() ) {
                const std::string id = lay.tiles[static_cast<size_t>( hit.index )].id;
                if( ab.edit_mode ) {
                    ab.selected = id;
                } else {
                    ab_close_menu();
                    ab_fire_action( id );
                }
            }
            break;
        case action_bar::hit_kind::none:
            break;
    }
}

bool android_is_hardware_keyboard_available()
{
    JNIEnv *env = static_cast<JNIEnv *>( SDL_GetAndroidJNIEnv() );
    jobject activity = static_cast<jobject>( SDL_GetAndroidActivity() );
    jclass clazz( env->GetObjectClass( activity ) );
    jmethodID method_id = env->GetMethodID( clazz, "isHardwareKeyboardAvailable", "()Z" );
    jboolean ans = env->CallBooleanMethod( activity, method_id );
    env->DeleteLocalRef( activity );
    env->DeleteLocalRef( clazz );
    return ans;
}

void android_vibrate()
{
    int vibration_ms = get_option<int>( "ANDROID_VIBRATION" );
    if( vibration_ms > 0 && !android_is_hardware_keyboard_available() ) {
        JNIEnv *env = static_cast<JNIEnv *>( SDL_GetAndroidJNIEnv() );
        jobject activity = static_cast<jobject>( SDL_GetAndroidActivity() );
        jclass clazz( env->GetObjectClass( activity ) );
        jmethodID method_id = env->GetMethodID( clazz, "vibrate", "(I)V" );
        env->CallVoidMethod( activity, method_id, vibration_ms );
        env->DeleteLocalRef( activity );
        env->DeleteLocalRef( clazz );
    }
}
#endif

//Check for any window messages (keypress, paint, mousemove, etc)
static void CheckMessages()
{
    SDL_Event ev;
    bool quit = false;
    bool text_refresh = false;
    bool is_repeat = false;
    if( HandleDPad() ) {
        return;
    }

#if defined(__ANDROID__)
    if( visible_display_frame_dirty ) {
        needupdate = true;
        visible_display_frame_dirty = false;
    }

    Uint64 ticks = SDL_GetTicks();

    // Force text input mode if hardware keyboard is available.
    if( android_is_hardware_keyboard_available() && !SDL_TextInputActive( ::window.get() ) ) {
        SDL_StartTextInput( ::window.get() );
    }

    // Make sure the SDL surface view is visible, otherwise the "Z" loading screen is visible.
    if( needs_sdl_surface_visibility_refresh ) {
        needs_sdl_surface_visibility_refresh = false;

        // Call Java show_sdl_surface()
        JNIEnv *env = static_cast<JNIEnv *>( SDL_GetAndroidJNIEnv() );
        jobject activity = static_cast<jobject>( SDL_GetAndroidActivity() );
        jclass clazz( env->GetObjectClass( activity ) );
        jmethodID method_id = env->GetMethodID( clazz, "show_sdl_surface", "()V" );
        env->CallVoidMethod( activity, method_id );
        env->DeleteLocalRef( activity );
        env->DeleteLocalRef( clazz );
    }

    // Copy the current input context
    if( !input_context::input_context_stack.empty() ) {
        input_context *new_input_context = *--input_context::input_context_stack.end();
        if( new_input_context && *new_input_context != touch_input_context ) {

            // If we were in an allow_text_entry input context, and text input is still active, and we're auto-managing keyboard, hide it.
            if( touch_input_context.allow_text_entry &&
                !new_input_context->allow_text_entry &&
                !is_string_input( *new_input_context ) &&
                SDL_TextInputActive( ::window.get() ) &&
                get_option<bool>( "ANDROID_AUTO_KEYBOARD" ) ) {
                SDL_StopTextInput( ::window.get() );
            }

            touch_input_context = *new_input_context;
            needupdate = true;
        }
    }

    bool is_default_mode = touch_input_context.get_category() == "DEFAULTMODE";
    quick_shortcuts_t &qsl = quick_shortcuts_map[get_quick_shortcut_name(
                                 touch_input_context.get_category() )];

    // Don't do this logic if we already need an update, otherwise we're likely to overload the game with too much input on hold repeat events
    if( !needupdate ) {

        // Check action weightings and auto-add any immediate-surrounding actions as quick shortcuts
        // This code is based heavily off action.cpp handle_action_menu() which puts common shortcuts at the top
        if( is_default_mode && get_option<bool>( "ANDROID_SHORTCUT_AUTOADD" ) ) {
            static int last_moves_since_last_save = -1;
            if( last_moves_since_last_save != g->get_moves_since_last_save() ) {
                last_moves_since_last_save = g->get_moves_since_last_save();

                // Actions to add
                std::set<action_id> actions;

                // Actions to remove - we only want to remove things that we're 100% sure won't be useful to players otherwise
                std::set<action_id> actions_remove;

                // Check if we're in a potential combat situation, if so, sort a few actions to the top.
                if( !g->u.get_hostile_creatures( g_max_view_distance ).empty() ) {
                    // Only prioritize movement options if we're not driving.
                    if( !g->u.controlling_vehicle ) {
                        actions.insert( ACTION_CYCLE_MOVE );
                    }
                    // Only prioritize fire weapon options if we're wielding a ranged weapon.
                    if( g->u.primary_weapon().is_gun() ||
                        g->u.primary_weapon().has_flag( STATIC( flag_id( "REACH_ATTACK" ) ) ) ) {
                        actions.insert( ACTION_FIRE );
                    }
                }

                // If we're already running, make it simple to toggle running to off.
                if( g->u.movement_mode_is( CMM_RUN ) ) {
                    actions.insert( ACTION_TOGGLE_RUN );
                }
                // If we're already crouching, make it simple to toggle crouching to off.
                if( g->u.movement_mode_is( CMM_CROUCH ) ) {
                    actions.insert( ACTION_TOGGLE_CROUCH );
                }
                // If we're already prone, make it simple to toggle prone to off.
                if( g->u.movement_mode_is( CMM_PRONE ) ) {
                    actions.insert( ACTION_TOGGLE_PRONE );
                }

                // We're not already running or in combat, so remove cycle walk/run
                if( std::find( actions.begin(), actions.end(), ACTION_CYCLE_MOVE ) == actions.end() ) {
                    actions_remove.insert( ACTION_CYCLE_MOVE );
                }

                map &here = get_map();
                // Check if we can perform one of our actions on nearby terrain. If so,
                // display that action at the top of the list.
                for( int dx = -1; dx <= 1; dx++ ) {
                    for( int dy = -1; dy <= 1; dy++ ) {
                        int x = g->u.bub_pos().x() + dx;
                        int y = g->u.bub_pos().y() + dy;
                        int z = g->u.bub_pos().z();
                        const tripoint_bub_ms pos( x, y, z );

                        // Check if we're near a vehicle, if so, vehicle controls should be top.
                        {
                            const optional_vpart_position vp = here.veh_at( pos );
                            vehicle *const veh = veh_pointer_or_null( vp );
                            if( veh ) {
                                const int veh_part = vp ? vp->part_index() : -1;
                                if( veh->part_with_feature( veh_part, "CONTROLS", true ) >= 0 ) {
                                    actions.insert( ACTION_CONTROL_VEHICLE );
                                }
                                const int openablepart = veh->part_with_feature( veh_part, "OPENABLE", true );
                                if( openablepart >= 0 && veh->is_open( openablepart ) && ( dx != 0 ||
                                        dy != 0 ) ) { // an open door adjacent to us
                                    actions.insert( ACTION_CLOSE );
                                }
                                const int curtainpart = veh->part_with_feature( veh_part, "CURTAIN", true );
                                if( curtainpart >= 0 && veh->is_open( curtainpart ) && ( dx != 0 || dy != 0 ) ) {
                                    actions.insert( ACTION_CLOSE );
                                }
                                const int cargopart = veh->part_with_feature( veh_part, "CARGO", true );
                                if( cargopart >= 0 && ( !veh->get_items( cargopart ).empty() ) ) {
                                    actions.insert( ACTION_PICKUP );
                                }
                                if( g->u.controlling_vehicle && veh->has_sufficient_lift() ) {
                                    actions.insert( ACTION_MOVE_UP );
                                    actions.insert( ACTION_MOVE_DOWN );
                                }
                            }
                        }

                        if( dx != 0 || dy != 0 ) {
                            // Check for actions that work on nearby tiles
                            //if( can_interact_at( ACTION_OPEN, pos ) ) {
                            // don't bother with open since user can just walk into target
                            //}
                            if( can_interact_at( ACTION_CLOSE, pos ) ) {
                                actions.insert( ACTION_CLOSE );
                            }
                            if( can_interact_at( ACTION_EXAMINE, pos ) ) {
                                actions.insert( ACTION_EXAMINE );
                            }
                        } else {
                            // Check for actions that work on own tile only
                            if( can_interact_at( ACTION_BUTCHER, pos ) ) {
                                actions.insert( ACTION_BUTCHER );
                            } else {
                                actions_remove.insert( ACTION_BUTCHER );
                            }

                            if( can_interact_at( ACTION_MOVE_UP, pos ) ) {
                                actions.insert( ACTION_MOVE_UP );
                            } else {
                                actions_remove.insert( ACTION_MOVE_UP );
                            }

                            if( can_interact_at( ACTION_MOVE_DOWN, pos ) ) {
                                actions.insert( ACTION_MOVE_DOWN );
                            } else {
                                actions_remove.insert( ACTION_MOVE_DOWN );
                            }
                        }

                        // Check for actions that work on nearby tiles and own tile
                        if( can_interact_at( ACTION_PICKUP, pos ) ) {
                            actions.insert( ACTION_PICKUP );
                        }
                    }
                }

                // We're not near a vehicle, so remove control vehicle
                if( std::find( actions.begin(), actions.end(), ACTION_CONTROL_VEHICLE ) == actions.end() ) {
                    actions_remove.insert( ACTION_CONTROL_VEHICLE );
                }

                // We're not able to close anything nearby, so remove it
                if( std::find( actions.begin(), actions.end(), ACTION_CLOSE ) == actions.end() ) {
                    actions_remove.insert( ACTION_CLOSE );
                }

                // We're not able to examine anything nearby, so remove it
                if( std::find( actions.begin(), actions.end(), ACTION_EXAMINE ) == actions.end() ) {
                    actions_remove.insert( ACTION_EXAMINE );
                }

                // We're not able to pickup anything nearby, so remove it
                if( std::find( actions.begin(), actions.end(), ACTION_PICKUP ) == actions.end() ) {
                    actions_remove.insert( ACTION_PICKUP );
                }

                // Check if we can't move because of safe mode - if so, add ability to ignore
                if( g && !g->check_safe_mode_allowed( false ) ) {
                    actions.insert( ACTION_IGNORE_ENEMY );
                    actions.insert( ACTION_TOGGLE_SAFEMODE );
                } else {
                    actions_remove.insert( ACTION_IGNORE_ENEMY );
                    actions_remove.insert( ACTION_TOGGLE_SAFEMODE );
                }

                // Check if we're significantly hungry or thirsty - if so, add eat
                if( g->u.max_stored_kcal() - g->u.get_stored_kcal() > 1000 ||
                    g->u.get_thirst() > thirst_levels::thirsty ) {
                    actions.insert( ACTION_EAT );
                }

                // Check if we're dead tired - if so, add sleep
                if( g->u.get_fatigue() > fatigue_levels::dead_tired ) {
                    actions.insert( ACTION_SLEEP );
                }

                for( const auto &action : actions ) {
                    if( add_best_key_for_action_to_quick_shortcuts( action, touch_input_context.get_category(),
                            !get_option<bool>( "ANDROID_SHORTCUT_AUTOADD_FRONT" ) ) ) {
                        needupdate = true;
                    }
                }

                size_t old_size = qsl.size();
                for( const auto &action_remove : actions_remove ) {
                    remove_action_from_quick_shortcuts( action_remove, touch_input_context.get_category() );
                }
                if( qsl.size() != old_size ) {
                    needupdate = true;
                }
            }
        }

        if( remove_expired_actions_from_quick_shortcuts( touch_input_context.get_category() ) ) {
            needupdate = true;
        }

        // Toggle quick shortcuts on/off
        if( ac_back_down_time > 0 &&
            ticks - ac_back_down_time > static_cast<uint32_t>
            ( get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) {
            if( !quick_shortcuts_toggle_handled ) {
                quick_shortcuts_enabled = !quick_shortcuts_enabled;
                quick_shortcuts_toggle_handled = true;
                refresh_display();

                // Display an Android toast message
                {
                    JNIEnv *env = static_cast<JNIEnv *>( SDL_GetAndroidJNIEnv() );
                    jobject activity = static_cast<jobject>( SDL_GetAndroidActivity() );
                    jclass clazz( env->GetObjectClass( activity ) );
                    jstring toast_message = env->NewStringUTF( quick_shortcuts_enabled ? "Shortcuts visible" :
                                            "Shortcuts hidden" );
                    jmethodID method_id = env->GetMethodID( clazz, "toast", "(Ljava/lang/String;)V" );
                    env->CallVoidMethod( activity, method_id, toast_message );
                    env->DeleteLocalRef( activity );
                    env->DeleteLocalRef( clazz );
                }
            }
        }

        // Handle repeating inputs from touch + holds
        if( !is_quick_shortcut_touch && !is_radial_touch && !is_action_bar_touch && !is_two_finger_touch &&
            finger_down_time > 0 &&
            ticks - finger_down_time > static_cast<uint32_t>
            ( get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) {
            if( ticks - finger_repeat_time > finger_repeat_delay ) {
                handle_finger_input( ticks );
                finger_repeat_time = ticks;
                // Prevent repeating inputs on the next call to this function if there is a fingerup event
                while( SDL_PollEvent( &ev ) ) {
                    if( ev.type == SDL_EVENT_FINGER_UP ) {
                        second_finger_down_x = second_finger_curr_x = finger_down_x = finger_curr_x = -1.0f;
                        second_finger_down_y = second_finger_curr_y = finger_down_y = finger_curr_y = -1.0f;
                        is_two_finger_touch = false;
                        finger_down_time = 0;
                        finger_repeat_time = 0;
                        // let the next call decide if needupdate should be true
                        break;
                    }
                }
                return;
            }
        }

        // If we received a first tap and not another one within a certain period, this was a single tap, so trigger the input event
        if( !is_quick_shortcut_touch && !is_radial_touch && !is_action_bar_touch && !is_two_finger_touch &&
            last_tap_time > 0 &&
            ticks - last_tap_time >= static_cast<uint32_t>
            ( get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) {
            // Single tap
            last_tap_time = ticks;
            last_input = input_event( is_default_mode ? get_key_event_from_string(
                                          get_option<std::string>( "ANDROID_TAP_KEY" ) ) : '\n', input_event_t::keyboard );
            last_tap_time = 0;
            return;
        }

        // press and hold on the radial menu button opens the ring
        if( is_radial_touch && !radial_open && finger_down_time > 0 &&
            ticks - finger_down_time > static_cast<uint32_t>
            ( get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) {
            radial_open_ring();
            needupdate = true;
        }

        // ensure hint text pops up even if player doesn't move finger to trigger a FINGERMOTION event
        if( is_quick_shortcut_touch && finger_down_time > 0 &&
            ticks - finger_down_time > static_cast<uint32_t>
            ( get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) {
            needupdate = true;
        }
    }
#endif

    last_input = input_event();

    std::optional<point> resize_dims;
    bool render_target_reset = false;

    while( SDL_PollEvent( &ev ) ) {
        switch( ev.type ) {
#if defined(__ANDROID__)
            // SDL will send a focus lost event whenever the app loses focus (eg. lock screen, switch app focus etc.)
            // If we detect it and the game seems in a saveable state, try and do a quicksave. This is a bit dodgy
            // as the player could be ANYWHERE doing ANYTHING (a sub-menu, interacting with an NPC/computer etc.)
            // but it seems to work so far, and the alternative is the player losing their progress as the app is likely
            // to be destroyed pretty quickly when it goes out of focus due to memory usage.
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                if( world_generator &&
                    world_generator->active_world &&
                    g && g->uquit == QUIT_NO &&
                    get_option<bool>( "ANDROID_QUICKSAVE" ) &&
                    !std::uncaught_exceptions() ) {
                    g->quicksave();
                }
                break;
            // SDL sends a pixel size changed event whenever the screen rotates orientation
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                WindowWidth = ev.window.data1;
                WindowHeight = ev.window.data2;
                SDL_Delay( 500 );
                SDL_GetWindowSurface( window.get() );
                refresh_display();
                needupdate = true;
                break;
#endif
            case SDL_EVENT_WINDOW_SHOWN:
            case SDL_EVENT_WINDOW_MINIMIZED:
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                break;
            case SDL_EVENT_WINDOW_EXPOSED:
                needupdate = true;
                break;
            case SDL_EVENT_WINDOW_RESTORED:
#if defined(__ANDROID__)
                needs_sdl_surface_visibility_refresh = true;
                if( android_is_hardware_keyboard_available() ) {
                    SDL_StopTextInput( ::window.get() );
                    SDL_StartTextInput( ::window.get() );
                }
#endif
                break;
            case SDL_EVENT_WINDOW_RESIZED:
                resize_dims = point( ev.window.data1, ev.window.data2 );
                break;
            case SDL_EVENT_RENDER_TARGETS_RESET:
                render_target_reset = true;
                break;
            case SDL_EVENT_KEY_DOWN: {
#if defined(__ANDROID__)
                // Toggle virtual keyboard with Android back button. For some reason I get double inputs, so ignore everything once it's already down.
                if( ev.key.key == SDLK_AC_BACK && ac_back_down_time == 0 ) {
                    ac_back_down_time = ticks;
                    quick_shortcuts_toggle_handled = false;
                }
#endif
                is_repeat = ev.key.repeat;
                //hide mouse cursor on keyboard input
                if( get_option<std::string>( "HIDE_CURSOR" ) != "show" && SDL_CursorVisible() ) {
                    SDL_HideCursor();
                }
                const int lc = sdl_keysym_to_curses( ev.key.key, ev.key.mod );
                if( lc <= 0 ) {
                    if( ev.key.key >= SDLK_KP_1 && ev.key.key <= SDLK_KP_0 ) {
                        last_input = input_event( ev.key.key - SDLK_KP_1 + NUMPAD_1, input_event_t::keyboard );
                    } else {
                        // a key we don't know in curses and won't handle.
                        break;
                    }
                } else if( add_alt_code( lc ) ) {
                    // key was handled
                } else {
                    last_input = input_event( lc, input_event_t::keyboard );
#if defined(__ANDROID__)
                    if( !android_is_hardware_keyboard_available() ) {
                        if( !is_string_input( touch_input_context ) && !touch_input_context.allow_text_entry ) {
                            if( get_option<bool>( "ANDROID_AUTO_KEYBOARD" ) ) {
                                SDL_StopTextInput( ::window.get() );
                            }

                            // add a quick shortcut
                            if( !last_input.text.empty() || !inp_mngr.get_keyname( lc, input_event_t::keyboard ).empty() ) {
                                qsl.remove( last_input );
                                add_quick_shortcut( qsl, last_input, false, true );
                                refresh_display();
                            }
                        } else if( lc == '\n' || lc == KEY_ESCAPE ) {
                            if( get_option<bool>( "ANDROID_AUTO_KEYBOARD" ) ) {
                                SDL_StopTextInput( ::window.get() );
                            }
                        }
                    }
#endif
                }
            }
            break;
            case SDL_EVENT_KEY_UP: {
#if defined(__ANDROID__)
                // Toggle virtual keyboard with Android back button
                if( ev.key.key == SDLK_AC_BACK ) {
                    if( ticks - ac_back_down_time <= static_cast<uint32_t>
                        ( get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) {
                        if( SDL_TextInputActive( ::window.get() ) ) {
                            SDL_StopTextInput( ::window.get() );
                        } else {
                            SDL_StartTextInput( ::window.get() );
                        }
                    }
                    ac_back_down_time = 0;
                }
#endif
                is_repeat = ev.key.repeat;
                if( ev.key.key == SDLK_LALT || ev.key.key == SDLK_RALT ) {
                    int code = end_alt_code();
                    if( code ) {
                        last_input = input_event( code, input_event_t::keyboard );
                        last_input.text = utf32_to_utf8( code );
                    }
                }
            }
            break;
            case SDL_EVENT_TEXT_INPUT:
                if( !add_alt_code( *ev.text.text ) ) {
                    if( strlen( ev.text.text ) > 0 ) {
                        const unsigned lc = UTF8_getch( ev.text.text );
                        last_input = input_event( lc, input_event_t::keyboard );
#if defined(SDL_PLATFORM_ANDROID)
                        if( !android_is_hardware_keyboard_available() ) {
                            if( !is_string_input( touch_input_context ) && !touch_input_context.allow_text_entry ) {
                                if( get_option<bool>( "ANDROID_AUTO_KEYBOARD" ) ) {
                                    SDL_StopTextInput( ::window.get() );
                                }

                                quick_shortcuts_t &qsl = quick_shortcuts_map[get_quick_shortcut_name(
                                                             touch_input_context.get_category() )];
                                qsl.remove( last_input );
                                add_quick_shortcut( qsl, last_input, false, true );
                                refresh_display();
                            } else if( lc == '\n' || lc == KEY_ESCAPE ) {
                                if( get_option<bool>( "ANDROID_AUTO_KEYBOARD" ) ) {
                                    SDL_StopTextInput( ::window.get() );
                                }
                            }
                        }
#endif
                    } else {
                        // no key pressed in this event
                        last_input = input_event();
                        last_input.type = input_event_t::keyboard;
                    }
                    last_input.text = ev.text.text;
                    text_refresh = true;
                }
                break;
            case SDL_EVENT_TEXT_EDITING: {
                if( strlen( ev.edit.text ) > 0 ) {
                    const unsigned lc = UTF8_getch( ev.edit.text );
                    last_input = input_event( lc, input_event_t::keyboard );
                } else {
                    // no key pressed in this event
                    last_input = input_event();
                    last_input.type = input_event_t::keyboard;
                }
                last_input.edit = ev.edit.text;
                last_input.edit_refresh = true;
                text_refresh = true;
            }
            break;
            case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
                last_input = input_event( ev.jbutton.button, input_event_t::keyboard );
                break;
            case SDL_EVENT_JOYSTICK_AXIS_MOTION:
                // on gamepads, the axes are the analog sticks
                // TODO: somehow get the "digipad" values from the axes
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if( get_option<std::string>( "HIDE_CURSOR" ) == "show" ||
                    get_option<std::string>( "HIDE_CURSOR" ) == "hidekb" ) {
                    if( !SDL_CursorVisible() ) {
                        SDL_ShowCursor();
                    }

                    // Only monitor motion when cursor is visible
                    last_input = input_event( MOUSE_MOVE, input_event_t::mouse );
                }
                break;

            case SDL_EVENT_MOUSE_BUTTON_UP:
                switch( ev.button.button ) {
                    case SDL_BUTTON_LEFT:
                        last_input = input_event( MOUSE_BUTTON_LEFT, input_event_t::mouse );
                        break;
                    case SDL_BUTTON_RIGHT:
                        last_input = input_event( MOUSE_BUTTON_RIGHT, input_event_t::mouse );
                        break;
                }
                break;

            case SDL_EVENT_MOUSE_WHEEL:
                if( ev.wheel.y > 0 ) {
                    last_input = input_event( SCROLLWHEEL_UP, input_event_t::mouse );
                } else if( ev.wheel.y < 0 ) {
                    last_input = input_event( SCROLLWHEEL_DOWN, input_event_t::mouse );
                }
                break;

#if defined(__ANDROID__)
            case SDL_EVENT_FINGER_MOTION:
                if( ev.tfinger.fingerID == 1 ) {
                    if( !is_quick_shortcut_touch ) {
                        update_finger_repeat_delay();
                    }
                    needupdate = true; // ensure virtual joystick and quick shortcuts redraw as we interact
                    finger_curr_x = ev.tfinger.x * WindowWidth;
                    finger_curr_y = ev.tfinger.y * WindowHeight;

                    if( is_radial_touch && radial_open ) {
                        radial_update_selection( finger_curr_x, finger_curr_y );
                    }
                    if( is_action_bar_touch ) {
                        action_bar_on_motion( finger_curr_x, finger_curr_y );
                    }

                    if( get_option<bool>( "ANDROID_VIRTUAL_JOYSTICK_FOLLOW" ) && !is_two_finger_touch ) {
                        // If we've moved too far from joystick center, offset joystick center automatically
                        float delta_x = finger_curr_x - finger_down_x;
                        float delta_y = finger_curr_y - finger_down_y;
                        float dist = std::sqrt( delta_x * delta_x + delta_y * delta_y );
                        float max_dist = ( get_option<float>( "ANDROID_DEADZONE_RANGE" ) +
                                           get_option<float>( "ANDROID_REPEAT_DELAY_RANGE" ) ) * std::max( WindowWidth, WindowHeight );
                        if( dist > max_dist ) {
                            float delta_ratio = ( dist / max_dist ) - 1.0f;
                            finger_down_x += delta_x * delta_ratio;
                            finger_down_y += delta_y * delta_ratio;
                        }
                    }

                } else if( ev.tfinger.fingerID == 2 ) {
                    second_finger_curr_x = ev.tfinger.x * WindowWidth;
                    second_finger_curr_y = ev.tfinger.y * WindowHeight;
                }
                break;
            case SDL_EVENT_FINGER_DOWN:
                if( ev.tfinger.fingerID == 1 ) {
                    finger_down_x = finger_curr_x = ev.tfinger.x * WindowWidth;
                    finger_down_y = finger_curr_y = ev.tfinger.y * WindowHeight;
                    finger_down_time = ticks;
                    finger_repeat_time = 0;
                    // while the action bar's MORE menu is open it is modal and gets every touch
                    is_action_bar_touch = action_bar_menu_is_open() &&
                                          action_bar_touch_begins( finger_down_x, finger_down_y );
                    is_radial_touch = !is_action_bar_touch && radial_touch_begins( finger_down_x, finger_down_y );
                    if( !is_action_bar_touch && !is_radial_touch ) {
                        is_action_bar_touch = action_bar_touch_begins( finger_down_x, finger_down_y );
                    }
                    is_quick_shortcut_touch = !is_action_bar_touch && !is_radial_touch &&
                                              get_quick_shortcut_under_finger() != nullptr;
                    if( !is_quick_shortcut_touch && !is_radial_touch && !is_action_bar_touch ) {
                        update_finger_repeat_delay();
                    }
                    needupdate = true; // ensure virtual joystick and quick shortcuts redraw as we interact
                } else if( ev.tfinger.fingerID == 2 ) {
                    if( !is_quick_shortcut_touch && !is_radial_touch && !is_action_bar_touch ) {
                        second_finger_down_x = second_finger_curr_x = ev.tfinger.x * WindowWidth;
                        second_finger_down_y = second_finger_curr_y = ev.tfinger.y * WindowHeight;
                        is_two_finger_touch = true;
                    }
                }
                break;
            case SDL_EVENT_FINGER_UP:
                if( ev.tfinger.fingerID == 1 ) {
                    finger_curr_x = ev.tfinger.x * WindowWidth;
                    finger_curr_y = ev.tfinger.y * WindowHeight;
                    if( is_action_bar_touch ) {
                        action_bar_on_release( finger_curr_x, finger_curr_y );
                    } else if( is_radial_touch ) {
                        radial_on_release();
                    } else if( is_quick_shortcut_touch ) {
                        input_event *quick_shortcut = get_quick_shortcut_under_finger();
                        if( quick_shortcut ) {
                            last_input = *quick_shortcut;
                            if( get_option<bool>( "ANDROID_SHORTCUT_MOVE_FRONT" ) ) {
                                quick_shortcuts_t &qsl = quick_shortcuts_map[get_quick_shortcut_name(
                                                             touch_input_context.get_category() )];
                                reorder_quick_shortcut( qsl, quick_shortcut->get_first_input(), false );
                            }
                            quick_shortcut->shortcut_last_used_action_counter = g->get_user_action_counter();
                        } else {
                            // Get the quick shortcut that was originally touched
                            quick_shortcut = get_quick_shortcut_under_finger( true );
                            if( quick_shortcut &&
                                ticks - finger_down_time <= static_cast<Uint64>( get_option<int>( "ANDROID_INITIAL_DELAY" ) )
                                &&
                                finger_curr_y < finger_down_y &&
                                finger_down_y - finger_curr_y > std::abs( finger_down_x - finger_curr_x ) ) {
                                // a flick up was detected, remove the quick shortcut!
                                quick_shortcuts_t &qsl = quick_shortcuts_map[get_quick_shortcut_name(
                                                             touch_input_context.get_category() )];
                                qsl.remove( *quick_shortcut );
                            }
                        }
                    } else {
                        if( is_two_finger_touch ) {
                            // handle zoom in/out
                            if( is_default_mode ) {
                                float x1 = ( finger_curr_x - finger_down_x );
                                float y1 = ( finger_curr_y - finger_down_y );
                                float d1 = std::sqrt( x1 * x1 + y1 * y1 );

                                float x2 = ( second_finger_curr_x - second_finger_down_x );
                                float y2 = ( second_finger_curr_y - second_finger_down_y );
                                float d2 = std::sqrt( x2 * x2 + y2 * y2 );

                                float longest_window_edge = std::max( WindowWidth, WindowHeight );

                                if( std::max( d1, d2 ) < get_option<float>( "ANDROID_DEADZONE_RANGE" ) * longest_window_edge ) {
                                    last_input = input_event( get_key_event_from_string(
                                                                  get_option<std::string>( "ANDROID_2_TAP_KEY" ) ), input_event_t::keyboard );
                                } else {
                                    float dot = ( x1 * x2 + y1 * y2 ) / ( d1 * d2 ); // dot product of two finger vectors, -1 to +1
                                    if( dot > 0.0f ) { // both fingers mostly heading in same direction, check for double-finger swipe gesture
                                        float dratio = d1 / d2;
                                        const float dist_ratio = 0.3f;
                                        if( dratio > dist_ratio &&
                                            dratio < ( 1.0f /
                                                       dist_ratio ) ) { // both fingers moved roughly the same distance, so it's a double-finger swipe!
                                            float xavg = 0.5f * ( x1 + x2 );
                                            float yavg = 0.5f * ( y1 + y2 );
                                            if( xavg > 0 && xavg > std::abs( yavg ) ) {
                                                last_input = input_event( get_key_event_from_string(
                                                                              get_option<std::string>( "ANDROID_2_SWIPE_LEFT_KEY" ) ), input_event_t::keyboard );
                                            } else if( xavg < 0 && -xavg > std::abs( yavg ) ) {
                                                last_input = input_event( get_key_event_from_string(
                                                                              get_option<std::string>( "ANDROID_2_SWIPE_RIGHT_KEY" ) ), input_event_t::keyboard );
                                            } else if( yavg > 0 && yavg > std::abs( xavg ) ) {
                                                last_input = input_event( get_key_event_from_string(
                                                                              get_option<std::string>( "ANDROID_2_SWIPE_DOWN_KEY" ) ), input_event_t::keyboard );
                                            } else {
                                                last_input = input_event( get_key_event_from_string(
                                                                              get_option<std::string>( "ANDROID_2_SWIPE_UP_KEY" ) ), input_event_t::keyboard );
                                            }
                                        }
                                    } else {
                                        // both fingers heading in opposite direction, check for zoom gesture
                                        float down_x = finger_down_x - second_finger_down_x;
                                        float down_y = finger_down_y - second_finger_down_y;
                                        float down_dist = std::sqrt( down_x * down_x + down_y * down_y );

                                        float curr_x = finger_curr_x - second_finger_curr_x;
                                        float curr_y = finger_curr_y - second_finger_curr_y;
                                        float curr_dist = std::sqrt( curr_x * curr_x + curr_y * curr_y );

                                        const float zoom_ratio = 0.9f;
                                        if( curr_dist < down_dist * zoom_ratio ) {
                                            last_input = input_event( get_key_event_from_string(
                                                                          get_option<std::string>( "ANDROID_PINCH_IN_KEY" ) ), input_event_t::keyboard );
                                        } else if( curr_dist > down_dist / zoom_ratio ) {
                                            last_input = input_event( get_key_event_from_string(
                                                                          get_option<std::string>( "ANDROID_PINCH_OUT_KEY" ) ), input_event_t::keyboard );
                                        }
                                    }
                                }
                            }
                        } else if( ticks - finger_down_time <= static_cast<Uint64>(
                                       get_option<int>( "ANDROID_INITIAL_DELAY" ) ) ) {
                            handle_finger_input( ticks );
                        }
                    }
                    second_finger_down_x = second_finger_curr_x = finger_down_x = finger_curr_x = -1.0f;
                    second_finger_down_y = second_finger_curr_y = finger_down_y = finger_curr_y = -1.0f;
                    is_two_finger_touch = false;
                    finger_down_time = 0;
                    finger_repeat_time = 0;
                    is_radial_touch = false;
                    is_action_bar_touch = false;
                    needupdate = true; // ensure virtual joystick and quick shortcuts are updated properly
                    refresh_display(); // as above, but actually redraw it now as well
                } else if( ev.tfinger.fingerID == 2 ) {
                    if( is_two_finger_touch ) {
                        // on second finger release, just remember the x/y position so we can calculate delta once first finger is done
                        // is_two_finger_touch will be reset when first finger lifts (see above)
                        second_finger_curr_x = ev.tfinger.x * WindowWidth;
                        second_finger_curr_y = ev.tfinger.y * WindowHeight;
                    }
                }

                break;
#endif

            case SDL_EVENT_QUIT:
                quit = true;
                break;
        }
        if( text_refresh && !is_repeat ) {
            break;
        }
    }
    bool resized = false;
    if( resize_dims.has_value() ) {
        restore_on_out_of_scope<input_event> prev_last_input( last_input );
        needupdate = resized = handle_resize( resize_dims.value().x, resize_dims.value().y );
    }
    // resizing already reinitializes the render target
    if( !resized && render_target_reset ) {
        throwErrorIf( !SetupRenderTarget(), "SetupRenderTarget failed" );
        reinitialize_framebuffer( true );
        needupdate = true;
        restore_on_out_of_scope<input_event> prev_last_input( last_input );
        // FIXME: SDL_RENDER_TARGETS_RESET only seems to be fired after the first redraw
        // when restoring the window after system sleep, rather than immediately
        // on focus gain. This seems to mess up the first redraw and
        // causes black screen that lasts ~0.5 seconds before the screen
        // contents are redrawn in the following code.
        ui_manager::invalidate( rectangle<point>( point_zero, point( WindowWidth, WindowHeight ) ), false );
        ui_manager::redraw_invalidated();
    }
    if( needupdate ) {
        try_sdl_update();
    }
    if( quit ) {
        exit_handler( 0 );
    }
}

//***********************************
//Pseudo-Curses Functions           *
//***********************************

// Calculates the new width of the window
int projected_window_width()
{
    return get_option<int>( "TERMINAL_X" ) * fontwidth;
}

// Calculates the new height of the window
int projected_window_height()
{
    return get_option<int>( "TERMINAL_Y" ) * fontheight;
}

#if !defined(__ANDROID__)
// Measures scaling factor for high-dpi displays
static std::pair<float, float> get_display_scale( int display_index )
{
    SDL_Window *w = SDL_CreateWindow( "probe", 16, 16,
                                      SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY );
    if( !w ) {
        return std::make_pair( 1.0f, 1.0f );
    }
    SDL_SetWindowPosition( w, SDL_WINDOWPOS_CENTERED_DISPLAY( display_index ),
                           SDL_WINDOWPOS_CENTERED_DISPLAY( display_index ) );

    int lw, lh;
    SDL_GetWindowSize( w, &lw, &lh );
    int pw, ph;
    SDL_GetWindowSizeInPixels( w, &pw, &ph );
    SDL_DestroyWindow( w );

    float scale_w = lw ? static_cast<float>( pw ) / static_cast<float>( lw ) : 1.0f;
    float scale_h = lh ? static_cast<float>( ph ) / static_cast<float>( lh ) : 1.0f;
    return std::make_pair( scale_w, scale_h );
}
#endif

static void init_term_size_and_scaling_factor()
{
    scaling_factor = 1;
    point terminal( get_option<int>( "TERMINAL_X" ), get_option<int>( "TERMINAL_Y" ) );

#if !defined(__ANDROID__)

    if( get_option<std::string>( "SCALING_FACTOR" ) == "2" ) {
        scaling_factor = 2;
    } else if( get_option<std::string>( "SCALING_FACTOR" ) == "4" ) {
        scaling_factor = 4;
    }

    if( scaling_factor > 1 ) {

        int max_width, max_height;

        const int current_display_idx = std::stoi( get_option<std::string>( "DISPLAY" ) );
        int display_count = 0;
        SDL_DisplayID *display_list = SDL_GetDisplays( &display_count );
        const SDL_DisplayID current_display_id = ( display_list && current_display_idx < display_count )
                ? display_list[current_display_idx]
                : SDL_GetPrimaryDisplay();
        SDL_free( display_list );

        const SDL_DisplayMode *current_display = SDL_GetDesktopDisplayMode( current_display_id );

        if( current_display ) {
            if( get_option<std::string>( "FULLSCREEN" ) == "no" ) {

                // Make a maximized test window to determine maximum windowed size
                SDL_Window_Ptr test_window;
                test_window.reset( SDL_CreateWindow( "test_window",
                                                     FULL_SCREEN_WIDTH * fontwidth,
                                                     FULL_SCREEN_HEIGHT * fontheight,
                                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_MAXIMIZED
                                                   ) );
                SDL_SetWindowPosition( test_window.get(),
                                       SDL_WINDOWPOS_CENTERED_DISPLAY( current_display_idx ),
                                       SDL_WINDOWPOS_CENTERED_DISPLAY( current_display_idx ) );

                SDL_GetWindowSizeInPixels( test_window.get(), &max_width, &max_height );

                // If the video subsystem isn't reset the test window messes things up later
                test_window.reset();
                SDL_QuitSubSystem( SDL_INIT_VIDEO );
                SDL_InitSubSystem( SDL_INIT_VIDEO );

            } else {
                // For fullscreen or window borderless maximum size is the display size
                auto [ dpi_scale_w, dpi_scale_h ] = get_display_scale( current_display_idx );
                max_width = static_cast<int>( dpi_scale_w * current_display->w );
                max_height = static_cast<int>( dpi_scale_h * current_display->h );
            }
        } else {
            dbg( DL::Warn ) << "Failed to get current Display Mode, assuming infinite display size.";
            max_width = INT_MAX;
            max_height = INT_MAX;
        }

        if( terminal.x * fontwidth > max_width ||
            FULL_SCREEN_WIDTH * fontwidth * scaling_factor > max_width ) {
            if( FULL_SCREEN_WIDTH * fontwidth * scaling_factor > max_width ) {
                dbg( DL::Warn ) << "SCALING_FACTOR set too high for display size, resetting to 1";
                scaling_factor = 1;
                terminal.x = max_width / fontwidth;
                terminal.y = max_height / fontheight;
                get_options().get_option( "SCALING_FACTOR" ).setValue( "1" );
            } else {
                terminal.x = max_width / fontwidth;
            }
        }

        if( terminal.y * fontheight > max_height ||
            FULL_SCREEN_HEIGHT * fontheight * scaling_factor > max_height ) {
            if( FULL_SCREEN_HEIGHT * fontheight * scaling_factor > max_height ) {
                dbg( DL::Warn ) << "SCALING_FACTOR set too high for display size, resetting to 1";
                scaling_factor = 1;
                terminal.x = max_width / fontwidth;
                terminal.y = max_height / fontheight;
                get_options().get_option( "SCALING_FACTOR" ).setValue( "1" );
            } else {
                terminal.y = max_height / fontheight;
            }
        }

        terminal.x -= terminal.x % scaling_factor;
        terminal.y -= terminal.y % scaling_factor;

        terminal.x = std::max( FULL_SCREEN_WIDTH * scaling_factor, terminal.x );
        terminal.y = std::max( FULL_SCREEN_HEIGHT * scaling_factor, terminal.y );

        get_options().get_option( "TERMINAL_X" ).setValue(
            std::max( FULL_SCREEN_WIDTH * scaling_factor, terminal.x ) );
        get_options().get_option( "TERMINAL_Y" ).setValue(
            std::max( FULL_SCREEN_HEIGHT * scaling_factor, terminal.y ) );

        get_options().save();
    }

#endif //__ANDROID__

    TERMINAL_WIDTH = terminal.x / scaling_factor;
    TERMINAL_HEIGHT = terminal.y / scaling_factor;
}

//Basic Init, create the font, backbuffer, etc
void catacurses::init_interface()
{
    last_input = input_event();
    inputdelay = -1;

    InitSDL();

    get_options().init();
    get_options().load();
    get_options().save();

    font_loader fl;
    fl.load();
    fl.fontwidth = get_option<int>( "FONT_WIDTH" );
    fl.fontheight = get_option<int>( "FONT_HEIGHT" );
    fl.fontsize = get_option<int>( "FONT_SIZE" );
    fl.fontblending = get_option<bool>( "FONT_BLENDING" );
    fl.map_fontsize = get_option<int>( "MAP_FONT_SIZE" );
    fl.map_fontwidth = get_option<int>( "MAP_FONT_WIDTH" );
    fl.map_fontheight = get_option<int>( "MAP_FONT_HEIGHT" );
    fl.overmap_fontsize = get_option<int>( "OVERMAP_FONT_SIZE" );
    fl.overmap_fontwidth = get_option<int>( "OVERMAP_FONT_WIDTH" );
    fl.overmap_fontheight = get_option<int>( "OVERMAP_FONT_HEIGHT" );
    ::fontwidth = fl.fontwidth;
    ::fontheight = fl.fontheight;

    init_term_size_and_scaling_factor();

    WinCreate();

    dbg( DL::Info ) << "Initializing SDL Tiles context";
    tilecontext = std::make_shared<cata_tiles>( renderer, geometry );
    const auto tilesName = get_option<std::string>( "TILES" );
    const auto omTilesName = get_option<std::string>( "OVERMAP_TILES" );
    try {
        std::vector<mod_id> dummy;
        tilecontext->load_tileset(
            tilesName,
            dummy,
            /*precheck=*/true,
            /*force=*/false,
            /*pump_events=*/true
        );
    } catch( const std::exception &err ) {
        dbg( DL::Error ) << "failed to check for tileset: " << err.what();
        // use_tiles is the cached value of the USE_TILES option.
        // most (all?) code refers to this to see if cata_tiles should be used.
        // Setting it to false disables this from getting used.
        use_tiles = false;
    }
    if( tilesName == omTilesName ) {
        overmap_tilecontext = tilecontext;
    } else {
        try {
            overmap_tilecontext = std::make_shared<cata_tiles>( renderer, geometry );
            std::vector<mod_id> dummy;
            overmap_tilecontext->load_tileset(
                omTilesName,
                dummy,
                /*precheck=*/true,
                /*force=*/false,
                /*pump_events=*/true
            );
        } catch( const std::exception &err ) {
            dbg( DL::Error ) << "failed to check for overmap tileset: " << err.what();
            // use_tiles is the cached value of the USE_TILES option.
            // most (all?) code refers to this to see if cata_tiles should be used.
            // Setting it to false disables this from getting used.
            use_tiles = false;
        }
    }
    color_loader<SDL_Color>().load( windowsPalette );
    init_colors();

    // initialize sound set
    load_soundset();

    try {
        font = std::make_unique<FontFallbackList>( renderer, format, fl.fontwidth, fl.fontheight,
                windowsPalette, fl.typeface, fl.fontsize, fl.fontblending );
        map_font = std::make_unique<FontFallbackList>( renderer, format, fl.map_fontwidth,
                   fl.map_fontheight,
                   windowsPalette, fl.map_typeface, fl.map_fontsize, fl.fontblending );
        overmap_font = std::make_unique<FontFallbackList>( renderer, format, fl.overmap_fontwidth,
                       fl.overmap_fontheight,
                       windowsPalette, fl.overmap_typeface, fl.overmap_fontsize, fl.fontblending );
    } catch( std::exception &e ) {
        font.reset();
        map_font.reset();
        overmap_font.reset();
        throw;
    }

    stdscr = newwin( get_terminal_height(), get_terminal_width(), point_zero );
    //newwin calls `new WINDOW`, and that will throw, but not return nullptr.

#if defined(__ANDROID__)
    // Make sure we initialize preview_terminal_width/height to sensible values
    preview_terminal_width = TERMINAL_WIDTH * fontwidth;
    preview_terminal_height = TERMINAL_HEIGHT * fontheight;
#endif
}

// This is supposed to be called from init.cpp, and only from there.
void load_tileset()
{
    if( !tilecontext || !use_tiles ) {
        return;
    }
    const auto tilesName = get_option<std::string>( "TILES" );
    const auto omTilesName = get_option<std::string>( "OVERMAP_TILES" );
    tilecontext->load_tileset(
        tilesName,
        world_generator->active_world->info->active_mod_order,
        /*precheck=*/false,
        /*force=*/false,
        /*pump_events=*/true
    );
    tilecontext->do_tile_loading_report( []( const std::string & str ) {
        DebugLog( DL::Info, DC::Main ) << str;
    } );

    if( tilesName == omTilesName ) {
        overmap_tilecontext = tilecontext;
    } else {
        if( overmap_tilecontext ) {
            overmap_tilecontext = std::make_shared<cata_tiles>( renderer, geometry );
            overmap_tilecontext->load_tileset(
                omTilesName,
                world_generator->active_world->info->active_mod_order,
                /*precheck=*/false,
                /*force=*/false,
                /*pump_events=*/true
            );
            overmap_tilecontext->do_tile_loading_report( []( const std::string & str ) {
                DebugLog( DL::Info, DC::Main ) << str;
            } );
        }
    }
}

//Ends the terminal, destroy everything
void catacurses::endwin()
{
    tilecontext.reset();
    overmap_tilecontext.reset();
    font.reset();
    map_font.reset();
    overmap_font.reset();
    WinDestroy();
}

template<>
SDL_Color color_loader<SDL_Color>::from_rgb( const int r, const int g, const int b )
{
    SDL_Color result;
    result.b = b;       //Blue
    result.g = g;       //Green
    result.r = r;       //Red
    result.a = 0xFF;    // Opaque
    return result;
}

void input_manager::set_timeout( const int t )
{
    input_timeout = t;
    inputdelay = t;
}

void input_manager::pump_events()
{
    if( test_mode ) {
        return;
    }

    // Handle all events, but ignore any keypress
    CheckMessages();

    last_input = input_event();
    previously_pressed_key = 0;
}

// This is how we're actually going to handle input events, SDL getch
// is simply a wrapper around this.
input_event input_manager::get_input_event()
{
    ZoneScopedN( "sdl_input_get_input_event" );
    previously_pressed_key = 0;

    // standards note: getch is sometimes required to call refresh
    // see, e.g., http://linux.die.net/man/3/getch
    // so although it's non-obvious, that refresh() call (and maybe InvalidateRect?) IS supposed to be there
    // however, the refresh call has not effect when nothing has been drawn, so
    // we can skip it if `needupdate` is false to improve performance during mouse
    // move events.
    if( needupdate ) {
        ZoneScopedN( "sdl_input_wrefresh" );
        wrefresh( catacurses::stdscr );
    }

    if( inputdelay < 0 ) {
        ZoneScopedN( "sdl_input_wait_blocking" );
        do {
            CheckMessages();
            if( last_input.type != input_event_t::error ) {
                break;
            }
            SDL_Delay( 1 );
        } while( last_input.type == input_event_t::error );
    } else if( inputdelay > 0 ) {
        ZoneScopedN( "sdl_input_wait_timed" );
        Uint64 starttime = SDL_GetTicks();
        Uint64 endtime = 0;
        bool timedout = false;
        do {
            CheckMessages();
            endtime = SDL_GetTicks();
            if( last_input.type != input_event_t::error ) {
                break;
            }
            SDL_Delay( 1 );
            timedout = endtime >= starttime + inputdelay;
            if( timedout ) {
                last_input.type = input_event_t::timeout;
            }
        } while( !timedout );
    } else {
        ZoneScopedN( "sdl_input_poll_once" );
        CheckMessages();
    }

    if( last_input.type == input_event_t::mouse ) {
        float mx, my;
        SDL_GetMouseState( &mx, &my );
        last_input.mouse_pos.x = static_cast<int>( mx );
        last_input.mouse_pos.y = static_cast<int>( my );
    } else if( last_input.type == input_event_t::keyboard ) {
        previously_pressed_key = last_input.get_first_input();
#if defined(__ANDROID__)
        android_vibrate();
#endif
    }
#if defined(__ANDROID__)
    else if( last_input.type == input_event_t::gamepad ) {
        android_vibrate();
    }
#endif

    return last_input;
}

bool gamepad_available()
{
    return joystick != nullptr;
}

void rescale_tileset( float size )
{
    tilecontext->set_draw_scale( size );
}

static window_dimensions get_window_dimensions( const catacurses::window &win,
        point pos, point size )
{
    window_dimensions dim;
    if( use_tiles && g && win == g->w_terrain ) {
        // tiles might have different dimensions than standard font
        dim.scaled_font_size.x = tilecontext->get_tile_width();
        dim.scaled_font_size.y = tilecontext->get_tile_height();
    } else if( map_font && g && win == g->w_terrain ) {
        // map font (if any) might differ from standard font
        dim.scaled_font_size.x = map_font->width;
        dim.scaled_font_size.y = map_font->height;
    } else if( overmap_font && g && win == g->w_overmap ) {
        if( use_tiles && use_tiles_overmap ) {
            // tiles might have different dimensions than standard font
            dim.scaled_font_size.x = overmap_tilecontext->get_tile_width();
            dim.scaled_font_size.y = overmap_tilecontext->get_tile_height();
        } else {
            dim.scaled_font_size.x = overmap_font->width;
            dim.scaled_font_size.y = overmap_font->height;
        }
    } else {
        dim.scaled_font_size.x = fontwidth;
        dim.scaled_font_size.y = fontheight;
    }

    // multiplied by the user's specified scaling factor regardless of whether tiles are in use
    dim.scaled_font_size *= get_scaling_factor();

    if( win ) {
        cata_cursesport::WINDOW *const pwin = win.get<cata_cursesport::WINDOW>();
        dim.window_pos_cell = pwin->pos;
        dim.window_size_cell.x = pwin->width;
        dim.window_size_cell.y = pwin->height;
    } else {
        dim.window_pos_cell = pos;
        dim.window_size_cell = size;
    }

    // the window position is *always* in standard font dimensions!
    dim.window_pos_pixel = point( dim.window_pos_cell.x * fontwidth,
                                  dim.window_pos_cell.y * fontheight );
    // But the size of the window is in the font dimensions of the window.
    dim.window_size_pixel.x = dim.window_size_cell.x * dim.scaled_font_size.x;
    dim.window_size_pixel.y = dim.window_size_cell.y * dim.scaled_font_size.y;

    return dim;
}

window_dimensions get_window_dimensions( const catacurses::window &win )
{
    return get_window_dimensions( win, point_zero, point_zero );
}

window_dimensions get_window_dimensions( point pos, point size )
{
    return get_window_dimensions( {}, pos, size );
}

auto get_sdl_display_buffer_size() -> point
{
    if( !display_buffer ) { return point_zero; }

    auto width = 0.0f;
    auto height = 0.0f;

    if( !SDL_GetTextureSize( display_buffer.get(), &width, &height ) ) {
        return point_zero;
    }
    return point( width, height );
}

auto get_sdl_window_size() -> point
{
    return point( std::max( 1, WindowWidth / scaling_factor ),
                  std::max( 1, WindowHeight / scaling_factor ) );
}

auto get_sdl_font_size() -> point
{
    return point( fontwidth, fontheight );
}

void clear_sdl_display_buffer()
{
    if( !renderer || !display_buffer ) { return; }

    SetRenderTarget( renderer, display_buffer );
    ClearScreen();
}

void clear_sdl_display_buffer_before_redraw()
{
    clear_display_buffer_before_redraw = true;
    reinitialize_framebuffer( true );
}

std::optional<tripoint_bub_ms> input_context::get_coordinates( const catacurses::window
        &capture_win_ )
{
    if( !coordinate_input_received ) {
        return std::nullopt;
    }

    const catacurses::window &capture_win = capture_win_ ? capture_win_ : g->w_terrain;
    const window_dimensions dim = get_window_dimensions( capture_win );

    const int &fw = dim.scaled_font_size.x;
    const int &fh = dim.scaled_font_size.y;
    point win_min = dim.window_pos_pixel;
    point win_size = dim.window_size_pixel;
    const point win_max = win_min + win_size;

    // Translate mouse coordinates to map coordinates based on tile size
    // Check if click is within bounds of the window we care about
    const inclusive_rectangle<point> win_bounds( win_min, win_max );
    if( !win_bounds.contains( coordinate ) ) {
        return std::nullopt;
    }

    point_bub_ms view_offset;
    if( capture_win == g->w_terrain ) {
        view_offset = g->ter_view_p.xy();
    }

    const point screen_pos = coordinate - win_min;
    point_bub_ms p;
    const auto iso = capture_win == g->w_overmap
                     ? use_tiles_overmap && overmap_tilecontext && overmap_tilecontext->tile_iso
                     : tile_iso;
    if( iso && use_tiles ) {
        const float win_mid_x = win_min.x + win_size.x / 2.0f;
        const float win_mid_y = -win_min.y + win_size.y / 2.0f;
        const int screen_col = std::round( ( screen_pos.x - win_mid_x ) / ( fw / 2.0 ) );
        const int screen_row = std::round( ( screen_pos.y - win_mid_y ) / ( fw / 4.0 ) );
        const point_rel_ms selected( ( screen_col - screen_row ) / 2, ( screen_row + screen_col ) / 2 );
        p = view_offset + selected;
    } else {
        const point_rel_ms selected( screen_pos.x / fw, screen_pos.y / fh );
        p = view_offset + selected - dim.window_size_cell / 2;
    }

    return tripoint_bub_ms( p, g->get_levz() );
}

int get_terminal_width()
{
    return TERMINAL_WIDTH;
}

int get_terminal_height()
{
    return TERMINAL_HEIGHT;
}

int get_scaling_factor()
{
    return scaling_factor;
}

static int map_font_width()
{
    if( use_tiles && tilecontext ) {
        return tilecontext->get_tile_width();
    }
    return ( map_font ? map_font.get() : font.get() )->width;
}

static int map_font_height()
{
    if( use_tiles && tilecontext ) {
        return tilecontext->get_tile_height();
    }
    return ( map_font ? map_font.get() : font.get() )->height;
}

static int overmap_font_width()
{
    if( use_tiles && overmap_tilecontext && use_tiles_overmap ) {
        return overmap_tilecontext->get_tile_width();
    }
    return ( overmap_font ? overmap_font.get() : font.get() )->width;
}

static int overmap_font_height()
{
    if( use_tiles && overmap_tilecontext && use_tiles_overmap ) {
        return overmap_tilecontext->get_tile_height();
    }
    return ( overmap_font ? overmap_font.get() : font.get() )->height;
}

void to_map_font_dim_width( int &w )
{
    w = ( w * fontwidth ) / map_font_width();
}

void to_map_font_dim_height( int &h )
{
    h = ( h * fontheight ) / map_font_height();
}

void to_map_font_dimension( int &w, int &h )
{
    to_map_font_dim_width( w );
    to_map_font_dim_height( h );
}

void from_map_font_dimension( int &w, int &h )
{
    w = ( w * map_font_width() + fontwidth - 1 ) / fontwidth;
    h = ( h * map_font_height() + fontheight - 1 ) / fontheight;
}

void to_overmap_font_dimension( int &w, int &h )
{
    w = ( w * fontwidth ) / overmap_font_width();
    h = ( h * fontheight ) / overmap_font_height();
}

bool is_draw_tiles_mode()
{
    return use_tiles;
}

/** Saves a screenshot of the current viewport, as a PNG file, to the given location.
* @param file_path: A full path to the file where the screenshot should be saved.
* @returns `true` if the screenshot generation was successful, `false` otherwise.
*/
bool save_screenshot( const std::string &file_path )
{
    // SDL3: SDL_RenderReadPixels returns a new SDL_Surface* owned by caller.
    auto readback = SDL_Surface_Ptr( SDL_RenderReadPixels( renderer.get(), nullptr ) );
    if( printErrorIf( !readback, "save_screenshot: cannot read data from SDL_Renderer." ) ) {
        return false;
    }

    // Save screenshot as PNG file
    const bool ok = !printErrorIf( !IMG_SavePNG( readback.get(), file_path.c_str() ),
                                   std::string( "save_screenshot: cannot save screenshot file: " +
                                           file_path ).c_str() );
    return ok;
}

void repoint_overmap_tilecontext()
{
    overmap_tilecontext = std::make_shared<cata_tiles>( renderer, geometry );
}
#ifdef _WIN32
HWND getWindowHandle()
{
    return static_cast<HWND>( SDL_GetPointerProperty(
                                  SDL_GetWindowProperties( ::window.get() ),
                                  SDL_PROP_WINDOW_WIN32_HWND_POINTER,
                                  nullptr ) );
}
#endif

const SDL_Renderer_Ptr &get_sdl_renderer()
{
    return renderer;
}

auto set_sdl_renderer( SDL_Renderer_Ptr r ) -> void
{
    renderer = std::move( r );
}

const SDL_Window_Ptr &get_sdl_window()
{
    return window;
}


#endif // TILES

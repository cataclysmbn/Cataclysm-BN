#include "ambient_volume.h"

#include "sounds.h"
#include "weather.h"
#include "wind_noise.h"

auto ambient_volumes::at(const int zlev, const bool is_indoors) const -> short {
    if (zlev < 0) { return underground; }
    return is_indoors ? indoors : outdoors;
}

auto get_ambient_volumes() -> ambient_volumes {
    const auto& weather = get_weather();
    // sound_attn ranges from 0-8, *3 gives us 0 - 24dB outdoors, *6 gives us 0 - 48dB indoors.
    const auto weather_vol = 3 * weather.weather_id->sound_attn;

    // Wind can also heavily attenuate sound.
    // This is a bad estimate based on the volume of wind found by this study
    // https://pubmed.ncbi.nlm.nih.gov/28742424/ Which places volume due to 16 km/h winds at ~85 dB,
    // and volume at 97 km/h at ~120 dB, and OHSA reccommends motorcyclists riding at speeds above
    // 60 km/h to wear hearing protection, as they can be exposed to sounds between 75-90 dB. As a
    // bad but conservative measurment for gameplay purposes, see wind_noise_db. This is not very
    // close to realism at low wind speeds, but we are taking this as an ambient volume below which
    // sounds will be difficult to hear. A proper atmospherics dB calc does not offer enough
    // improvement to gameplay to be worth the processing power.
    const auto wind_volume = wind_noise_db(weather.windspeed);

    return {
        .underground = AMBIENT_VOLUME_UNDERGROUND,
        // Its assumed when indoors that you can atleast somewhat hear the outside weather, even if
        // its quiet. Walls and rooves can effectively amplify the noise of rain and other similar
        // weather, so double it.
        .indoors = static_cast<short>(
            AMBIENT_VOLUME_ABOVEGROUND + dBspl_to_mdBspl(2 * weather_vol)),
        .outdoors = static_cast<short>(
            AMBIENT_VOLUME_ABOVEGROUND + dBspl_to_mdBspl(wind_volume + weather_vol)),
    };
}

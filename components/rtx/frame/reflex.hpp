#pragma once

#include <array>
#include <string_view>
#include <utility>

#include <components/rtx/common/namedenum.hpp>

namespace Rtx
{
    /// Whether NVIDIA Reflex paces the frame: `[RTX] reflex`. The driver holds each frame's input back until the
    /// device can take the frame, so no frame stands in a queue with the player's input in it.
    enum class ReflexMode
    {
        Off,
        On,

        /// `On`, and the device held at its higher clocks where the processor is what a frame waits for.
        Boost,
    };

    /// How a `ReflexMode` is spelled in a setting file: the one list of the names.
    inline constexpr NamedEnum sReflexNames{ std::array{
        std::pair{ ReflexMode::Off, std::string_view("off") },
        std::pair{ ReflexMode::On, std::string_view("on") },
        std::pair{ ReflexMode::Boost, std::string_view("boost") },
    } };

    /// The modes the settings window lists, in its order.
    inline constexpr std::array<ReflexMode, sReflexNames.mNames.size()> sReflexMenu = sReflexNames.values();

    /// What an `[RTX] reflex` that names nothing is read as: the shipped default.
    inline constexpr ReflexMode sReflexUnread = ReflexMode::Off;

    /// What a run whose player asked `asked` runs under: **never without Reflex where frames are generated**, as
    /// NVIDIA's guide asks, since a generated frame holds the real one after it back by half a frame.
    constexpr ReflexMode reflexUnder(const ReflexMode asked, const bool generated)
    {
        return generated && asked == ReflexMode::Off ? ReflexMode::On : asked;
    }
}

#include "Format.h"

#include <glib.h>

namespace Gibson
{
    std::string FormatDate(double seconds, double now)
    {
        g_autoptr(GDateTime) when = g_date_time_new_from_unix_local(static_cast<gint64>(seconds));
        g_autoptr(GDateTime) today = g_date_time_new_from_unix_local(static_cast<gint64>(now));
        if (when == nullptr || today == nullptr)
        {
            return {};
        }
        const bool sameYear = g_date_time_get_year(when) == g_date_time_get_year(today);
        const bool sameDay = sameYear && g_date_time_get_day_of_year(when) == g_date_time_get_day_of_year(today);
        g_autofree char* text = g_date_time_format(when, sameDay ? "Today %H:%M" : sameYear ? "%b %-d, %H:%M" : "%b %-d, %Y");
        return text ? text : "";
    }
}

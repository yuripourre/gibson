#include "GenServices.h"

#include "Format.h"
#include "Generation.h"
#include "LocalApi.h"
#include "Names.h"

#include <gio/gio.h>
#include <glib.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace Gibson
{
    namespace
    {
        constexpr std::string_view ServicePrefix = "SERVICE ";
        constexpr std::string_view NeedsOption = "needs=";
        constexpr std::string_view StopOption = "stop=";
        constexpr int MaxPort = 65535;

        std::string JsonText(const std::map<std::string, JsonValue>& object, const char* key)
        {
            const auto found = object.find(key);
            const std::string* text = found != object.end() ? std::get_if<std::string>(&found->second) : nullptr;
            return text ? *text : std::string();
        }

        double JsonNumberOr(const std::map<std::string, JsonValue>& object, const char* key, double fallback)
        {
            const auto found = object.find(key);
            const double* number = found != object.end() ? std::get_if<double>(&found->second) : nullptr;
            return number && std::isfinite(*number) ? *number : fallback;
        }

        bool JsonFlag(const std::map<std::string, JsonValue>& object, const char* key)
        {
            const auto found = object.find(key);
            const bool* flag = found != object.end() ? std::get_if<bool>(&found->second) : nullptr;
            return flag && *flag;
        }

        std::string Number(double value)
        {
            char text[32];
            std::snprintf(text, sizeof(text), "%.3f", value);
            std::string out = text;
            while (!out.empty() && out.back() == '0')
            {
                out.pop_back();
            }
            if (!out.empty() && out.back() == '.')
            {
                out.pop_back();
            }
            return out;
        }

        std::optional<int> Port(std::string_view text)
        {
            int port = 0;
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), port);
            if (ec != std::errc{} || end != text.data() + text.size() || port < 1 || port > MaxPort)
            {
                return std::nullopt;
            }
            return port;
        }

        std::string NamesJson(const std::vector<std::string>& names)
        {
            std::string out = "[";
            for (size_t i = 0; i < names.size(); ++i)
            {
                out += (i ? "," : "") + JsonString(names[i]);
            }
            return out + "]";
        }

        double Since(const GenServiceRecord& record, double now)
        {
            const double from = record.upAt == 0 ? record.declaredAt : record.downSince > 0 ? record.downSince : record.upAt;
            return std::max(0.0, now - from);
        }
    }

    std::optional<GenServiceDeclaration> ParseGenServiceLine(std::string_view line, std::string& error)
    {
        error.clear();
        if (line.substr(0, ServicePrefix.size()) != ServicePrefix)
        {
            return std::nullopt;
        }
        line.remove_prefix(ServicePrefix.size());
        const auto bad = [&](std::string why) {
            error = "SERVICE line ignored: " + why + " (SERVICE <name> <port> [needs=gpu,...] [stop=<command>])";
            return std::nullopt;
        };
        // The words before stop=, which takes the rest of the line.
        std::string_view stop;
        bool stopGiven = false;
        std::vector<std::string_view> words;
        while (!line.empty())
        {
            const size_t start = line.find_first_not_of(' ');
            if (start == std::string_view::npos)
            {
                break;
            }
            line.remove_prefix(start);
            if (line.substr(0, StopOption.size()) == StopOption)
            {
                stop = line.substr(StopOption.size());
                stopGiven = true;
                break;
            }
            const size_t end = std::min(line.find(' '), line.size());
            words.push_back(line.substr(0, end));
            line.remove_prefix(end);
        }
        if (words.size() < 2)
        {
            return bad("it needs a name and a port");
        }
        GenServiceDeclaration service;
        const std::optional<std::vector<std::string>> name = ParseGenNeeds(words[0]);
        if (!name || name->size() != 1)
        {
            return bad("the name must be 1-32 of a-z, 0-9, dot, dash, underscore");
        }
        service.name = name->front();
        const std::optional<int> port = Port(words[1]);
        if (!port)
        {
            return bad("the port must be 1-65535");
        }
        service.port = *port;
        for (size_t i = 2; i < words.size(); ++i)
        {
            if (words[i].substr(0, NeedsOption.size()) != NeedsOption)
            {
                return bad("unknown option " + std::string(words[i]));
            }
            const std::optional<std::vector<std::string>> needs = ParseGenNeeds(words[i].substr(NeedsOption.size()));
            if (!needs || needs->empty())
            {
                return bad("needs= takes resource names");
            }
            service.needs = MergeGenNeeds(service.needs, *needs);
        }
        if (service.needs.size() > MaxGenNeeds)
        {
            return bad("it may need " + std::to_string(MaxGenNeeds) + " resources at most");
        }
        if (stopGiven)
        {
            while (!stop.empty() && g_ascii_isspace(stop.back()))
            {
                stop.remove_suffix(1);
            }
            if (stop.empty() || stop.size() > MaxGenServiceStopBytes || !g_utf8_validate(stop.data(), static_cast<gssize>(stop.size()), nullptr) ||
                std::any_of(stop.begin(), stop.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20; }))
            {
                return bad("stop= takes a command of at most " + std::to_string(MaxGenServiceStopBytes) + " bytes");
            }
            service.stop = std::string(stop);
        }
        return service;
    }

    GenServiceFate CheckGenService(GenServiceRecord& record, bool answering, double now, const GenServiceTimes& times)
    {
        if (answering)
        {
            if (record.upAt == 0)
            {
                record.upAt = now;
            }
            record.downSince = 0;
            return GenServiceFate::Keep;
        }
        if (record.upAt == 0)
        {
            return now - record.declaredAt >= times.startSeconds ? GenServiceFate::NeverOpened : GenServiceFate::Keep;
        }
        if (record.downSince == 0)
        {
            record.downSince = now;
        }
        return now - record.downSince >= times.graceSeconds ? GenServiceFate::Gone : GenServiceFate::Keep;
    }

    std::string_view GenServiceState(const GenServiceRecord& record)
    {
        return record.upAt == 0 ? "starting" : record.downSince > 0 ? "down" : "up";
    }

    bool GenPortAnswers(int port, int timeoutMs)
    {
        g_autoptr(GSocket) socket = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, nullptr);
        if (socket == nullptr)
        {
            return false;
        }
        g_socket_set_blocking(socket, FALSE);
        g_autoptr(GSocketAddress) address = g_inet_socket_address_new_from_string("127.0.0.1", static_cast<guint>(port));
        g_autoptr(GError) error = nullptr;
        if (g_socket_connect(socket, address, nullptr, &error))
        {
            return true;
        }
        if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_PENDING))
        {
            return false;
        }
        g_clear_error(&error);
        if (!g_socket_condition_timed_wait(socket, G_IO_OUT, static_cast<gint64>(timeoutMs) * 1000, nullptr, &error))
        {
            return false;
        }
        return g_socket_check_connect_result(socket, nullptr);
    }

    std::string EncodeGenServices(const std::vector<GenServiceRecord>& services)
    {
        std::string out;
        for (const GenServiceRecord& record : services)
        {
            out += "{\"name\":" + JsonString(record.service.name) + ",\"port\":" + std::to_string(record.service.port) +
                   ",\"needs\":" + JsonString(JoinGenNeeds(record.service.needs)) + ",\"stop\":" + JsonString(record.service.stop) +
                   ",\"job\":" + JsonString(record.job) + ",\"label\":" + JsonString(record.label) + ",\"peer\":" + JsonString(record.peer) +
                   ",\"pending\":" + (record.pending ? "true" : "false") + ",\"slots\":" + JsonString(EncodeGenSlots(record.slots)) +
                   ",\"declaredAt\":" + Number(record.declaredAt) + ",\"upAt\":" + Number(record.upAt) + "}\n";
        }
        return out;
    }

    std::vector<GenServiceRecord> ParseGenServices(std::string_view text)
    {
        std::vector<GenServiceRecord> services;
        size_t at = 0;
        while (at < text.size() && services.size() < MaxGenServices)
        {
            const size_t end = std::min(text.find('\n', at), text.size());
            const std::string_view line = text.substr(at, end - at);
            at = end + 1;
            const auto object = ParseFlatJson(line);
            if (!object)
            {
                continue;
            }
            // Read back through the line a job would print, so the same rules hold.
            std::string declared = "SERVICE " + JsonText(*object, "name") + " " + Number(JsonNumberOr(*object, "port", 0));
            if (const std::string needs = JsonText(*object, "needs"); !needs.empty())
            {
                declared += " needs=" + needs;
            }
            if (const std::string stop = JsonText(*object, "stop"); !stop.empty())
            {
                declared += " stop=" + stop;
            }
            std::string error;
            const std::optional<GenServiceDeclaration> service = ParseGenServiceLine(declared, error);
            const std::optional<GenSlotMap> slots = ParseGenSlots(JsonText(*object, "slots"));
            if (!service || !slots)
            {
                continue;
            }
            GenServiceRecord record;
            record.service = *service;
            record.job = JsonText(*object, "job");
            if (const std::string label = JsonText(*object, "label"); !label.empty())
            {
                record.label = SanitizeText(label, MaxGenLabelBytes);
            }
            record.peer = JsonText(*object, "peer");
            record.pending = JsonFlag(*object, "pending");
            record.slots = *slots;
            record.declaredAt = JsonNumberOr(*object, "declaredAt", 0);
            record.upAt = JsonNumberOr(*object, "upAt", 0);
            services.erase(std::remove_if(services.begin(), services.end(), [&](const GenServiceRecord& other) { return other.service.name == record.service.name; }),
                services.end());
            services.push_back(std::move(record));
        }
        return services;
    }

    std::string GenServicesJson(const std::vector<GenServiceRecord>& services, double now, int llmPort)
    {
        std::string out = "[";
        for (size_t i = 0; i < services.size(); ++i)
        {
            const GenServiceRecord& record = services[i];
            std::string slots = "{";
            for (const auto& [resource, slot] : record.slots)
            {
                slots += (slots.size() > 1 ? "," : "") + JsonString(resource) + ":" + std::to_string(slot);
            }
            out += std::string(i ? "," : "") + "{\"name\":" + JsonString(record.service.name) + ",\"port\":" + std::to_string(record.service.port) +
                   ",\"state\":" + JsonString(GenServiceState(record)) + ",\"needs\":" + NamesJson(record.service.needs) + ",\"slots\":" + slots + "}" +
                   ",\"job\":" + JsonString(record.job) + ",\"label\":" + JsonString(record.label) +
                   ",\"stop\":" + (record.service.stop.empty() ? "false" : "true") + ",\"since\":" + Number(std::round(Since(record, now))) +
                   ",\"llm\":" + (llmPort > 0 && record.service.port == llmPort ? "true" : "false") + "}";
        }
        return out + "]";
    }

    std::string GenServicesText(const std::vector<GenServiceRecord>& services, double now, int llmPort)
    {
        std::string text;
        for (const GenServiceRecord& record : services)
        {
            const std::string_view state = GenServiceState(record);
            text += (text.empty() ? "" : "\n") + std::string("Service ") + record.service.name + " on port " + std::to_string(record.service.port) + ": " +
                    std::string(state == "starting" ? "starting " : state == "down" ? "not answering " : "up ") + FormatDuration(Since(record, now));
            if (!record.service.needs.empty())
            {
                text += " · " + JoinGenNeeds(record.service.needs);
            }
            if (llmPort > 0 && record.service.port == llmPort)
            {
                text += " · llm-serve's backend";
            }
            if (!record.label.empty())
            {
                text += " · from " + record.label;
            }
        }
        return text;
    }

    Fields EncodeGenStopServiceRequest(const std::string& name)
    {
        return {"GENSTOPSERVICE", name};
    }

    std::optional<std::string> ParseGenStopServiceRequest(const Fields& fields)
    {
        if (fields.size() != 2 || fields[0] != "GENSTOPSERVICE")
        {
            return std::nullopt;
        }
        const std::optional<std::vector<std::string>> name = ParseGenNeeds(fields[1]);
        if (!name || name->size() != 1)
        {
            return std::nullopt;
        }
        return name->front();
    }
}

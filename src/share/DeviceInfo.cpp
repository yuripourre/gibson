#include "DeviceInfo.h"

#include "Names.h"
#include "Net.h"

#include <gio/gio.h>

#include <cctype>
#include <cstdlib>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxBodyBytes = 64 * 1024;
        constexpr size_t MaxFieldBytes = 120;
        constexpr int AskSeconds = 3;
        constexpr uint16_t CastPort = 8008;
        constexpr uint16_t WebPort = 80;

        // `text` fit for a hover card: no control characters, not too long.
        std::string Shown(std::string_view text)
        {
            return SanitizeText(text, MaxFieldBytes) == "?" ? std::string() : SanitizeText(text, MaxFieldBytes);
        }

        // Where the value of `"key":` starts in `json`, past the colon and spaces; npos when absent.
        size_t ValueAt(std::string_view json, std::string_view key)
        {
            const std::string quoted = "\"" + std::string(key) + "\"";
            size_t at = 0;
            while ((at = json.find(quoted, at)) != std::string_view::npos)
            {
                size_t i = at + quoted.size();
                while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i])))
                {
                    ++i;
                }
                if (i < json.size() && json[i] == ':')
                {
                    ++i;
                    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i])))
                    {
                        ++i;
                    }
                    return i;
                }
                at += quoted.size();
            }
            return std::string_view::npos;
        }
    }

    std::string JsonStringField(std::string_view json, std::string_view key)
    {
        size_t i = ValueAt(json, key);
        if (i == std::string_view::npos || i >= json.size() || json[i] != '"')
        {
            return {};
        }
        std::string value;
        for (++i; i < json.size() && json[i] != '"'; ++i)
        {
            if (json[i] == '\\' && i + 1 < json.size())
            {
                ++i;
                const char escaped = json[i];
                value.push_back(escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped == '/' ? '/' : escaped);
                continue;
            }
            value.push_back(json[i]);
        }
        return value;
    }

    std::optional<bool> JsonBoolField(std::string_view json, std::string_view key)
    {
        const size_t i = ValueAt(json, key);
        if (i == std::string_view::npos)
        {
            return std::nullopt;
        }
        if (json.substr(i, 4) == "true")
        {
            return true;
        }
        if (json.substr(i, 5) == "false")
        {
            return false;
        }
        return std::nullopt;
    }

    std::string XmlElement(std::string_view xml, std::string_view tag)
    {
        const std::string open = "<" + std::string(tag) + ">";
        const std::string close = "</" + std::string(tag) + ">";
        const size_t start = xml.find(open);
        if (start == std::string_view::npos)
        {
            return {};
        }
        const size_t from = start + open.size();
        const size_t end = xml.find(close, from);
        if (end == std::string_view::npos)
        {
            return {};
        }
        std::string text(xml.substr(from, end - from));
        for (const auto& [entity, plain] : {std::pair{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}})
        {
            for (size_t at = 0; (at = text.find(entity, at)) != std::string::npos; at += std::string_view(plain).size())
            {
                text.replace(at, std::string_view(entity).size(), plain);
            }
        }
        return text;
    }

    DeviceIdentity IdentityFrom(std::string_view castInfo, std::string_view deviceDescription, std::string_view sonyInterface)
    {
        DeviceIdentity identity;
        identity.label = Shown(JsonStringField(castInfo, "name"));
        const std::string maker = Shown(XmlElement(deviceDescription, "manufacturer"));
        const std::string sonyModel = Shown(JsonStringField(sonyInterface, "modelName"));
        const std::string castModel = Shown(XmlElement(deviceDescription, "modelName"));
        // Sony's own model number ("KD-50X85J") says more than the cast name ("BRAVIA 4K VH2").
        if (!sonyModel.empty())
        {
            const std::string product = Shown(JsonStringField(sonyInterface, "productName"));
            identity.model = "Sony " + (product.empty() || sonyModel.starts_with(product) ? sonyModel : product + " " + sonyModel);
        }
        else if (!castModel.empty())
        {
            identity.model = maker.empty() || castModel.starts_with(maker) ? castModel : maker + " " + castModel;
        }
        std::string software;
        if (const std::string build = Shown(JsonStringField(castInfo, "cast_build_revision")); !build.empty())
        {
            software = "Cast " + build;
            if (const std::optional<bool> update = JsonBoolField(castInfo, "has_update"))
            {
                software += *update ? ", an update is waiting" : ", no update waiting";
            }
        }
        if (const std::string api = Shown(JsonStringField(sonyInterface, "interfaceVersion")); !api.empty())
        {
            software += (software.empty() ? "" : " · ") + std::string("Sony API ") + api;
        }
        identity.software = software;
        return identity;
    }

    std::optional<std::string> LocalHttp(uint32_t address, uint16_t port, const std::string& method, const std::string& path, const std::string& body,
        int timeoutSeconds)
    {
        g_autoptr(GSocketClient) client = g_socket_client_new();
        g_socket_client_set_timeout(client, static_cast<guint>(timeoutSeconds));
        const std::string host = FormatIpv4(address);
        g_autoptr(GSocketConnectable) target = g_network_address_new(host.c_str(), port);
        g_autoptr(GSocketConnection) connection = g_socket_client_connect(client, target, nullptr, nullptr);
        if (connection == nullptr)
        {
            return std::nullopt;
        }
        g_socket_set_timeout(g_socket_connection_get_socket(connection), static_cast<guint>(timeoutSeconds));
        // HTTP/1.1, as Cast devices refuse 1.0; closed after the one answer.
        std::string request = method + " " + path + " HTTP/1.1\r\nHost: " + host + ":" + std::to_string(port) + "\r\nAccept: */*\r\nConnection: close\r\n";
        if (!body.empty())
        {
            request += "Content-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
        }
        request += "\r\n" + body;
        GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(connection));
        if (!g_output_stream_write_all(out, request.data(), request.size(), nullptr, nullptr, nullptr))
        {
            return std::nullopt;
        }
        GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(connection));
        std::string response;
        char buffer[4096];
        while (response.size() < MaxBodyBytes)
        {
            const gssize got = g_input_stream_read(in, buffer, sizeof buffer, nullptr, nullptr);
            if (got <= 0)
            {
                break;
            }
            response.append(buffer, static_cast<size_t>(got));
        }
        const size_t space = response.find(' ');
        const size_t head = response.find("\r\n\r\n");
        if (space == std::string::npos || head == std::string::npos || response.compare(space + 1, 3, "200") != 0)
        {
            return std::nullopt;
        }
        std::string headers = response.substr(0, head);
        for (char& c : headers)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        const std::string payload = response.substr(head + 4);
        if (headers.find("transfer-encoding: chunked") != std::string::npos || headers.find("transfer-encoding:chunked") != std::string::npos)
        {
            return Dechunk(payload);
        }
        return payload;
    }

    std::optional<std::string> Dechunk(std::string_view body)
    {
        std::string out;
        size_t at = 0;
        while (at < body.size())
        {
            const size_t line = body.find("\r\n", at);
            if (line == std::string_view::npos)
            {
                return std::nullopt;
            }
            const std::string sizeText(body.substr(at, line - at));
            char* end = nullptr;
            const unsigned long size = std::strtoul(sizeText.c_str(), &end, 16);
            if (end == sizeText.c_str() || line + 2 + size > body.size())
            {
                return std::nullopt;
            }
            if (size == 0)
            {
                return out;
            }
            out.append(body.substr(line + 2, size));
            at = line + 2 + size + 2;
        }
        return std::nullopt;
    }

    DeviceIdentity LookUpIdentity(uint32_t address)
    {
        const std::string cast =
            LocalHttp(address, CastPort, "GET", "/setup/eureka_info?params=name,build_info", "", AskSeconds).value_or(std::string());
        const std::string description = cast.empty() ? std::string() : LocalHttp(address, CastPort, "GET", "/ssdp/device-desc.xml", "", AskSeconds).value_or(std::string());
        // Sony's API answers only on a Sony; a cast device that is no TV does not need asking.
        std::string sony;
        if (cast.empty() || XmlElement(description, "manufacturer") == "Sony")
        {
            sony = LocalHttp(address, WebPort, "POST", "/sony/system", R"({"method":"getInterfaceInformation","id":1,"params":[],"version":"1.0"})", AskSeconds)
                       .value_or(std::string());
        }
        return IdentityFrom(cast, description, sony);
    }
}

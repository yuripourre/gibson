#include "SecurityChecks.h"

#include "DeviceRisk.h"
#include "ExePath.h"
#include "Json.h"

#include <glib.h>

#include <algorithm>
#include <cctype>
#include <functional>

namespace Gibson
{
    namespace
    {
        std::string Lower(std::string_view text)
        {
            std::string out(text);
            for (char& c : out)
            {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return out;
        }

        // Letters and digits only, lowercased: "ASUSTeK Computer Inc." -> "asustekcomputerinc".
        std::string Fold(std::string_view text)
        {
            std::string out;
            for (const char c : text)
            {
                if (std::isalnum(static_cast<unsigned char>(c)))
                {
                    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
                }
            }
            return out;
        }

        std::optional<std::string> Extract(const std::string& fact, const std::string& pattern)
        {
            if (pattern.empty())
            {
                return fact;
            }
            g_autoptr(GError) error = nullptr;
            g_autoptr(GRegex) regex = g_regex_new(pattern.c_str(), static_cast<GRegexCompileFlags>(0), static_cast<GRegexMatchFlags>(0), &error);
            if (regex == nullptr)
            {
                return std::nullopt;
            }
            g_autoptr(GMatchInfo) info = nullptr;
            if (!g_regex_match(regex, fact.c_str(), static_cast<GRegexMatchFlags>(0), &info))
            {
                return std::nullopt;
            }
            g_autofree char* group = g_match_info_fetch(info, g_match_info_get_match_count(info) > 1 ? 1 : 0);
            return group != nullptr && group[0] != '\0' ? std::optional<std::string>{group} : std::nullopt;
        }

        std::vector<std::string> Tokens(const std::string& version)
        {
            std::vector<std::string> tokens;
            size_t i = 0;
            while (i < version.size())
            {
                if (std::isalnum(static_cast<unsigned char>(version[i])) == 0)
                {
                    ++i;
                    continue;
                }
                const bool digit = std::isdigit(static_cast<unsigned char>(version[i])) != 0;
                const size_t start = i;
                while (i < version.size() && std::isalnum(static_cast<unsigned char>(version[i])) != 0 &&
                       (std::isdigit(static_cast<unsigned char>(version[i])) != 0) == digit)
                {
                    ++i;
                }
                tokens.push_back(version.substr(start, i - start));
            }
            return tokens;
        }

        bool AllDigits(const std::string& text)
        {
            return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; });
        }

        std::string SeverityFromScore(double score)
        {
            return score >= 9.0 ? "critical" : score >= 7.0 ? "high" : score >= 4.0 ? "medium" : score > 0 ? "low" : "medium";
        }

        // The fifth field of a cpe:2.3 string, split on ':'.
        void SplitCpe(const std::string& cpe, Affected& out)
        {
            std::vector<std::string> parts;
            size_t start = 0;
            for (size_t i = 0; i <= cpe.size(); ++i)
            {
                if (i == cpe.size() || cpe[i] == ':')
                {
                    parts.push_back(cpe.substr(start, i - start));
                    start = i + 1;
                }
            }
            // cpe:2.3:part:vendor:product:version:...
            if (parts.size() > 3)
            {
                out.vendor = parts[3];
            }
            if (parts.size() > 4)
            {
                out.product = parts[4];
            }
            if (parts.size() > 5 && parts[5] != "*" && parts[5] != "-" && parts[5] != "ANY")
            {
                out.versionExact = parts[5];
            }
        }
    }

    bool VersionBelow(const std::string& a, const std::string& b)
    {
        const std::vector<std::string> ta = Tokens(a);
        const std::vector<std::string> tb = Tokens(b);
        for (size_t i = 0; i < std::max(ta.size(), tb.size()); ++i)
        {
            if (i >= ta.size())
            {
                return true;
            }
            if (i >= tb.size())
            {
                return false;
            }
            const std::string& x = ta[i];
            const std::string& y = tb[i];
            if (AllDigits(x) && AllDigits(y))
            {
                const std::string xs = x.substr(std::min(x.find_first_not_of('0'), x.size()));
                const std::string ys = y.substr(std::min(y.find_first_not_of('0'), y.size()));
                if (xs.size() != ys.size())
                {
                    return xs.size() < ys.size();
                }
                if (xs != ys)
                {
                    return xs < ys;
                }
            }
            else if (x != y)
            {
                return Lower(x) < Lower(y);
            }
        }
        return false;
    }

    bool CpeMatchesDevice(const Affected& affected, const NetworkDevice& device)
    {
        // The CPE vendor/product are folded identifiers ("asus", "rt-ax55_firmware").
        // Match them loosely against what the device reports: a device rarely
        // carries a real CPE, so "asus" should hit "ASUSTeK...", "rt-ax55" the model.
        auto hit = [](const std::string& cpeField, std::initializer_list<std::string> deviceFields) {
            if (cpeField.empty() || cpeField == "*")
            {
                return true;
            }
            const std::string want = Fold(cpeField);
            if (want.empty())
            {
                return true;
            }
            for (const std::string& field : deviceFields)
            {
                const std::string have = Fold(field);
                if (!have.empty() && (have.find(want) != std::string::npos || want.find(have) != std::string::npos))
                {
                    return true;
                }
            }
            return false;
        };
        // "rt-ax55_firmware" -> the product is really "rt-ax55"; drop a trailing _firmware/_os.
        std::string product = affected.product;
        for (const char* suffix : {"_firmware", "_fw", "_os"})
        {
            const std::string s = suffix;
            if (product.size() > s.size() && product.compare(product.size() - s.size(), s.size(), s) == 0)
            {
                product = product.substr(0, product.size() - s.size());
            }
        }
        return hit(affected.vendor, {device.vendor, device.name}) && hit(product, {device.model, device.name});
    }

    std::optional<SecurityCheck> ParseSecurityCheck(const std::string& json)
    {
        const std::optional<JsonValue> root = JsonValue::Parse(json);
        if (!root || !root->IsObject())
        {
            return std::nullopt;
        }
        SecurityCheck check;
        check.cve = (*root)["cve"].AsString();
        if (check.cve.empty())
        {
            check.cve = (*root)["id"].AsString(); // an exposure check may call it "id"
        }
        if (check.cve.empty())
        {
            return std::nullopt;
        }
        check.title = (*root)["title"].AsString();
        check.advice = (*root)["advice"].AsString();
        check.manual = (*root)["manual"].AsString();
        check.references = (*root)["references"].AsStringList();
        if (check.references.empty() && (*root)["reference"].IsString())
        {
            check.references.push_back((*root)["reference"].AsString());
        }
        const JsonValue& cvss = (*root)["cvss"];
        check.cvssScore = cvss["score"].AsNumber();
        check.cvssVector = cvss["vector"].AsString();
        check.severity = cvss["severity"].AsString();
        if (check.severity.empty())
        {
            check.severity = (*root)["severity"].AsString();
        }
        if (check.severity.empty())
        {
            check.severity = SeverityFromScore(check.cvssScore);
        }

        for (const JsonValue& entry : (*root)["affected"].Items())
        {
            Affected affected;
            if (entry["cpe"].IsString())
            {
                SplitCpe(entry["cpe"].AsString(), affected);
            }
            if (entry.Has("vendor"))
            {
                affected.vendor = entry["vendor"].AsString();
            }
            if (entry.Has("product"))
            {
                affected.product = entry["product"].AsString();
            }
            affected.versionStartIncluding = entry["versionStartIncluding"].AsString();
            affected.versionEndExcluding = entry["versionEndExcluding"].AsString();
            if (entry.Has("version"))
            {
                affected.versionExact = entry["version"].AsString();
            }
            check.affected.push_back(std::move(affected));
        }

        const JsonValue& match = (*root)["match"];
        check.match.kind = match["kind"].AsStringList();
        for (const JsonValue& port : match["port"].Items())
        {
            check.match.ports.push_back(static_cast<uint16_t>(port.AsNumber()));
        }
        if (match["port"].type() == JsonValue::Type::Number)
        {
            check.match.ports.push_back(static_cast<uint16_t>(match["port"].AsNumber()));
        }

        const JsonValue& read = (*root)["read"];
        check.read.from = read["from"].AsString();
        check.read.port = static_cast<uint16_t>(read["port"].AsNumber());
        check.read.path = read["path"].AsString();
        check.read.field = read["field"].AsString();
        check.read.extract = read["extract"].AsString();
        static const std::vector<std::string> known{"port-open", "banner", "http", "adb-state", "web-no-login", "device-field", "manual"};
        if (check.read.from.empty())
        {
            check.read.from = "manual"; // a CVE with no outside tell: always unverified
        }
        if (std::find(known.begin(), known.end(), check.read.from) == known.end())
        {
            return std::nullopt;
        }

        const JsonValue& when = (*root)["when"];
        auto parseOp = [](std::string_view key) -> std::optional<CheckOp> {
            if (key == "present") return CheckOp::Present;
            if (key == "absent") return CheckOp::Absent;
            if (key == "equals") return CheckOp::Equals;
            if (key == "contains") return CheckOp::Contains;
            if (key == "matches") return CheckOp::Matches;
            return std::nullopt;
        };
        for (const auto& [key, value] : when.Members())
        {
            if (const std::optional<CheckOp> op = parseOp(key))
            {
                check.when.op = *op;
                check.when.value = value.AsString();
                break;
            }
        }
        return check;
    }

    bool MatchesDevice(const SecurityCheck& check, const NetworkDevice& device, const std::vector<uint16_t>& open)
    {
        if (!check.affected.empty())
        {
            const bool any = std::any_of(check.affected.begin(), check.affected.end(), [&](const Affected& a) { return CpeMatchesDevice(a, device); });
            if (!any)
            {
                return false;
            }
        }
        if (!check.match.kind.empty())
        {
            const std::string kind = Lower(DeviceKindName(KindOfDevice(device)));
            const bool ok = std::any_of(check.match.kind.begin(), check.match.kind.end(), [&](const std::string& k) { return kind.find(Lower(k)) != std::string::npos; });
            if (!ok)
            {
                return false;
            }
        }
        for (const uint16_t port : check.match.ports)
        {
            if (std::find(open.begin(), open.end(), port) == open.end())
            {
                return false;
            }
        }
        return true;
    }

    CheckStatus DecideAffected(const std::vector<Affected>& affected, const NetworkDevice& device, const std::optional<std::string>& version)
    {
        if (!version)
        {
            return CheckStatus::Unverified;
        }
        for (const Affected& a : affected)
        {
            if (!CpeMatchesDevice(a, device))
            {
                continue;
            }
            if (!a.versionExact.empty())
            {
                if (a.versionExact == *version)
                {
                    return CheckStatus::Vulnerable;
                }
                continue;
            }
            const bool aboveStart = a.versionStartIncluding.empty() || !VersionBelow(*version, a.versionStartIncluding);
            const bool belowEnd = a.versionEndExcluding.empty() || VersionBelow(*version, a.versionEndExcluding);
            // No range at all means the product itself is affected whatever the version.
            const bool open = a.versionStartIncluding.empty() && a.versionEndExcluding.empty();
            if (open || (aboveStart && belowEnd))
            {
                return CheckStatus::Vulnerable;
            }
        }
        return CheckStatus::Clear;
    }

    CheckStatus DecideExposure(const SecurityCheck::When& when, const std::optional<std::string>& fact)
    {
        switch (when.op)
        {
        case CheckOp::Present:
            return fact ? CheckStatus::Vulnerable : CheckStatus::Clear;
        case CheckOp::Absent:
            return fact ? CheckStatus::Clear : CheckStatus::Vulnerable;
        default:
            break;
        }
        if (!fact)
        {
            return CheckStatus::Unverified;
        }
        switch (when.op)
        {
        case CheckOp::Equals:
            return *fact == when.value ? CheckStatus::Vulnerable : CheckStatus::Clear;
        case CheckOp::Contains:
            return fact->find(when.value) != std::string::npos ? CheckStatus::Vulnerable : CheckStatus::Clear;
        case CheckOp::Matches:
        {
            g_autoptr(GError) error = nullptr;
            g_autoptr(GRegex) regex = g_regex_new(when.value.c_str(), static_cast<GRegexCompileFlags>(0), static_cast<GRegexMatchFlags>(0), &error);
            return regex != nullptr && g_regex_match(regex, fact->c_str(), static_cast<GRegexMatchFlags>(0), nullptr) ? CheckStatus::Vulnerable
                                                                                                                      : CheckStatus::Clear;
        }
        default:
            return CheckStatus::Clear;
        }
    }

    std::optional<std::string> ReadFact(const SecurityCheck& check, const NetworkDevice& device, const CheckProbes& probes)
    {
        const SecurityCheck::Read& r = check.read;
        std::optional<std::string> raw;
        if (r.from == "manual")
        {
            return std::nullopt;
        }
        if (r.from == "port-open")
        {
            return probes.portOpen && probes.portOpen(r.port) ? std::optional<std::string>{"open"} : std::nullopt;
        }
        if (r.from == "web-no-login")
        {
            return probes.webNoLogin && probes.webNoLogin(r.port) ? std::optional<std::string>{"yes"} : std::nullopt;
        }
        if (r.from == "banner")
        {
            raw = probes.banner ? probes.banner(r.port) : std::nullopt;
        }
        else if (r.from == "http")
        {
            raw = probes.http ? probes.http(r.port, r.path.empty() ? "/" : r.path) : std::nullopt;
        }
        else if (r.from == "adb-state")
        {
            raw = probes.adbState ? probes.adbState() : std::nullopt;
        }
        else if (r.from == "device-field")
        {
            const std::string& f = r.field;
            const std::string value = f == "model" ? device.model : f == "software" ? device.software : f == "vendor" ? device.vendor :
                f == "name" ? device.name : f == "address" ? device.address : std::string();
            raw = value.empty() ? std::nullopt : std::optional<std::string>{value};
        }
        if (!raw)
        {
            return std::nullopt;
        }
        return Extract(*raw, r.extract);
    }

    std::vector<CheckResult> RunChecks(const std::vector<SecurityCheck>& checks, const NetworkDevice& device, const std::vector<uint16_t>& open,
        const CheckProbes& probes)
    {
        std::vector<CheckResult> results;
        for (const SecurityCheck& check : checks)
        {
            if (!MatchesDevice(check, device, open))
            {
                continue;
            }
            const std::optional<std::string> fact = ReadFact(check, device, probes);
            const CheckStatus status =
                check.affected.empty() ? DecideExposure(check.when, fact) : DecideAffected(check.affected, device, fact);
            if (status == CheckStatus::Clear)
            {
                continue;
            }
            results.push_back({check, status, fact.value_or(std::string())});
        }
        return results;
    }

    std::vector<std::string> CheckFolders()
    {
        // Same order as the service definitions: least preferred first, so a
        // user's copy of a check overrides the shipped one (LoadChecks keeps the last).
        std::vector<std::string> system;
        for (const char* const* dir = g_get_system_data_dirs(); *dir != nullptr; ++dir)
        {
            g_autofree char* path = g_build_filename(*dir, "gibson", "checks", nullptr);
            system.emplace_back(path);
        }
        std::vector<std::string> folders(system.rbegin(), system.rend());
        const std::string exe = ExecutablePath();
        if (!exe.empty())
        {
            g_autofree char* binDir = g_path_get_dirname(exe.c_str());
            for (const char* relative : {"../../data/checks", "../data/checks", "../share/gibson/checks"})
            {
                g_autofree char* joined = g_build_filename(binDir, relative, nullptr);
                g_autofree char* path = g_canonicalize_filename(joined, nullptr);
                if (std::find(folders.begin(), folders.end(), path) == folders.end())
                {
                    folders.emplace_back(path);
                }
            }
        }
        g_autofree char* user = g_build_filename(g_get_user_data_dir(), "gibson", "checks", nullptr);
        folders.emplace_back(user);
        g_autofree char* config = g_build_filename(g_get_user_config_dir(), "gibson", "checks", nullptr);
        folders.emplace_back(config);
        return folders;
    }

    std::vector<SecurityCheck> LoadChecks(const std::vector<std::string>& folders)
    {
        std::vector<SecurityCheck> checks;
        for (const std::string& folder : folders)
        {
            g_autoptr(GDir) dir = g_dir_open(folder.c_str(), 0, nullptr);
            if (dir == nullptr)
            {
                continue;
            }
            std::vector<std::string> names;
            for (const char* name = g_dir_read_name(dir); name != nullptr; name = g_dir_read_name(dir))
            {
                const std::string file = name;
                if (file.size() > 5 && file.compare(file.size() - 5, 5, ".json") == 0)
                {
                    names.push_back(file);
                }
            }
            std::sort(names.begin(), names.end());
            for (const std::string& name : names)
            {
                g_autofree char* path = g_build_filename(folder.c_str(), name.c_str(), nullptr);
                g_autofree char* text = nullptr;
                if (!g_file_get_contents(path, &text, nullptr, nullptr))
                {
                    continue;
                }
                std::optional<SecurityCheck> check = ParseSecurityCheck(text);
                if (!check)
                {
                    continue;
                }
                // A later folder (the user's) overrides the same id from an earlier one.
                std::erase_if(checks, [&](const SecurityCheck& c) { return c.cve == check->cve; });
                checks.push_back(std::move(*check));
            }
        }
        return checks;
    }
}

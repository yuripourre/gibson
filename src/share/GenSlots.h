#pragma once

// Generation jobs side by side: what a computer lets run at once (`gen-jobs`
// and its [gen-resources] in gibson.conf), what each job needs, and which
// waiting jobs may start. Pure functions, no locking; GenJobs holds the state.
//
// A job needs one slot of each resource it names (`gibson-gen run|start
// --needs gpu`, repeatable, or `"needs": "gpu"` / `["gpu", "cpu"]` in its
// spec.json; both together add up). A job that names none needs one `cpu`
// slot. A job that names some needs only those: a GPU job that also loads the
// cores says `--needs gpu --needs cpu`. Resource names are free-form tokens
// (1-32 of [a-z0-9._-], case folded). A resource with no limit set is bounded
// only by the total (`gen-jobs`); one set to 0 refuses the jobs that need it.
//
// Who starts: the line of waiting jobs is walked in the order they came. Each
// starts when the total has room and every resource it needs has a slot that
// no job ahead of it in line is waiting for: a waiting job claims one slot of
// each resource it needs from the moment it waits. So a job that fits passes
// one that does not (a CPU job goes past a GPU job waiting for the GPU), but
// never by taking what that one waits for, and the one passed is not starved:
// what it waits for is only ever held by jobs that run already, and when the
// one holding it ends, that also frees a total slot, which the oldest waiting
// job is offered first. The cost: a slot an older job has claimed may stay
// empty while that job waits for something else (a GPU+CPU job waiting for
// the GPU keeps one CPU slot back from the CPU jobs behind it).
//
// What a computer offers is another matter: its capabilities ([gen-capabilities]
// in gibson.conf, `name = what and which version`), such as a ComfyUI with a
// model or a Blender. A job may require some (`--requires comfyui-qwen-image`,
// repeatable, or `"requires"` in its spec.json, as with needs): it takes no
// slot for them, it is only refused where one is not offered. Capability names
// follow the resource rules.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Gibson
{
    // What a job needs when it names nothing.
    inline constexpr const char* DefaultGenResource = "cpu";
    inline constexpr size_t MaxGenNeeds = 8;
    inline constexpr size_t MaxGenResourceNameBytes = 32;
    // At most this many jobs at once, whatever gen-jobs says, and resources listed.
    inline constexpr int MaxGenJobsAtOnce = 64;
    inline constexpr size_t MaxGenResources = 16;
    // Capabilities a computer offers, a job requires, and how long each one's text may be.
    inline constexpr size_t MaxGenCapabilities = 32;
    inline constexpr size_t MaxGenRequires = 8;
    inline constexpr size_t MaxGenCapabilityTextBytes = 256;

    // A resource's name: 1-32 of [a-z0-9._-], starting with a letter or digit.
    bool ValidGenResource(std::string_view name);
    // "gpu,cpu" or "gpu cpu" (case folded): sorted, each once. Nullopt for a
    // bad name or more than MaxGenNeeds. Empty text: none.
    std::optional<std::vector<std::string>> ParseGenNeeds(std::string_view text);
    // "cpu,gpu"; empty for none.
    std::string JoinGenNeeds(const std::vector<std::string>& needs);
    // The two together, sorted, each once.
    std::vector<std::string> MergeGenNeeds(const std::vector<std::string>& a, const std::vector<std::string>& b);
    // A job's needs in the end: what it names, or the default resource.
    std::vector<std::string> GenNeedsOrDefault(const std::vector<std::string>& needs);
    // spec.json's top-level "needs": a string ("gpu", "gpu,cpu") or an array of
    // strings. Empty when it has none (or the spec is not a JSON object: that is
    // the worker's business); nullopt and why when "needs" is there but bad.
    std::optional<std::vector<std::string>> GenSpecNeeds(std::string_view spec, std::string& error);
    // The same for its top-level "requires" (capabilities, at most MaxGenRequires).
    std::optional<std::vector<std::string>> GenSpecRequires(std::string_view spec, std::string& error);
    // spec.json's top-level "worker", when it is a worker name; empty otherwise.
    std::string GenSpecWorker(std::string_view spec);

    // What a computer offers: capability name to what it is ("Blender 5.3").
    using GenCapabilities = std::map<std::string, std::string>;

    // What runs here at once, and what it offers.
    struct GenLimits
    {
        // Jobs at once, attached and detached together (gen-jobs; at least 1).
        int jobs{1};
        // Slots per resource ([gen-resources]); a resource not listed: only `jobs` bounds it.
        std::map<std::string, int> resources;
        // [gen-capabilities]: what a job may require here.
        GenCapabilities capabilities;

        // Its limit; nullopt: none set.
        std::optional<int> LimitOf(const std::string& resource) const;
        bool operator==(const GenLimits&) const = default;
    };
    // Why a job needing `needs` can never run here (a resource set to 0); empty when it can.
    std::string GenNeedsRefusal(const GenLimits& limits, const std::vector<std::string>& needs);

    // Why a job requiring `required` cannot run on `who` ("That computer"), which
    // offers `offered`: "That computer does not offer blender; it offers: comfyui,
    // strata-vision." Empty when it offers them all.
    std::string GenRequiresRefusal(const GenCapabilities& offered, const std::vector<std::string>& required, const std::string& who = "That computer");
    // "blender, comfyui-qwen-image", or "nothing".
    std::string GenCapabilityNames(const GenCapabilities& offered);
    // {"blender":"Blender 5.3",...}, each text made safe to show and cut to MaxGenCapabilityTextBytes.
    std::string GenCapabilitiesJson(const GenCapabilities& offered);

    // The slots a running job holds: per resource it needs, which one (0, 1...).
    using GenSlotMap = std::map<std::string, int>;
    // "cpu:0,gpu:1", and back (nullopt for anything else).
    std::string EncodeGenSlots(const GenSlotMap& slots);
    std::optional<GenSlotMap> ParseGenSlots(std::string_view text);

    // Which jobs of `line` (each one's needs, in line order) start now beside
    // the `running` ones (the slots each holds), by the rule at the top: their
    // places in `line`, in order. `services` (GenServices.h) hold slots of the
    // resources as running jobs do, but are not jobs: gen-jobs does not count them.
    std::vector<size_t> PickGenStarts(const GenLimits& limits, const std::vector<GenSlotMap>& running,
        const std::vector<std::vector<std::string>>& line, const std::vector<GenSlotMap>& services = {});
    // Whether a job needing `needs` would start now if it went behind every job
    // of `line` (an attached job, which never waits: it starts or is refused).
    bool GenFitsBehind(const GenLimits& limits, const std::vector<GenSlotMap>& running, const std::vector<std::vector<std::string>>& line,
        const std::vector<std::string>& needs, const std::vector<GenSlotMap>& services = {});
    // The slots a job needing `needs` takes beside `running`: the lowest free one of each.
    GenSlotMap TakeGenSlots(const std::vector<GenSlotMap>& running, const std::vector<std::string>& needs);

    // What the worker is told of its slots, as environment variables:
    // GIBSON_NEEDS=cpu,gpu and GIBSON_SLOTS=cpu:0/2,gpu:1/2 (slot/limit; a
    // resource with no limit set has no /limit), so a worker can size itself or
    // pick a device (gen-dispatch's run worker sets CUDA_VISIBLE_DEVICES from
    // the gpu slot when the computer has several GPUs and gpu is set above 1).
    std::vector<std::pair<std::string, std::string>> GenSlotsEnvironment(const GenLimits& limits, const GenSlotMap& slots);

    // What is taken and free here now, as GENCAPS and GENSTATUS put it under
    // "slots": {"jobs":{"limit","running","free"},"resources":{"<name>":{"limit"
    // (null: none set),"used","free" (null: no limit)}},"default":"cpu","queued",
    // "capabilities":{"<name>":"<text>"}} ({} when it offers none; an older Gibson leaves it out).
    // "free" is what a job sent now could take: the slots the waiting jobs claim are not free.
    // A resource's "used" counts the slots `services` hold too; "jobs" counts jobs only.
    std::string GenSlotsJson(const GenLimits& limits, const std::vector<GenSlotMap>& running, const std::vector<std::vector<std::string>>& line,
        const std::vector<GenSlotMap>& services = {});
    // The same for people: "2 of 3 jobs · cpu 1 of 2 · gpu 1 of 1".
    std::string GenSlotsText(const GenLimits& limits, const std::vector<GenSlotMap>& running, const std::vector<GenSlotMap>& services = {});
}

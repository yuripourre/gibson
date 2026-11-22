#pragma once

#include "AppContext.h"
#include "actions/ActionRegistry.h"

#include <functional>
#include <string>

namespace Gibson
{
    // Asks for a model file (titled `title`) and imports it into the model
    // store: `done` gets its key, on the main thread; nothing when cancelled or
    // when it cannot be read (said on stderr).
    void PickPrismModel(AppContext& app, const std::string& title, std::function<void(const std::string& key)> done);

    // The model on this computer's CPU prism (cpu-model in gibson.conf): read
    // at start, changed from the prism's menu or by a paired computer, drawn,
    // and told on (SetChanged) so paired computers show it too.
    class CpuModelActions
    {
    public:
        explicit CpuModelActions(AppContext& app);

        // The model from gibson.conf: a key as it is, a model file imported first
        // (the file stays what gibson.conf names, so editing it is enough).
        void Start();
        // Stands `key`'s model on the prism (empty: a plain prism) and saves it.
        // False when the store has no such mesh.
        bool Apply(const std::string& key);
        // The key shown now (empty: none).
        const std::string& Key() const { return m_key; }
        // Called with the key whenever it changes.
        void SetChanged(std::function<void(const std::string& key)> changed) { m_changed = std::move(changed); }

        // cpu-model-set, cpu-model-clear.
        void Register(ActionRegistry& actions);

    private:
        // Draws `key` and tells on it; `save` writes gibson.conf too.
        bool Show(const std::string& key, bool save);

        AppContext& m_app;
        std::string m_key;
        std::function<void(const std::string& key)> m_changed;
    };
}

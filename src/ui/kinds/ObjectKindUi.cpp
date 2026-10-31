#include "ObjectKindUi.h"

#include "BuiltinKindUis.h"

namespace Gibson
{
    bool ObjectKindUiRegistry::Add(std::unique_ptr<ObjectKindUi> ui)
    {
        if (!ui)
        {
            return false;
        }
        std::string id{ui->Id()};
        return m_uis.emplace(std::move(id), std::move(ui)).second;
    }

    const ObjectKindUi* ObjectKindUiRegistry::Find(std::string_view id) const
    {
        const auto found = m_uis.find(id);
        return found == m_uis.end() ? nullptr : found->second.get();
    }

    std::vector<const ObjectKindUi*> ObjectKindUiRegistry::All() const
    {
        std::vector<const ObjectKindUi*> all;
        for (const auto& [id, ui] : m_uis)
        {
            all.push_back(ui.get());
        }
        return all;
    }

    ObjectKindUiRegistry MakeBuiltinKindUis()
    {
        ObjectKindUiRegistry uis;
        uis.Add(MakeLabelKindUi(ObjectKinds::Path));
        uis.Add(MakeLabelKindUi(ObjectKinds::Unassigned));
        uis.Add(MakeUrlKindUi());
        uis.Add(MakeCommandKindUi());
        return uis;
    }
}

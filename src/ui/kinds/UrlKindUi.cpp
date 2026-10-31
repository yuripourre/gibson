#include "BuiltinKindUis.h"

#include "FormDialog.h"
#include "Uris.h"

namespace Gibson
{
    namespace
    {
        class UrlKindUi : public ObjectKindUi
        {
        public:
            std::string_view Id() const override { return ObjectKinds::Url; }
            bool CanAsk(AskMode) const override { return true; }

            void Ask(GtkWindow* window, AskMode mode, const WorldObject& seed, const std::string&, AskDone done) const override
            {
                const bool edit = mode == AskMode::Edit;
                AskForFields(window, edit ? "Edit Web Link" : "Add Web Link", edit ? "_Save" : "_Add",
                    {{"_Address", seed.target, "https://example.com", true}, {"_Name", seed.name, "Optional; the site's name by default", false}},
                    [seed, done](std::optional<std::vector<std::string>> values) {
                        if (!values)
                        {
                            return;
                        }
                        WorldObject object = seed;
                        object.kind = ObjectKinds::Url;
                        object.target = NormalizeUrl((*values)[0]);
                        object.name = (*values)[1];
                        object.command.clear();
                        object.cwd.clear();
                        object.shared = false;
                        done(std::move(object));
                    });
            }
        };
    }

    std::unique_ptr<ObjectKindUi> MakeUrlKindUi()
    {
        return std::make_unique<UrlKindUi>();
    }
}

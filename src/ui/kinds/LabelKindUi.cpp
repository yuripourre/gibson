#include "BuiltinKindUis.h"

#include "NameDialog.h"

namespace Gibson
{
    namespace
    {
        class LabelKindUi : public ObjectKindUi
        {
        public:
            explicit LabelKindUi(std::string_view id)
                : m_id{id}
            {
            }

            std::string_view Id() const override { return m_id; }
            bool CanAsk(AskMode mode) const override { return mode == AskMode::Edit; }

            void Ask(GtkWindow* window, AskMode mode, const WorldObject& seed, const std::string& shown, AskDone done) const override
            {
                if (!CanAsk(mode))
                {
                    return;
                }
                AskForName(window, "Rename Label", "_Rename", shown, false, [seed, done](std::optional<std::string> name) {
                    if (name)
                    {
                        WorldObject edited = seed;
                        edited.name = *name;
                        done(std::move(edited));
                    }
                });
            }

        private:
            std::string m_id;
        };
    }

    std::unique_ptr<ObjectKindUi> MakeLabelKindUi(std::string_view id)
    {
        return std::make_unique<LabelKindUi>(id);
    }
}

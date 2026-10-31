#include "BuiltinKindUis.h"

#include "FormDialog.h"

namespace Gibson
{
    namespace
    {
        class CommandKindUi : public ObjectKindUi
        {
        public:
            std::string_view Id() const override { return ObjectKinds::Command; }
            bool CanAsk(AskMode) const override { return true; }

            void Ask(GtkWindow* window, AskMode mode, const WorldObject& seed, const std::string&, AskDone done) const override
            {
                AskForFields(window, Title(mode), mode == AskMode::Edit ? "_Save" : mode == AskMode::Add ? "_Add" : "_Assign",
                    {{"_Name", seed.name, "yolo", true}, {"_Command", seed.command, "What to run, as you would type it in a terminal", true},
                        {"_Folder", seed.cwd, "Where to run it; your home folder by default", false},
                        {"_Show to other computers", seed.shared ? "1" : "", "Paired computers see it around this computer, and can run it there", false, true}},
                    [seed, done](std::optional<std::vector<std::string>> values) {
                        if (!values)
                        {
                            return;
                        }
                        WorldObject object = seed;
                        object.kind = ObjectKinds::Command;
                        object.name = (*values)[0];
                        object.command = (*values)[1];
                        object.cwd = (*values)[2];
                        object.shared = !(*values)[3].empty();
                        object.target.clear();
                        done(std::move(object));
                    });
            }

        private:
            static const char* Title(AskMode mode)
            {
                switch (mode)
                {
                    case AskMode::Add:
                        return "Add Command";
                    case AskMode::Edit:
                        return "Edit Command";
                    case AskMode::Assign:
                        return "Assign Command";
                }
                return "Command";
            }
        };
    }

    std::unique_ptr<ObjectKindUi> MakeCommandKindUi()
    {
        return std::make_unique<CommandKindUi>();
    }
}

#include "kinds/BuiltinKinds.h"

#include "FormatNames.h"
#include "Thumbnails.h"
#include "WorldEntries.h"

namespace Gibson
{
    namespace
    {
        constexpr const char* CommandKey = "command";
        constexpr const char* FolderKey = "cwd";
        constexpr const char* SharedKey = "shared";
        constexpr const char* TrueText = "true";

        // A shell command line, run in a terminal.
        class CommandKind : public ObjectKind
        {
        public:
            std::string_view Id() const override { return ObjectKinds::Command; }
            bool HasTarget() const override { return false; }
            std::string Uri(const WorldObject& object) const override { return CommandUri(object.id); }
            void Describe(const WorldObject& object, Entry& entry, const FormatRegistry& formats) const override
            {
                entry.format = formats.ByName(FormatNames::Command);
                FillCommandAppIcon(entry, object.command);
            }
            std::optional<std::string> CopyText(const WorldObject& object) const override { return object.command; }

            void Load(ObjectFields& fields, WorldObject& object) const override
            {
                Take(fields, CommandKey, object.command);
                Take(fields, FolderKey, object.cwd);
                std::string shared;
                Take(fields, SharedKey, shared);
                object.shared = shared == TrueText;
            }
            void Save(const WorldObject& object, ObjectFields& fields) const override
            {
                fields[CommandKey] = object.command;
                if (!object.cwd.empty())
                {
                    fields[FolderKey] = object.cwd;
                }
                if (object.shared)
                {
                    fields[SharedKey] = TrueText;
                }
            }

        private:
            static void Take(ObjectFields& fields, const char* key, std::string& into)
            {
                if (const auto found = fields.find(key); found != fields.end())
                {
                    into = found->second;
                    fields.erase(found);
                }
            }
        };
    }

    std::unique_ptr<ObjectKind> MakeCommandKind()
    {
        return std::make_unique<CommandKind>();
    }
}

#include "Navigation.h"

#include <gio/gio.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <string>

namespace Gibson
{
    namespace
    {
        const std::string Home = "/home/someone";
        const Folder World{"gibson:world", "World"};

        std::vector<std::string> Names(const std::vector<Folder>& folders)
        {
            std::vector<std::string> names;
            for (const Folder& folder : folders)
            {
                names.push_back(folder.name);
            }
            return names;
        }

        // A scratch directory, removed with everything in it afterwards.
        class TempDir
        {
        public:
            TempDir()
            {
                g_autofree char* path = g_dir_make_tmp("gibson-test-XXXXXX", nullptr);
                m_path = path;
            }
            ~TempDir()
            {
                const std::string command = "rm -rf '" + m_path + "'";
                [[maybe_unused]] const int status = std::system(command.c_str());
            }

            const std::string& Path() const { return m_path; }
            void Folder(const std::string& name) const { g_mkdir_with_parents((m_path + "/" + name).c_str(), 0700); }
            void File(const std::string& name) const { g_file_set_contents((m_path + "/" + name).c_str(), "", 0, nullptr); }

        private:
            std::string m_path;
        };
    }

    TEST(AncestorChain, StartsAtHomeForFoldersUnderIt)
    {
        const auto chain = AncestorChain("file:///home/someone/Documents/Taxes", {}, Home);
        EXPECT_EQ(Names(chain), (std::vector<std::string>{"Home", "Documents", "Taxes"}));
        EXPECT_EQ(chain.front().uri, "file:///home/someone");
        EXPECT_EQ(chain.back().uri, "file:///home/someone/Documents/Taxes");
    }

    TEST(AncestorChain, StartsAtTheRootElsewhere)
    {
        EXPECT_EQ(Names(AncestorChain("file:///etc/ssh", {}, Home)), (std::vector<std::string>{"/", "etc", "ssh"}));
        EXPECT_EQ(Names(AncestorChain("file:///", {}, Home)), (std::vector<std::string>{"/"}));
    }

    TEST(AncestorChain, NamesTheLastFolderAsGiven)
    {
        EXPECT_EQ(Names(AncestorChain("file:///home/someone/Desktop", "Bureau", Home)),
            (std::vector<std::string>{"Home", "Bureau"}));
    }

    TEST(AncestorChain, HomeKeepsItsName)
    {
        EXPECT_EQ(Names(AncestorChain("file:///home/someone", "someone", Home)), (std::vector<std::string>{"Home"}));
    }

    TEST(ParentStack, StaysInTheWorld)
    {
        EXPECT_EQ(Names(ParentStack({World}, Home)), (std::vector<std::string>{"World"}));
    }

    TEST(ParentStack, StepsUpInsideTheChain)
    {
        const std::vector<Folder> stack{World, {"file:///home/someone", "Home"}, {"file:///home/someone/Music", "Music"}};
        EXPECT_EQ(Names(ParentStack(stack, Home)), (std::vector<std::string>{"World", "Home"}));
    }

    TEST(ParentStack, ClimbsAboveHome)
    {
        const std::vector<Folder> stack{World, {"file:///home/someone", "Home"}};
        const auto up = ParentStack(stack, Home);
        EXPECT_EQ(Names(up), (std::vector<std::string>{"World", "/", "home"}));
        EXPECT_EQ(up.back().uri, "file:///home");
    }

    TEST(ParentStack, ReturnsToTheWorldFromTheRoot)
    {
        const std::vector<Folder> stack{World, {"file:///", "/"}};
        EXPECT_EQ(Names(ParentStack(stack, Home)), (std::vector<std::string>{"World"}));
    }

    TEST(CommonPrefix, SharesTheStart)
    {
        EXPECT_EQ(CommonPrefix("Documents", "Downloads"), "Do");
        EXPECT_EQ(CommonPrefix("Music", "Music"), "Music");
        EXPECT_EQ(CommonPrefix("Music", "Videos"), "");
        EXPECT_EQ(CommonPrefix("", "Videos"), "");
    }

    TEST(CommonPrefix, KeepsWholeCharacters)
    {
        // "é" and "è" share their first byte; the prefix must not end inside one.
        EXPECT_EQ(CommonPrefix("café", "cafè"), "caf");
    }

    TEST(CompleteFolderPath, ExtendsToWhatMatchesShare)
    {
        TempDir dir;
        dir.Folder("alpha");
        dir.Folder("alps");
        dir.File("alpine.txt");
        EXPECT_EQ(CompleteFolderPath(dir.Path() + "/al", "/"), dir.Path() + "/alp");
    }

    TEST(CompleteFolderPath, ClosesAUniqueMatchWithASlash)
    {
        TempDir dir;
        dir.Folder("alpha");
        dir.Folder("alps");
        EXPECT_EQ(CompleteFolderPath(dir.Path() + "/alph", "/"), dir.Path() + "/alpha/");
    }

    TEST(CompleteFolderPath, IgnoresFilesAndMisses)
    {
        TempDir dir;
        dir.File("notes");
        EXPECT_EQ(CompleteFolderPath(dir.Path() + "/no", "/"), std::nullopt);
        EXPECT_EQ(CompleteFolderPath(dir.Path() + "/missing/x", "/"), std::nullopt);
    }

    TEST(CompleteFolderPath, ShowsHiddenFoldersOnlyAfterADot)
    {
        TempDir dir;
        dir.Folder(".config");
        dir.Folder("Code");
        EXPECT_EQ(CompleteFolderPath(dir.Path() + "/", "/"), dir.Path() + "/Code/");
        EXPECT_EQ(CompleteFolderPath(dir.Path() + "/.", "/"), dir.Path() + "/.config/");
    }

    TEST(CompleteFolderPath, ResolvesRelativePathsFromTheCurrentFolder)
    {
        TempDir dir;
        dir.Folder("projects/gibson");
        EXPECT_EQ(CompleteFolderPath("projects/gi", dir.Path()), "projects/gibson/");
    }
}

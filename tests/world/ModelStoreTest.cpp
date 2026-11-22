#include "MeshCache.h"
#include "ModelStore.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <glib.h>

#include <string>
#include <vector>

namespace Gibson
{
    namespace
    {
        std::vector<uint8_t> Triangle()
        {
            ModelMesh mesh;
            mesh.size = {1, 1, 1};
            mesh.vertices.resize(3);
            mesh.vertices[1].position[0] = 1;
            mesh.vertices[2].position[1] = 1;
            mesh.indices = {0, 1, 2};
            return EncodeMesh(mesh);
        }

        std::string KeyOf(const std::vector<uint8_t>& bytes)
        {
            g_autofree char* hex = g_compute_checksum_for_data(G_CHECKSUM_SHA256, bytes.data(), bytes.size());
            return hex;
        }
    }

    TEST(ModelStore, AdoptsAMeshOnlyWhenItIsWhatItsKeyNames)
    {
        TestSupport::TempDir dir;
        ModelStore store(dir / "models");
        const std::vector<uint8_t> bytes = Triangle();
        const std::string key = KeyOf(bytes);
        EXPECT_FALSE(store.Has(key));
        EXPECT_TRUE(store.Bytes(key).empty());
        // Another mesh's bytes under this key, a key that is not one, nothing at all.
        std::vector<uint8_t> other = bytes;
        other.back() = 1;
        EXPECT_FALSE(store.Adopt(key, other));
        EXPECT_FALSE(store.Adopt("../escape", bytes));
        EXPECT_FALSE(store.Adopt(key, {}));
        // Bytes that hash right but are no mesh.
        const std::vector<uint8_t> junk{1, 2, 3};
        EXPECT_FALSE(store.Adopt(KeyOf(junk), junk));
        EXPECT_FALSE(store.Has(key));

        ASSERT_TRUE(store.Adopt(key, bytes));
        EXPECT_TRUE(store.Has(key));
        EXPECT_EQ(store.Bytes(key), bytes);
        ASSERT_TRUE(store.Get(key));
        EXPECT_EQ(store.Get(key)->indices.size(), 3u);
        // Again: already here.
        EXPECT_TRUE(store.Adopt(key, bytes));
    }

    TEST(ModelStore, KnowsAKeyBySight)
    {
        EXPECT_TRUE(ModelStore::IsKey(std::string(64, 'a')));
        EXPECT_FALSE(ModelStore::IsKey(std::string(64, 'A')));
        EXPECT_FALSE(ModelStore::IsKey(std::string(63, 'a')));
        EXPECT_FALSE(ModelStore::IsKey("~/models/rockman.glb"));
    }
}

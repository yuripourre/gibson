#include "DeviceInfo.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        // As the TV in the family room answered (shortened).
        constexpr const char* TvCast = R"({"bssid": "", "build_version": "446070", "cast_build_revision": "3.72.446070", "connected": true,
            "has_update": false, "location": {"country_code": "US"}, "name": "Family Room Sala", "version": 12})";
        constexpr const char* TvDescription = R"(<?xml version="1.0"?><root><device><friendlyName>Family Room Sala</friendlyName>
            <manufacturer>Sony</manufacturer><modelName>BRAVIA 4K VH2</modelName></device></root>)";
        constexpr const char* TvSony = R"({"result":[{"productCategory":"tv","productName":"BRAVIA","modelName":"KD-50X85J","serverName":"",
            "interfaceVersion":"5.7.0"}],"id":1})";
        constexpr const char* NestCast = R"({"build_version": "834495410", "cast_build_revision": "1.68.cast_20251119_1643_RC14.834495410",
            "device_info": {"capabilities": {"multizone_supported": true}}, "has_update": true, "name": "Family Room speaker"})";
    }

    TEST(DeviceInfo, ATvSaysItsModelItsSoftwareAndItsName)
    {
        const DeviceIdentity tv = IdentityFrom(TvCast, TvDescription, TvSony);
        EXPECT_EQ(tv.model, "Sony BRAVIA KD-50X85J");
        EXPECT_EQ(tv.software, "Cast 3.72.446070, no update waiting · Sony API 5.7.0");
        EXPECT_EQ(tv.label, "Family Room Sala");
        // Without Sony's page, the cast model; without any page, nothing.
        EXPECT_EQ(IdentityFrom(TvCast, TvDescription, "").model, "Sony BRAVIA 4K VH2");
        EXPECT_EQ(IdentityFrom("", "", ""), DeviceIdentity{});
    }

    TEST(DeviceInfo, ACastDeviceSaysWhetherAnUpdateIsWaiting)
    {
        const DeviceIdentity nest = IdentityFrom(NestCast, "", "");
        EXPECT_EQ(nest.model, "");
        EXPECT_EQ(nest.software, "Cast 1.68.cast_20251119_1643_RC14.834495410, an update is waiting");
        EXPECT_EQ(nest.label, "Family Room speaker");
    }

    TEST(DeviceInfo, FieldsAreFoundAtAnyDepthAndRead)
    {
        EXPECT_EQ(JsonStringField(R"({"a": {"name" : "x \"y\""}})", "name"), "x \"y\"");
        EXPECT_EQ(JsonStringField(R"({"name": 3})", "name"), "");
        EXPECT_EQ(JsonStringField(R"({"username": "no", "name": "yes"})", "name"), "yes");
        EXPECT_EQ(JsonBoolField(R"({"has_update":true})", "has_update"), std::optional<bool>{true});
        EXPECT_EQ(JsonBoolField(R"({"has_update": "true"})", "has_update"), std::nullopt);
        EXPECT_EQ(XmlElement("<a><b>Tom &amp; Jerry</b></a>", "b"), "Tom & Jerry");
        EXPECT_EQ(XmlElement("<a><b>open", "b"), "");
        // A name with control characters is cleaned before it is shown.
        EXPECT_EQ(IdentityFrom(R"({"name": "Bad\u0007Name", "cast_build_revision": "1.0"})", "", "").label.find('\a'), std::string::npos);
    }

    TEST(DeviceInfo, ChunkedBodiesAreJoined)
    {
        EXPECT_EQ(Dechunk("4\r\nWiki\r\n5\r\npedia\r\n0\r\n\r\n"), std::optional<std::string>{"Wikipedia"});
        EXPECT_EQ(Dechunk("ff\r\nshort"), std::nullopt);
        EXPECT_EQ(Dechunk("zz\r\n"), std::nullopt);
    }
}

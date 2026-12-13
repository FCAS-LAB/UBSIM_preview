/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <cstdlib>
#include <string>

#include <gtest/gtest.h>

#include <adapter/port/base_port.h>
#include <adapter/utils/port_params_loader.h>

namespace {

using ubsim::PortParams;
using ubsim::PortParamsLoader;
using ubsim::SyncMode;

class ScopedEnvVar {
public:
    explicit ScopedEnvVar(const char* name) : name_(name)
    {
        const char* current = std::getenv(name_);
        if (current != nullptr) {
            hadValue_ = true;
            previousValue_ = current;
        }
    }

    ~ScopedEnvVar()
    {
        if (hadValue_) {
            setenv(name_, previousValue_.c_str(), 1);
        } else {
            unsetenv(name_);
        }
    }

private:
    const char* name_;
    bool hadValue_ = false;
    std::string previousValue_;
};

TEST(PortParamsLoaderTest, LoadFromEnvParsesAliasesAndValues)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "name=p0,endpoint=tcp://127.0.0.1:2000,mode=bind,entryBytes=64,entries=8,linkLatency=100,syncInterval=10,"
           "syncMethod=required",
           1);

    PortParams params;
    PortParamsLoader loader;
    ASSERT_TRUE(loader.loadFromEnv("p0", &params));

    EXPECT_EQ(params.name, "p0");
    EXPECT_EQ(params.channel.zmqEndpoint, "tcp://127.0.0.1:2000");
    EXPECT_EQ(params.channel.zmqMode, "bind");
    EXPECT_EQ(params.channel.entrySize, static_cast<size_t>(64));
    EXPECT_EQ(params.channel.queueEntries, static_cast<size_t>(8));
    EXPECT_EQ(params.channel.linkLatency, 100u);
    EXPECT_EQ(params.channel.syncInterval, 10u);
    EXPECT_EQ(params.channel.syncMode, SyncMode::kRequired);
}

TEST(PortParamsLoaderTest, LoadFromEnvParsesBooleanStyleSyncMode)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "name=p0,endpoint=tcp://127.0.0.1:2000,mode=bind,queueEntryBytes=64,queueEntries=8,linkLatency=100,"
           "syncInterval=10,syncMode=true|"
           "name=p1,endpoint=tcp://127.0.0.1:2001,mode=connect,queueEntryBytes=64,queueEntries=8,linkLatency=100,"
           "syncInterval=10,syncMode=0",
           1);

    PortParams p0;
    PortParams p1;
    PortParamsLoader loader;
    ASSERT_TRUE(loader.loadFromEnv("p0", &p0));
    ASSERT_TRUE(loader.loadFromEnv("p1", &p1));

    EXPECT_EQ(p0.channel.syncMode, SyncMode::kRequired);
    EXPECT_EQ(p1.channel.syncMode, SyncMode::kDisabled);
}

TEST(PortParamsLoaderTest, LoadFromEnvFindsRequestedPortAmongMultipleSpecs)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "name=p0,endpoint=tcp://127.0.0.1:2000,mode=bind,queueEntryBytes=32,queueEntries=4,linkLatency=40,"
           "syncInterval=20,syncMode=disabled|"
           "name=p1,endpoint=tcp://127.0.0.1:2001,mode=connect,queueEntryBytes=128,queueEntries=16,linkLatency=80,"
           "syncInterval=40,syncMode=required",
           1);

    PortParams params;
    PortParamsLoader loader;
    ASSERT_TRUE(loader.loadFromEnv("p1", &params));

    EXPECT_EQ(params.name, "p1");
    EXPECT_EQ(params.channel.zmqMode, "connect");
    EXPECT_EQ(params.channel.entrySize, static_cast<size_t>(128));
    EXPECT_EQ(params.channel.queueEntries, static_cast<size_t>(16));
    EXPECT_EQ(params.channel.syncMode, SyncMode::kRequired);
}

TEST(PortParamsLoaderTest, LoadFromEnvFailsWhenRequiredFieldMissing)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "name=p0,endpoint=tcp://127.0.0.1:2000,mode=bind,queueEntryBytes=64,queueEntries=8,linkLatency=100,syncMode="
           "required",
           1);

    PortParams params;
    PortParamsLoader loader;
    EXPECT_FALSE(loader.loadFromEnv("p0", &params));
}

TEST(PortParamsLoaderTest, LoadFromEnvFailsOnInvalidNumericField)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "name=p0,endpoint=tcp://127.0.0.1:2000,mode=bind,queueEntryBytes=abc,queueEntries=8,linkLatency=100,"
           "syncInterval=10,syncMode=required",
           1);

    PortParams params;
    PortParamsLoader loader;
    EXPECT_FALSE(loader.loadFromEnv("p0", &params));
}

TEST(PortParamsLoaderTest, LoadFromEnvFailsWhenEnvironmentMissing)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    unsetenv("UBSIM_PORTS");

    PortParams params;
    PortParamsLoader loader;
    EXPECT_FALSE(loader.loadFromEnv("p0", &params));
}

TEST(PortParamsLoaderTest, LoadFromEnvFailsWhenPortNotFound)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "name=p0,endpoint=tcp://127.0.0.1:2000,mode=bind,queueEntryBytes=64,queueEntries=8,linkLatency=100,"
           "syncInterval=10,syncMode=required",
           1);

    PortParams params;
    PortParamsLoader loader;
    EXPECT_FALSE(loader.loadFromEnv("p9", &params));
}

TEST(PortParamsLoaderTest, LoadFromEnvFailsOnMalformedToken)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "name=p0,endpoint=tcp://127.0.0.1:2000,mode=bind,queueEntryBytes=64,queueEntries=8,linkLatency=100,"
           "syncInterval=10,syncMode=required,badtoken",
           1);

    PortParams params;
    PortParamsLoader loader;
    EXPECT_FALSE(loader.loadFromEnv("p0", &params));
}

TEST(PortParamsLoaderTest, LoadFromEnvFailsOnInvalidZmqMode)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "name=p0,endpoint=tcp://127.0.0.1:2000,mode=invalid,queueEntryBytes=64,queueEntries=8,linkLatency=100,"
           "syncInterval=10,syncMode=required",
           1);

    PortParams params;
    PortParamsLoader loader;
    EXPECT_FALSE(loader.loadFromEnv("p0", &params));
}

TEST(PortParamsLoaderTest, LoadFromEnvSupportsCustomSpecSeparator)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "name=p0,endpoint=tcp://127.0.0.1:2000,mode=bind,queueEntryBytes=64,queueEntries=8,linkLatency=100,"
           "syncInterval=10,syncMode=required;"
           "name=p1,endpoint=tcp://127.0.0.1:2001,mode=connect,queueEntryBytes=64,queueEntries=8,linkLatency=100,"
           "syncInterval=10,syncMode=disabled",
           1);

    PortParams params;
    PortParamsLoader loader;
    ASSERT_TRUE(loader.loadFromEnv("p1", &params, ';'));
    EXPECT_EQ(params.name, "p1");
    EXPECT_EQ(params.channel.zmqMode, "connect");
}
TEST(PortParamsLoaderTest, LoadFromEnvIgnoresUnknownFieldsAndWhitespace)
{
    ScopedEnvVar restore("UBSIM_PORTS");
    setenv("UBSIM_PORTS",
           "  name = p0 , endpoint = tcp://127.0.0.1:2000 , mode = bind , queueEntryBytes = 64 , queueEntries = 8 , "
           "linkLatency = 100 , syncInterval = 10 , syncMode = required , customField = foo  ",
           1);

    PortParams params;
    PortParamsLoader loader;
    ASSERT_TRUE(loader.loadFromEnv("p0", &params));
    EXPECT_EQ(params.channel.entrySize, static_cast<size_t>(64));
    EXPECT_EQ(params.channel.syncMode, SyncMode::kRequired);
}

}  // namespace

#include "core/logger.hpp"

#include <cstdio>
#include <unity.h>

namespace {

class CaptureSink : public dancing::LogSink {
public:
    void write(dancing::LogLevel level, const char* tag, const char* message) override {
        ++count;
        lastLevel = level;
        std::snprintf(lastTag, sizeof(lastTag), "%s", tag);
        std::snprintf(lastMessage, sizeof(lastMessage), "%s", message);
    }

    int count = 0;
    dancing::LogLevel lastLevel = dancing::LogLevel::Error;
    char lastTag[32] = {};
    char lastMessage[192] = {};
};

}  // namespace

void test_logger_filters_level_and_masks_secrets() {
    CaptureSink sink;
    dancing::Logger logger;
    logger.setSink(&sink);
    logger.setLevel(dancing::LogLevel::Info);

    logger.debug("audio", "ignoré");
    TEST_ASSERT_EQUAL_INT(0, sink.count);

    logger.info("state", "etat=IDLE");
    TEST_ASSERT_EQUAL_INT(1, sink.count);
    TEST_ASSERT_EQUAL_STRING("state", sink.lastTag);
    TEST_ASSERT_EQUAL_STRING("etat=IDLE", sink.lastMessage);

    logger.errorf("spotify", "echec refresh_token=abc");
    TEST_ASSERT_EQUAL_INT(2, sink.count);
    TEST_ASSERT_EQUAL_STRING("[secret masque]", sink.lastMessage);
    TEST_ASSERT_EQUAL(dancing::LogLevel::Error, sink.lastLevel);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_logger_filters_level_and_masks_secrets);
    return UNITY_END();
}

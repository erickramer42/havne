
#ifndef ECUIO_TESTS_START_PROBE_SEAM_H
#define ECUIO_TESTS_START_PROBE_SEAM_H

#include "ecuio/internal.h"

#include <gtest/gtest.h>

class StartProbeOff : public ::testing::Environment
{
public:
    void SetUp() override { ecuio_set_start_probe(0); }
    void TearDown() override { ecuio_set_start_probe(1); }
};

struct StartProbe {
    StartProbe() { ecuio_set_start_probe(1); }
    ~StartProbe() { ecuio_set_start_probe(0); }
    StartProbe(const StartProbe&) = delete;
    StartProbe& operator=(const StartProbe&) = delete;
};

#endif

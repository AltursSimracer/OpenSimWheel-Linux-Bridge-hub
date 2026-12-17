#include <gtest/gtest.h>
#include "ui/qr_generator.hpp"

using namespace telemetry::ui;

TEST(QrGeneratorTest, GeneratesValid29x29MatrixWithFinderPatterns) {
    const auto qr = QrMatrix::encode("http://192.168.1");
    EXPECT_EQ(qr.size(), 29);

    // Verifica angolo in alto a sinistra del Finder Pattern (0,0) e centro (3,3)
    EXPECT_TRUE(qr.module_at(0, 0));
    EXPECT_TRUE(qr.module_at(3, 3));
    EXPECT_FALSE(qr.module_at(1, 1));
}

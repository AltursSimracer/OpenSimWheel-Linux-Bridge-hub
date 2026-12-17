#include <gtest/gtest.h>
#include "ui/localization.hpp"
#include "core/kernel_guard.hpp"

using namespace telemetry::ui;
using namespace telemetry::core;

TEST(LocalizationTest, ResolvesAllFiveLanguagesAutomatically) {
    EXPECT_EQ(language_from_code("it"), Language::IT);
    EXPECT_EQ(language_from_code("en"), Language::EN);
    EXPECT_EQ(language_from_code("de"), Language::DE);
    EXPECT_EQ(language_from_code("fr"), Language::FR);
    EXPECT_EQ(language_from_code("es"), Language::ES);
    EXPECT_EQ(language_from_code("unknown"), Language::IT);

    EXPECT_EQ(get_ui_strings(Language::EN).btn_start, "START TELEMETRY");
    EXPECT_EQ(get_ui_strings(Language::IT).btn_start, "AVVIA TELEMETRIA");
    EXPECT_FALSE(get_ui_strings(Language::DE).shm_popup_body.empty());
}

TEST(KernelGuardTest, ReadsPtraceScopeWithoutPrivilegeEscalation) {
    KernelMemoryGuard guard;
    EXPECT_FALSE(guard.unlocked_by_this_session());
    const int scope = KernelMemoryGuard::read_ptrace_scope();
    EXPECT_GE(scope, -1);
}

#pragma once

#include "tasks.h"

namespace core {

constexpr int kTechnicalFamilyCount = static_cast<int>(TaskKind::SelfReport);
constexpr int kFamilyCount = static_cast<int>(TaskKind::Count);
constexpr int kScenariosPerFamily = 6;

enum class Method { Compare, Listen, Sequence, Wiring, Sort, Interview };

Method methodOf(TaskKind kind);
Task makeScenario(const Balance& balance, TaskKind kind, int scenario, Rng& rng);
int gradeInteraction(const Task& task, int input);

} // namespace core

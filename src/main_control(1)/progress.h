#pragma once

// Частый вывод в консоль замедляет обработку больших матриц.
constexpr long long progressStep = 1000000;

void printProgress(const char* operation, long long current, long long total);

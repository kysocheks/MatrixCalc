#include "progress.h"

#include <iostream>

void printProgress(const char* operation, long long current, long long total)
{
    const long long percent = total > 0 ? current * 100 / total : 0;
    std::cout << "\r" << operation << " " << percent << "% ("
              << current << " / " << total << ")" << std::flush;
}

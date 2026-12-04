#include "common/process_cpu_meter.h"

#include <sys/resource.h>

#include "common/time_utils.h"

double ProcessCpuMeter::readProcessCpuSeconds() {
    rusage usage = {};
    getrusage(RUSAGE_SELF, &usage);
    const double userSeconds = usage.ru_utime.tv_sec + usage.ru_utime.tv_usec / 1e6;
    const double systemSeconds = usage.ru_stime.tv_sec + usage.ru_stime.tv_usec / 1e6;
    return userSeconds + systemSeconds;
}

void ProcessCpuMeter::start() {
    startCpuSeconds = readProcessCpuSeconds();
    startWallMs = getNowMs();
}

double ProcessCpuMeter::getCpuSecondsSinceStart() const { return readProcessCpuSeconds() - startCpuSeconds; }

double ProcessCpuMeter::getWallSecondsSinceStart() const { return (getNowMs() - startWallMs) / 1000.0; }

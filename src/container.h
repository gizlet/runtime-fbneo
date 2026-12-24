#ifndef GIZLET_FBNEO_CONTAINER_H
#define GIZLET_FBNEO_CONTAINER_H

#include "cli.h"

/* Executes RetroArch inside private mount + PID namespaces. Returns child exit code. */
int run_retroarch_container(const RunConfig *cfg);

#endif

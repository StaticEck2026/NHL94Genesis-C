#pragma once

#include "Slapshot/MegaDrive/HostedProgram.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The NHL '94 hosted program. Register it with HostedProgramRegistry::Register to make modules
 * of type "hosted" with program "nhl94" available. */
const SlapshotHostedProgram* SlapshotNHL94Program(void);

#ifdef __cplusplus
}
#endif

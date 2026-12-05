#pragma once

// The meshes gibson-export-figures writes into data/icons. Gibson itself
// reads those files (FigureFiles); this is only how the shipped ones are made.

#include "ServiceFigure.h"
#include "WorkerFigure.h"

namespace Gibson
{
    ServiceFigureMeshes MakeServiceFigureMeshes();
    WorkerFigureMeshes MakeWorkerFigureMeshes();
}

#pragma once

#include "config/types.hpp"

namespace dancing {

// Index logique 0..width*height-1, ligne par ligne. La rotation et les
// inversions sont logiques. Le serpentin est le câblage physique.
// Le roulis J5 n'entre pas dans ce mapping : la rotation du panneau est
// mécanique. compensatePanelRoll reste faux tant qu'on ne le demande pas.
bool mapLogicalToPhysical(const MatrixConfig& matrix, int logicalIndex, bool compensatePanelRoll,
                          float panelRollRad, int& physicalIndex);

}  // namespace dancing
